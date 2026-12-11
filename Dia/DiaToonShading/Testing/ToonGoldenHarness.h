#pragma once

// Golden / read-back harness for the toon shader library (Testing/ convention, header-only).
//
// ToonRenderHarness renders one test fragment shader (full-screen quad, vs_toon_foundation) into an offscreen RGBA8
// RenderTarget of a fixed size and reads it back. CheckGolden compares the image with a stored golden (TGA, 32 bit)
// on a 3x3 mean with a tolerance of 1/255. Updating: set DIA_UPDATE_GOLDEN=1 (UpdateRequested()); CheckGolden then
// rewrites the golden instead of comparing. Requires a live Dia::Bgfx::Testing::BgfxTestDevice and the cooked shaders
// (Dia::Bgfx::Testing::ShaderRoot()).

#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaBgfx/Resources/ShaderProgram.h>
#include <DiaBgfx/Testing/BgfxTestReadback.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace Dia::ToonShading::Testing
{
    // Compare tolerance: 1/255 of the range, in 8 bit levels.
    constexpr float kGoldenToleranceLevels = 1.0f;

    struct Image
    {
        uint16_t             width  = 0;
        uint16_t             height = 0;
        std::vector<uint8_t> rgba;   // row-major from the top row, 4 bytes per pixel
    };

    // 3x3 box mean per channel (edges clamp), in 0..255 units.
    inline std::vector<float> MeanFilter3x3(const Image& img)
    {
        std::vector<float> out(img.rgba.size(), 0.0f);
        for (int y = 0; y < img.height; ++y)
        {
            for (int x = 0; x < img.width; ++x)
            {
                for (int c = 0; c < 4; ++c)
                {
                    float sum = 0.0f;
                    for (int dy = -1; dy <= 1; ++dy)
                    {
                        for (int dx = -1; dx <= 1; ++dx)
                        {
                            const int sx = std::clamp(x + dx, 0, static_cast<int>(img.width) - 1);
                            const int sy = std::clamp(y + dy, 0, static_cast<int>(img.height) - 1);
                            sum += img.rgba[(static_cast<size_t>(sy) * img.width + sx) * 4 + c];
                        }
                    }
                    out[(static_cast<size_t>(y) * img.width + x) * 4 + c] = sum / 9.0f;
                }
            }
        }
        return out;
    }

    // True when both images have the same size and every 3x3 mean channel is within the tolerance.
    // maxDiff (optional) receives the largest 3x3-mean difference in levels (infinity on a size mismatch).
    inline bool CompareImages(const Image& actual, const Image& golden, float* maxDiff = nullptr,
                              float toleranceLevels = kGoldenToleranceLevels)
    {
        if (actual.width != golden.width || actual.height != golden.height || actual.rgba.size() != golden.rgba.size())
        {
            if (maxDiff) { *maxDiff = INFINITY; }
            return false;
        }
        const std::vector<float> a = MeanFilter3x3(actual);
        const std::vector<float> g = MeanFilter3x3(golden);
        float worst = 0.0f;
        for (size_t i = 0; i < a.size(); ++i) { worst = std::max(worst, std::fabs(a[i] - g[i])); }
        if (maxDiff) { *maxDiff = worst; }
        return worst <= toleranceLevels;
    }

    inline bool UpdateRequested()
    {
        const char* v = std::getenv("DIA_UPDATE_GOLDEN");
        return v != nullptr && v[0] == '1';
    }

    // Uncompressed 32 bit TGA, top-left origin (viewable in any image tool).
    inline bool WriteTga(const std::filesystem::path& file, const Image& img)
    {
        std::error_code ec;
        if (file.has_parent_path()) { std::filesystem::create_directories(file.parent_path(), ec); }
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        if (!out) { return false; }
        uint8_t hdr[18] = {};
        hdr[2]  = 2;                                  // uncompressed true colour
        hdr[12] = static_cast<uint8_t>(img.width & 255);  hdr[13] = static_cast<uint8_t>(img.width >> 8);
        hdr[14] = static_cast<uint8_t>(img.height & 255); hdr[15] = static_cast<uint8_t>(img.height >> 8);
        hdr[16] = 32;
        hdr[17] = 0x28;                               // 8 alpha bits, top-left origin
        out.write(reinterpret_cast<const char*>(hdr), sizeof(hdr));
        std::vector<uint8_t> bgra(img.rgba.size());
        for (size_t i = 0; i + 3 < img.rgba.size(); i += 4)
        {
            bgra[i] = img.rgba[i + 2]; bgra[i + 1] = img.rgba[i + 1]; bgra[i + 2] = img.rgba[i]; bgra[i + 3] = img.rgba[i + 3];
        }
        out.write(reinterpret_cast<const char*>(bgra.data()), static_cast<std::streamsize>(bgra.size()));
        return static_cast<bool>(out);
    }

    inline bool ReadTga(const std::filesystem::path& file, Image& img)
    {
        std::ifstream in(file, std::ios::binary);
        if (!in) { return false; }
        uint8_t hdr[18] = {};
        in.read(reinterpret_cast<char*>(hdr), sizeof(hdr));
        if (!in || hdr[2] != 2 || hdr[16] != 32 || hdr[17] != 0x28) { return false; }
        img.width  = static_cast<uint16_t>(hdr[12] | (hdr[13] << 8));
        img.height = static_cast<uint16_t>(hdr[14] | (hdr[15] << 8));
        std::vector<uint8_t> bgra(static_cast<size_t>(img.width) * img.height * 4);
        in.read(reinterpret_cast<char*>(bgra.data()), static_cast<std::streamsize>(bgra.size()));
        if (!in) { return false; }
        img.rgba.resize(bgra.size());
        for (size_t i = 0; i + 3 < bgra.size(); i += 4)
        {
            img.rgba[i] = bgra[i + 2]; img.rgba[i + 1] = bgra[i + 1]; img.rgba[i + 2] = bgra[i]; img.rgba[i + 3] = bgra[i + 3];
        }
        return true;
    }

    enum class GoldenOutcome { Match, Mismatch, Missing, Updated, Error };

    struct GoldenResult
    {
        GoldenOutcome outcome = GoldenOutcome::Match;
        float         maxDiff = 0.0f;   // largest 3x3-mean difference in levels (Mismatch)
    };

    // Compares actual with the golden at goldenPath. With update = true the golden is rewritten and Updated returned.
    inline GoldenResult CheckGolden(const Image& actual, const std::filesystem::path& goldenPath, bool update)
    {
        GoldenResult r;
        if (update)
        {
            r.outcome = WriteTga(goldenPath, actual) ? GoldenOutcome::Updated : GoldenOutcome::Error;
            return r;
        }
        std::error_code ec;
        if (!std::filesystem::is_regular_file(goldenPath, ec)) { r.outcome = GoldenOutcome::Missing; return r; }
        Image golden;
        if (!ReadTga(goldenPath, golden)) { r.outcome = GoldenOutcome::Error; return r; }
        r.outcome = CompareImages(actual, golden, &r.maxDiff) ? GoldenOutcome::Match : GoldenOutcome::Mismatch;
        return r;
    }

    // Decodes the 24 bit value the probe shaders write in RGB (low byte in R) to [0,1].
    inline float DecodeUnit24(const uint8_t* rgba)
    {
        const uint32_t q = static_cast<uint32_t>(rgba[0]) | (static_cast<uint32_t>(rgba[1]) << 8) | (static_cast<uint32_t>(rgba[2]) << 16);
        return static_cast<float>(q) / 16777215.0f;
    }

    // A vec4-array uniform set for one render.
    struct ToonUniform
    {
        const char*        name;
        std::vector<float> data;   // multiple of 4 floats (one vec4 per 4)
    };

    // Renders a test fragment shader on a full-screen quad at a fixed size and reads it back.
    class ToonRenderHarness
    {
    public:
        explicit ToonRenderHarness(const char* shaderRoot) : mShaderRoot(shaderRoot) {}

        // fsName without extension, e.g. "toon_foundation" -> dx11/fs_toon_foundation.bin (vs_toon_foundation.bin is shared).
        bool Render(const char* fsName, uint16_t width, uint16_t height, const std::vector<ToonUniform>& uniforms, Image& out)
        {
            Dia::Bgfx::ShaderProgram program;
            const std::string fs = std::string("fs_") + fsName + ".bin";
            if (!program.LoadFromPath(mShaderRoot.c_str(), "dx11", "vs_toon_foundation.bin", fs.c_str())) { return false; }

            Dia::Bgfx::RenderTarget target;
            Dia::Bgfx::RenderTargetDesc desc;
            desc.width = width;
            desc.height = height;
            desc.sampleDepth = false;
            if (!target.Create(desc)) { return false; }

            bgfx::VertexLayout layout;
            layout.begin()
                .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
                .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
                .end();
            if (bgfx::getAvailTransientVertexBuffer(6, layout) < 6) { return false; }
            bgfx::TransientVertexBuffer tvb;
            bgfx::allocTransientVertexBuffer(&tvb, 6, layout);
            struct V { float x, y, z, u, v; };
            V* q = reinterpret_cast<V*>(tvb.data);
            q[0] = { -1.f, -1.f, 0.f, 0.f, 1.f };
            q[1] = {  1.f, -1.f, 0.f, 1.f, 1.f };
            q[2] = {  1.f,  1.f, 0.f, 1.f, 0.f };
            q[3] = { -1.f, -1.f, 0.f, 0.f, 1.f };
            q[4] = {  1.f,  1.f, 0.f, 1.f, 0.f };
            q[5] = { -1.f,  1.f, 0.f, 0.f, 0.f };

            constexpr bgfx::ViewId kView = 20;
            bgfx::FrameBufferHandle fb;
            fb.idx = target.FramebufferIdx();
            bgfx::setViewFrameBuffer(kView, fb);
            bgfx::setViewRect(kView, 0, 0, width, height);
            bgfx::setViewClear(kView, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x000000FF, 1.0f, 0);
            const float identity[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
            bgfx::setViewTransform(kView, identity, identity);

            std::vector<bgfx::UniformHandle> handles;
            for (const ToonUniform& u : uniforms)
            {
                const uint16_t count = static_cast<uint16_t>(u.data.size() / 4);
                bgfx::UniformHandle h = bgfx::createUniform(u.name, bgfx::UniformType::Vec4, count);
                handles.push_back(h);
                bgfx::setUniform(h, u.data.data(), count);
            }
            bgfx::setVertexBuffer(0, &tvb, 0, 6);
            bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
            bgfx::ProgramHandle ph;
            ph.idx = program.GetProgramHandle();
            bgfx::submit(kView, ph);
            bgfx::frame();

            out.width = width;
            out.height = height;
            out.rgba.assign(static_cast<size_t>(width) * height * 4, 0);
            const bool ok = Dia::Bgfx::Testing::ReadRegionRGBA8(target.ColourTextureIdx(), width, height, out.rgba.data());

            bgfx::setViewFrameBuffer(kView, BGFX_INVALID_HANDLE);
            for (bgfx::UniformHandle h : handles) { bgfx::destroy(h); }
            target.Destroy();
            bgfx::frame();
            return ok;
        }

    private:
        std::string mShaderRoot;
    };
}
