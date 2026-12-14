// DiaCellFieldBake implementation
#include "CellFieldBake.h"
#include "WarpNoise.h"
#include "RingTable.h"
#include "TexelKernel.h"
#include "TexelOwner.h"

#include <DiaGraphics/CellField/CellGridDesc.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <DiaObservation/Profile/DiaProfile.h>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <new>

namespace Dia::CellFieldBake
{
    void WarpedPoint(const BakeParams& params, float x, float y, float& wx, float& wy)
    {
        const float amp = params.warpAmplitude;

        // No warp if amplitude is zero
        if (amp == 0.0f)
        {
            wx = x;
            wy = y;
            return;
        }

        // JS prototype warp formula:
        // const f = 0.9, g = 2.9;
        // wx = x + amp * ((fbm2(x * f, y * f) - 0.5) * 2 + 0.35 * (vnoise(x * g + 5.1, y * g) - 0.5) * 2)
        // wy = y + amp * ((fbm2(x * f + 31.7, y * f + 11.3) - 0.5) * 2 + 0.35 * (vnoise(x * g, y * g + 8.3) - 0.5) * 2)

        const float f = 0.9f;
        const float g = 2.9f;
        const uint32_t seed = params.seed;

        // X displacement: coarse (fbm2) + fine (vnoise)
        const float coarseX = Detail::Fbm2(x * f, y * f, seed);
        const float fineX = Detail::ValueNoise(x * g + 5.1f, y * g, seed);
        const float dispX = ((coarseX - 0.5f) * 2.0f) + 0.35f * ((fineX - 0.5f) * 2.0f);

        // Y displacement: coarse (fbm2 with offset) + fine (vnoise with offset)
        const float coarseY = Detail::Fbm2(x * f + 31.7f, y * f + 11.3f, seed);
        const float fineY = Detail::ValueNoise(x * g, y * g + 8.3f, seed);
        const float dispY = ((coarseY - 0.5f) * 2.0f) + 0.35f * ((fineY - 0.5f) * 2.0f);

        wx = x + amp * dispX;
        wy = y + amp * dispY;
    }

    // ---- Half float ----

    float HalfToFloat(uint16_t h)
    {
        const uint32_t sign = (static_cast<uint32_t>(h) & 0x8000u) << 16;
        uint32_t exp = (h >> 10) & 0x1Fu;
        uint32_t man = h & 0x3FFu;
        uint32_t bits;
        if (exp == 0)
        {
            if (man == 0)
            {
                bits = sign;
            }
            else
            {
                // Denormal: normalise
                exp = 127 - 15 + 1;
                while ((man & 0x400u) == 0)
                {
                    man <<= 1;
                    --exp;
                }
                man &= 0x3FFu;
                bits = sign | (exp << 23) | (man << 13);
            }
        }
        else if (exp == 31)
        {
            bits = sign | 0x7F800000u | (man << 13);
        }
        else
        {
            bits = sign | ((exp + 127 - 15) << 23) | (man << 13);
        }
        float f;
        std::memcpy(&f, &bits, sizeof(f));
        return f;
    }

    uint16_t FloatToHalf(float f)
    {
        uint32_t x;
        std::memcpy(&x, &f, sizeof(x));
        const uint32_t sign = (x >> 16) & 0x8000u;
        const uint32_t absx = x & 0x7FFFFFFFu;

        if (absx > 0x7F800000u)
        {
            return static_cast<uint16_t>(sign | 0x7E00u);   // NaN
        }
        if (absx >= 0x477FF000u)
        {
            // Overflow after rounding (>= 65520) or inf
            return static_cast<uint16_t>(sign | 0x7C00u);
        }
        if (absx < 0x38800000u)
        {
            // Below the smallest normal half (2^-14): denormal or zero
            if (absx < 0x33000000u)
            {
                return static_cast<uint16_t>(sign);   // < 2^-25 rounds to zero (2^-25 itself is a tie to even = 0)
            }
            const uint32_t e = absx >> 23;                       // 102..112
            const uint32_t man = (absx & 0x7FFFFFu) | 0x800000u; // implicit 1
            const uint32_t shift = 126 - e;                      // total right shift (24..14)
            uint32_t h = man >> shift;
            const uint32_t rem = man & ((1u << shift) - 1u);
            const uint32_t halfway = 1u << (shift - 1);
            if (rem > halfway || (rem == halfway && (h & 1u)))
            {
                ++h;
            }
            return static_cast<uint16_t>(sign | h);
        }
        // Normal: rebias and round to nearest even on the dropped 13 bits
        uint32_t h = ((absx - 0x38000000u) >> 13);
        const uint32_t rem = absx & 0x1FFFu;
        if (rem > 0x1000u || (rem == 0x1000u && (h & 1u)))
        {
            ++h;   // may carry into the exponent, correct
        }
        return static_cast<uint16_t>(sign | h);
    }

    // ---- Texel grid ----

    bool ComputeTexelGrid(const ITexelOwner& owner, const BakeParams& params, TexelGrid& out)
    {
        out = TexelGrid();
        float ex = 0.0f, ey = 0.0f;
        owner.Bounds(ex, ey);
        const float t = params.texelsPerUnit;
        if (!(ex > 0.0f) || !(ey > 0.0f) || !(t > 0.0f))
        {
            DIA_LOG_ERROR("CFB", "Texel grid rejected: bad params (bounds %g x %g, texelsPerUnit %g must all be > 0)", ex, ey, t);
            return false;
        }
        const double tw = std::ceil(static_cast<double>(ex) * static_cast<double>(t));
        const double th = std::ceil(static_cast<double>(ey) * static_cast<double>(t));
        if (!(tw >= 1.0) || !(th >= 1.0) || tw > 4294967295.0 || th > 4294967295.0)
        {
            DIA_LOG_ERROR("CFB", "Texel grid rejected: extent %g x %g texels does not fit 32 bits", tw, th);
            return false;
        }
        if (tw * th > 18446744073709551615.0 / 2.0)
        {
            DIA_LOG_ERROR("CFB", "Texel grid rejected: %g x %g texels overflows the texel count", tw, th);
            return false;
        }
        const uint64_t total = static_cast<uint64_t>(tw) * static_cast<uint64_t>(th);
        if (total > 0xFFFFFFFFull)
        {
            DIA_LOG_ERROR("CFB", "Texel grid rejected: %llu texels exceeds 32-bit texel count", static_cast<unsigned long long>(total));
            return false;
        }
        out.width = static_cast<uint32_t>(tw);
        out.height = static_cast<uint32_t>(th);
        return true;
    }

    // ---- BakedFields ----

    BakedFields::BakedFields(BakedFields&& other) noexcept
        : rect(other.rect), scalarCount(other.scalarCount), scalars(other.scalars),
          primaryFraction(other.primaryFraction), primary(other.primary), secondary(other.secondary),
          margin(other.margin), owner(other.owner)
    {
        other.rect = TexelRect();
        other.scalarCount = 0;
        other.scalars = nullptr;
        other.primaryFraction = nullptr;
        other.primary = nullptr;
        other.secondary = nullptr;
        other.margin = nullptr;
        other.owner = nullptr;
    }

    BakedFields& BakedFields::operator=(BakedFields&& other) noexcept
    {
        if (this != &other)
        {
            Free();
            rect = other.rect;
            scalarCount = other.scalarCount;
            scalars = other.scalars;
            primaryFraction = other.primaryFraction;
            primary = other.primary;
            secondary = other.secondary;
            margin = other.margin;
            owner = other.owner;
            other.rect = TexelRect();
            other.scalarCount = 0;
            other.scalars = nullptr;
            other.primaryFraction = nullptr;
            other.primary = nullptr;
            other.secondary = nullptr;
            other.margin = nullptr;
            other.owner = nullptr;
        }
        return *this;
    }

    void BakedFields::Free()
    {
        delete[] scalars;
        delete[] primaryFraction;
        delete[] primary;
        delete[] secondary;
        delete[] margin;
        delete[] owner;
        scalars = nullptr;
        primaryFraction = nullptr;
        primary = nullptr;
        secondary = nullptr;
        margin = nullptr;
        owner = nullptr;
        scalarCount = 0;
        rect = TexelRect();
    }

    namespace
    {
        uint64_t FnvBytes(uint64_t h, const void* data, size_t bytes)
        {
            const uint8_t* p = static_cast<const uint8_t*>(data);
            for (size_t i = 0; i < bytes; ++i)
            {
                h ^= p[i];
                h *= 1099511628211ull;
            }
            return h;
        }
    }

    uint64_t BakedFields::Hash() const
    {
        uint64_t h = 14695981039346656037ull;
        const uint32_t r[4] = { rect.x, rect.y, rect.w, rect.h };
        h = FnvBytes(h, r, sizeof(r));
        const size_t texels = static_cast<size_t>(rect.w) * rect.h;
        if (scalars)         h = FnvBytes(h, scalars, texels * scalarCount * sizeof(uint16_t));
        if (primaryFraction) h = FnvBytes(h, primaryFraction, texels * kMaxPrimary);
        if (primary)         h = FnvBytes(h, primary, texels);
        if (secondary)       h = FnvBytes(h, secondary, texels);
        if (margin)          h = FnvBytes(h, margin, texels);
        if (owner)           h = FnvBytes(h, owner, texels * sizeof(uint16_t));
        return h;
    }

    size_t BakedFields::ByteSize() const
    {
        if (!primary)
        {
            return 0;
        }
        const size_t texels = static_cast<size_t>(rect.w) * rect.h;
        return texels * (scalarCount * sizeof(uint16_t) + kMaxPrimary + 1 + 1 + 1 + sizeof(uint16_t));
    }

    bool AllocateFields(TexelRect rect, uint32_t sc, BakedFields& out)
    {
        out.Free();
        const size_t texels = static_cast<size_t>(rect.w) * rect.h;
        if (texels == 0)
        {
            return false;
        }
        BakedFields tmp;
        tmp.rect = rect;
        tmp.scalarCount = sc;
        tmp.scalars = sc ? new (std::nothrow) uint16_t[texels * sc] : nullptr;
        tmp.primaryFraction = new (std::nothrow) uint8_t[texels * kMaxPrimary];
        tmp.primary = new (std::nothrow) uint8_t[texels];
        tmp.secondary = new (std::nothrow) uint8_t[texels];
        tmp.margin = new (std::nothrow) uint8_t[texels];
        tmp.owner = new (std::nothrow) uint16_t[texels];
        if ((sc && !tmp.scalars) || !tmp.primaryFraction || !tmp.primary || !tmp.secondary || !tmp.margin || !tmp.owner)
        {
            return false;
        }
        out = static_cast<BakedFields&&>(tmp);
        return true;
    }

    // ---- Bake ----

    bool BakeRegion(const BakeInputs& inputs, const ITexelOwner& owner, const BakeParams& params, TexelRect rect, BakedFields& out)
    {
        DIA_PROFILE_SCOPE("cellfieldbake.bake_region", ::Dia::Observation::Profile::Category::kDiaGraphics);
        const auto t0 = std::chrono::steady_clock::now();
        out.Free();

        if (!inputs.grid || !inputs.primaryClass || !inputs.secondaryClass)
        {
            DIA_LOG_ERROR("CFB", "Bake rejected: null grid or class array");
            return false;
        }
        if (inputs.scalarCount > 0 && !inputs.scalarLayers)
        {
            DIA_LOG_ERROR("CFB", "Bake rejected: %u scalar layers declared but scalarLayers is null", inputs.scalarCount);
            return false;
        }
        for (uint32_t s = 0; s < inputs.scalarCount; ++s)
        {
            if (!inputs.scalarLayers[s])
            {
                DIA_LOG_ERROR("CFB", "Bake rejected: scalar layer %u is null", s);
                return false;
            }
        }
        TexelGrid tg;
        if (!ComputeTexelGrid(owner, params, tg))
        {
            return false;
        }
        const uint64_t texels64 = static_cast<uint64_t>(rect.w) * rect.h;
        if (texels64 == 0)
        {
            DIA_LOG_ERROR("CFB", "Bake rejected: empty rect %u x %u", rect.w, rect.h);
            return false;
        }
        if (texels64 > kMaxTexels)
        {
            DIA_LOG_ERROR("CFB", "Bake rejected: rect %u x %u = %llu texels exceeds kMaxTexels %u",
                          rect.w, rect.h, static_cast<unsigned long long>(texels64), static_cast<unsigned>(kMaxTexels));
            return false;
        }
        if (static_cast<uint64_t>(rect.x) + rect.w > tg.width || static_cast<uint64_t>(rect.y) + rect.h > tg.height)
        {
            DIA_LOG_ERROR("CFB", "Bake rejected: rect (%u,%u) %u x %u is outside the %u x %u texel grid",
                          rect.x, rect.y, rect.w, rect.h, tg.width, tg.height);
            return false;
        }

        Detail::RingTable ring;
        if (!ring.Build(*inputs.grid))
        {
            DIA_LOG_ERROR("CFB", "Bake rejected: ring table build failed for the cell grid");
            return false;
        }

        const size_t texels = static_cast<size_t>(texels64);
        const uint32_t sc = inputs.scalarCount;
        BakedFields tmp;
        if (!AllocateFields(rect, sc, tmp))
        {
            DIA_LOG_ERROR("CFB", "Bake failed: allocation of %llu texels (%u scalars) failed",
                          static_cast<unsigned long long>(texels64), sc);
            return false;
        }

        const Detail::PrimaryResult outP = Detail::OutsidePrimary(params);
        const Detail::SecondaryResult outS = Detail::OutsideSecondary();
        const float invT = 1.0f / params.texelsPerUnit;
        Detail::RingWeights weights;

        size_t idx = 0;
        for (uint32_t j = 0; j < rect.h; ++j)
        {
            for (uint32_t i = 0; i < rect.w; ++i, ++idx)
            {
                const float px = (static_cast<float>(rect.x + i) + 0.5f) * invT;
                const float py = (static_cast<float>(rect.y + j) + 0.5f) * invT;
                float wx = 0.0f, wy = 0.0f;
                WarpedPoint(params, px, py, wx, wy);
                const uint16_t cell = owner.OwnerOf(wx, wy);

                if (cell == kNoOwner)
                {
                    for (uint32_t s = 0; s < sc; ++s)
                    {
                        tmp.scalars[idx * sc + s] = FloatToHalf(Detail::OutsideScalar(inputs, s));
                    }
                    for (uint32_t c = 0; c < kMaxPrimary; ++c)
                    {
                        tmp.primaryFraction[idx * kMaxPrimary + c] = outP.fraction8[c];
                    }
                    tmp.primary[idx] = outP.winner;
                    tmp.secondary[idx] = outS.secondary;
                    tmp.margin[idx] = outS.margin;
                    tmp.owner[idx] = outS.owner;
                    continue;
                }

                Detail::ComputeWeights(owner, ring, cell, wx, wy, params.sigma2, weights);
                for (uint32_t s = 0; s < sc; ++s)
                {
                    tmp.scalars[idx * sc + s] = FloatToHalf(Detail::SmoothScalar(weights, inputs.scalarLayers[s]));
                }
                const Detail::PrimaryResult pr = Detail::ClassifyPrimary(weights, inputs.primaryClass, params);
                const Detail::SecondaryResult sr = Detail::ClassifySecondary(weights, inputs.primaryClass, inputs.secondaryClass, pr.winner, cell);
                for (uint32_t c = 0; c < kMaxPrimary; ++c)
                {
                    tmp.primaryFraction[idx * kMaxPrimary + c] = pr.fraction8[c];
                }
                tmp.primary[idx] = pr.winner;
                tmp.secondary[idx] = sr.secondary;
                tmp.margin[idx] = sr.margin;
                tmp.owner[idx] = sr.owner;
            }
        }

        out = static_cast<BakedFields&&>(tmp);

        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const size_t bytes = out.ByteSize();
        auto& metrics = Dia::Observation::Metric::MetricRegistry::Instance();
        metrics.RegisterGauge(Dia::Core::StringCRC(kMetricBakeMs))->Set(ms);
        metrics.RegisterGauge(Dia::Core::StringCRC(kMetricBakeBytes))->Set(static_cast<double>(bytes));
        DIA_LOG_INFO("CFB", "Baked %u x %u texels, %llu bytes, %.3f ms", rect.w, rect.h,
                     static_cast<unsigned long long>(bytes), ms);
        return true;
    }

    bool Bake(const BakeInputs& inputs, const ITexelOwner& owner, const BakeParams& params, BakedFields& out)
    {
        DIA_PROFILE_SCOPE("cellfieldbake.bake", ::Dia::Observation::Profile::Category::kDiaGraphics);
        out.Free();
        TexelGrid tg;
        if (!ComputeTexelGrid(owner, params, tg))
        {
            return false;
        }
        TexelRect r;
        r.x = 0;
        r.y = 0;
        r.w = tg.width;
        r.h = tg.height;
        return BakeRegion(inputs, owner, params, r, out);
    }

    namespace
    {
        // Texel-space coordinates (global texel units) of a point inside the rect; false otherwise.
        bool ToTexelSpace(const BakedFields& f, const BakeParams& params, float x, float y, float& tx, float& ty)
        {
            if (f.rect.w == 0 || f.rect.h == 0 || f.owner == nullptr) return false;
            if (!(params.texelsPerUnit > 0.0f)) return false;
            tx = x * params.texelsPerUnit;
            ty = y * params.texelsPerUnit;
            if (!(tx >= static_cast<float>(f.rect.x)) || !(ty >= static_cast<float>(f.rect.y))) return false;
            if (!(tx < static_cast<float>(f.rect.x + f.rect.w)) || !(ty < static_cast<float>(f.rect.y + f.rect.h))) return false;
            return true;
        }
    }

    bool OwnerAt(const BakedFields& fields, const BakeParams& params, float x, float y, uint16_t& out)
    {
        float tx, ty;
        if (!ToTexelSpace(fields, params, x, y, tx, ty)) return false;
        uint32_t i = static_cast<uint32_t>(std::floor(tx)) - fields.rect.x;
        uint32_t j = static_cast<uint32_t>(std::floor(ty)) - fields.rect.y;
        if (i >= fields.rect.w) i = fields.rect.w - 1;
        if (j >= fields.rect.h) j = fields.rect.h - 1;
        out = fields.owner[static_cast<size_t>(j) * fields.rect.w + i];
        return true;
    }

    bool SampleAt(const BakedFields& fields, const BakeParams& params, uint32_t scalarIndex, float x, float y, float& out)
    {
        if (scalarIndex >= fields.scalarCount) return false;
        float tx, ty;
        if (!ToTexelSpace(fields, params, x, y, tx, ty)) return false;
        // Local texel-centre space: centre of local texel k is at k + 0.5
        const float lx = tx - static_cast<float>(fields.rect.x) - 0.5f;
        const float ly = ty - static_cast<float>(fields.rect.y) - 0.5f;
        const float fx0 = std::floor(lx), fy0 = std::floor(ly);
        const float ax = lx - fx0, ay = ly - fy0;
        const int64_t w = fields.rect.w, h = fields.rect.h;
        auto clampi = [](int64_t v, int64_t hi) { return v < 0 ? 0 : (v > hi ? hi : v); };
        const int64_t x0 = clampi(static_cast<int64_t>(fx0), w - 1), x1 = clampi(static_cast<int64_t>(fx0) + 1, w - 1);
        const int64_t y0 = clampi(static_cast<int64_t>(fy0), h - 1), y1 = clampi(static_cast<int64_t>(fy0) + 1, h - 1);
        auto at = [&](int64_t i, int64_t j)
        {
            return HalfToFloat(fields.scalars[(static_cast<size_t>(j) * w + i) * fields.scalarCount + scalarIndex]);
        };
        const float top = at(x0, y0) * (1.0f - ax) + at(x1, y0) * ax;
        const float bot = at(x0, y1) * (1.0f - ax) + at(x1, y1) * ax;
        out = top * (1.0f - ay) + bot * ay;
        return true;
    }
}
