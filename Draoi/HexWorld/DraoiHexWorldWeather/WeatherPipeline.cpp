// A4 weather pipeline: cellular-automaton passes (solar, pressure, wind, evaporation, transport, etc).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/ca-pipeline.md
// Run call tree rules: no heap allocation, no std containers, no RNG, no atomics in the simulation (the timing
// accumulator is atomic but write-only and never read by a pass). Every ParallelFor lambda captures a
// single reference so it stays inside std::function's small buffer.
#include <DraoiHexWorldWeather/WeatherPipeline.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>

#include <chrono>
#include <math.h>

namespace Draoi {
namespace HexWorld {
namespace Weather {

namespace
{
    constexpr float kTwoPiF = 6.28318530717958647692f;
    // Profile category: the weather run is a DiaDeferredStep job, so its zones group under that category.
    constexpr Dia::Observation::Profile::ProfileCategory kWeatherCategory = Dia::Observation::Profile::Category::kDiaDeferredStep;

    // Winning record index + 1 for `kind` on `cell`, 0 when no forcing covers it (see ResolveForcings).
    inline uint32_t Winner(const PassContext& context, ForcingKind kind, uint32_t cell)
    {
        return context.tables->claimed[static_cast<uint32_t>(kind) * context.tables->cellCount + cell];
    }

    inline uint64_t MicrosSince(std::chrono::steady_clock::time_point t0)
    {
        return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
    }

    // One ParallelFor over every cell. When timing is on: wall on the calling thread around the call, and each range's
    // elapsed micros added to the pass's CPU slot. The ParallelFor lambda captures one pointer (std::function small buffer).
    template <class Fn>
    void TimedFor(PassContext& context, PassId id, Dia::ParallelExecutor::IParallelExecutor& executor, const Fn& fn)
    {
        const uint32_t n = context.tables->cellCount;
        if (!context.timing || !context.profile)
        {
            executor.ParallelFor(n, kMinRange, fn);
            return;
        }
        struct Timed { const Fn* fn; std::atomic<uint64_t>* cpu; } timed = { &fn, &context.timing->cpuMicros[kProfileIndex(id)] };
        const auto wall0 = std::chrono::steady_clock::now();
        executor.ParallelFor(n, kMinRange, [&timed](uint32_t begin, uint32_t end)
        {
            const auto t0 = std::chrono::steady_clock::now();
            (*timed.fn)(begin, end);
            timed.cpu->fetch_add(MicrosSince(t0), std::memory_order_relaxed);
        });
        context.profile->wallMicros[kProfileIndex(id)] += MicrosSince(wall0);
    }

    inline float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

    // Angle in [0, 2pi) from an on-screen counter-clockwise angle in any range.
    inline float Wrap2Pi(float a)
    {
        a = fmodf(a, kTwoPiF);
        if (a < 0.0f) a += kTwoPiF;
        if (a >= kTwoPiF) a = 0.0f;
        return a;
    }
}

void ResolveForcings(PassContext& context)
{
    GridTables& t = *context.tables;
    const CapturedInputs& in = *context.inputs;
    const uint32_t n = t.cellCount;
    for (uint32_t i = 0; i < t.claimed.Size(); ++i) t.claimed[i] = 0;
    for (uint32_t r = 0; r < in.forcings.Size(); ++r)
    {
        const WeatherForcing& f = in.forcings[r];
        const uint32_t base = static_cast<uint32_t>(f.kind) * n;
        const uint8_t id = static_cast<uint8_t>(r + 1);
        if (f.cellSet == kNoCellSet)
        {
            if (f.cell < n && t.claimed[base + f.cell] == 0) t.claimed[base + f.cell] = id;
        }
        else if (f.cellSet < in.cellSets.used)
        {
            const uint32_t count = in.cellSets.counts[f.cellSet];
            for (uint32_t i = 0; i < count; ++i)
            {
                const uint32_t c = in.cellSets.cells[f.cellSet * n + i];
                if (c < n && t.claimed[base + c] == 0) t.claimed[base + c] = id;
            }
        }
    }
}

namespace
{
    // Mean of (self - neighbour) * direction over the six neighbours, for any per-cell field. Wind blows from high to low.
    WindVector FieldGradient(uint32_t cell, const Dia::Core::Containers::DynamicArray<float>& field, const GridTables& tables)
    {
        const float self = field[cell];
        float gx = 0.0f, gy = 0.0f;
        for (uint32_t d = 0; d < Dia::Geometry2D::kHexDirections; ++d)
        {
            const uint32_t nb = tables.neighbours[cell * Dia::Geometry2D::kHexDirections + d];
            if (nb == Dia::Geometry2D::kNoCell) continue;   // contributes nothing, still counted in the /6
            const float diff = self - field[nb];
            gx += kDirectionVectors[d].x * diff;
            gy += kDirectionVectors[d].y * diff;
        }
        WindVector g;
        g.x = gx / 6.0f;
        g.y = gy / 6.0f;
        return g;
    }
}

WindVector PressureGradient(uint32_t cell, const WeatherFields& fields, const GridTables& tables)
{
    return FieldGradient(cell, fields.pressure, tables);
}

WindVector AnomalyGradient(uint32_t cell, const WeatherFields& fields, const GridTables& tables)
{
    return FieldGradient(cell, fields.pressureAnomaly, tables);
}

// Pass 0 Influence (weather-influence.md, Pass 0 evaluation). Skipped entirely on an empty snapshot (AC 24). Otherwise one
// ParallelFor: per cell EvaluateInfluenceCell, dTemperature/dMoisture into the pipeline scratch for the hooks after passes
// 1 and 4, the pressure delta straight into pressureAnomaly (clamped), and waterWeight into the handoff.
static void ZeroInfluenceWater(WeatherHandoff& h)
{
    for (uint32_t c = 0; c < h.influenceWater.Size(); ++c) h.influenceWater[c] = 0.0f;
}

void RunInfluencePass(PassContext& context, Dia::ParallelExecutor::IParallelExecutor& executor)
{
    if (context.inputs->influences.IsEmpty())
    {
        // Skipped (AC 24), but the transient hand-off must not keep the previous step's weights.
        ZeroInfluenceWater(*context.handoff);
        return;
    }
    DIA_PROFILE_SCOPE("Weather.Pass0.Influence", kWeatherCategory);
    DIA_TRACE_ZONE("Weather.Pass0.Influence", Dia::Observation::Trace::Category::kNone);
    TimedFor(context, PassId::Influence, executor, [&context](uint32_t begin, uint32_t end)
    {
        const CapturedInputs& in = *context.inputs;
        const InfluenceRules rules = RulesFrom(in.params);
        const float anomalyMax = rules.pressureAnomalyMax;
        WeatherFields& f = *context.fields;
        GridTables& t = *context.tables;
        const uint32_t width = context.terrain->width;
        const uint32_t height = context.terrain->height;
        for (uint32_t c = begin; c < end; ++c)
        {
            const InfluenceCellDelta d = EvaluateInfluenceCell(in.influences, c, width, height, rules);
            t.dTemperature[c] = d.dTemperature;
            t.dMoisture[c] = d.dMoisture;
            float a = f.pressureAnomaly[c] + d.dPressure;
            a = a > anomalyMax ? anomalyMax : (a < -anomalyMax ? -anomalyMax : a);
            f.pressureAnomaly[c] = a;
            context.handoff->influenceWater[c] = d.waterWeight;
        }
    });
}

// Pass 1 Solar (GDD s3).
void RunSolarPass(PassContext& context, Dia::ParallelExecutor::IParallelExecutor& executor)
{
    DIA_PROFILE_SCOPE("Weather.Pass1.Solar", kWeatherCategory);
    TimedFor(context, PassId::Solar, executor, [&context](uint32_t begin, uint32_t end)
    {
        const CapturedInputs& in = *context.inputs;
        const WeatherParameters& p = in.params;
        WeatherFields& f = *context.fields;
        const bool hasInfluence = !in.influences.IsEmpty();
        for (uint32_t c = begin; c < end; ++c)
        {
            // Weekly reset first.
            f.precipitation[c] = 0.0f;
            f.waterToGround[c] = 0.0f;
            context.handoff->glacierInput[c] = 0.0f;
            f.cloudCover[c] *= (1.0f - p.cloudDecay);

            const float baseline = Clamp01(in.seasonBaseline[c] + in.climate.tempOffset[c]);
            const float target = SeasonalTargetTemperature(baseline, context.terrain->latitude[c], p.latitudeCoolingFactor,
                                                         context.terrain->elevation[c], p.lapseRate);
            const float solarInput = 1.0f - f.cloudCover[c] * p.cloudAlbedo;
            const float heatCapacity = (context.terrain->waterSource[c] != WaterSource::None) ? p.waterHeatCapacity : p.landHeatCapacity;
            const float delta = (target - f.temperature[c]) * heatCapacity * solarInput;
            f.temperature[c] = Clamp01(f.temperature[c] + delta);
            // Influence hook: dTemperature is added after relaxation (then clamped [0,1]); scratch is only valid when pass 0 ran.
            if (hasInfluence) f.temperature[c] = Clamp01(f.temperature[c] + context.tables->dTemperature[c]);
        }
    });
}

// Pass 2 Pressure (GDD s4).
void RunPressurePass(PassContext& context, Dia::ParallelExecutor::IParallelExecutor& executor)
{
    DIA_PROFILE_SCOPE("Weather.Pass2.Pressure", kWeatherCategory);
    TimedFor(context, PassId::Pressure, executor, [&context](uint32_t begin, uint32_t end)
    {
        const CapturedInputs& in = *context.inputs;
        const float sensitivity = in.params.pressureSensitivity;
        const bool fronts = in.fronts.count > 0;
        WeatherFields& f = *context.fields;
        const uint32_t width = context.terrain->width;
        for (uint32_t c = begin; c < end; ++c)
        {
            float pressure = 0.5f - (f.temperature[c] - 0.5f) * sensitivity + f.pressureAnomaly[c];
            if (fronts)
            {
                // Living Weather: the front rides the same effective latitude and prevailing direction as pass 3.
                float effLat = context.terrain->latitude[c] - in.climate.windShift[c];
                effLat = effLat < 0.0f ? 0.0f : (effLat > 1.0f ? 1.0f : effLat);
                const float front = FrontValue(in.fronts, c % width, c / width, PrevailingDirection(effLat, in.westerlyBand), in.stepDay);
                context.tables->front[c] = front;
                pressure += front;
            }
            f.pressure[c] = Clamp01(pressure);
            // Hook A: a pressure hold wins over the recomputed value.
            if (const uint32_t w = Winner(context, ForcingKind::PressureHold, c))
                f.pressure[c] = Clamp01(context.inputs->forcings[w - 1].value);
        }
    });
}

// Pass 3 Wind (GDD s5). windDirection is the on-screen counter-clockwise angle in [0, 2pi), matching
// kDirectionVectors: with the y-down vector (vx, vy), angle = atan2(-vy, vx).
void RunWindPass(PassContext& context, Dia::ParallelExecutor::IParallelExecutor& executor)
{
    DIA_PROFILE_SCOPE("Weather.Pass3.Wind", kWeatherCategory);
    TimedFor(context, PassId::Wind, executor, [&context](uint32_t begin, uint32_t end)
    {
        const CapturedInputs& in = *context.inputs;
        const WeatherParameters& p = in.params;
        WeatherFields& f = *context.fields;
        const uint32_t width = context.terrain->width;
        for (uint32_t c = begin; c < end; ++c)
        {
            float effLat = context.terrain->latitude[c] - in.climate.windShift[c];
            effLat = effLat < 0.0f ? 0.0f : (effLat > 1.0f ? 1.0f : effLat);
            const float prevailing = PrevailingDirection(effLat, in.westerlyBand);

            const WindVector g = PressureGradient(c, f, *context.tables);
            float vx = cosf(prevailing) * p.prevailingStrength + g.x * p.pressureStrength;
            float vy = -sinf(prevailing) * p.prevailingStrength + g.y * p.pressureStrength;
            // Living Weather: a storm's low pulls the wind in. Skipped at zero so the old output stays bit-identical.
            if (p.windAnomalyPull != 0.0f)
            {
                const WindVector a = AnomalyGradient(c, f, *context.tables);
                vx += a.x * p.windAnomalyPull;
                vy += a.y * p.windAnomalyPull;
                // A front is a travelling pressure wave: its gradient pulls the wind like a weak storm, which is what lets
                // a front speed the wind up and slow it down (the plain pressure gradient is too small to move the speed).
                if (in.fronts.count > 0)
                {
                    const WindVector fg = FieldGradient(c, context.tables->front, *context.tables);
                    vx += fg.x * p.windAnomalyPull;
                    vy += fg.y * p.windAnomalyPull;
                }
            }
            const float mag = sqrtf(vx * vx + vy * vy);

            float angle = prevailing;
            float speed = 0.0f;
            if (mag > 0.0f)
            {
                angle = atan2f(-vy, vx);
                speed = mag > 1.0f ? 1.0f : mag;
            }
            angle = Wrap2Pi(angle);
            // Hook B: a wind override replaces direction and speed; dirIndex is snapped from the replaced angle.
            if (const uint32_t w = Winner(context, ForcingKind::WindOverride, c))
            {
                const WeatherForcing& o = in.forcings[w - 1];
                angle = Wrap2Pi(o.value);
                speed = Clamp01(o.value2);
            }
            f.windDirection[c] = angle;
            f.windSpeed[c] = speed;
            context.tables->dirIndex[c] = SnapWindDirection(angle, c % width);
        }
    });
}

// Pass 4 Evaporation (GDD s6).
void RunEvaporationPass(PassContext& context, Dia::ParallelExecutor::IParallelExecutor& executor)
{
    DIA_PROFILE_SCOPE("Weather.Pass4.Evaporation", kWeatherCategory);
    TimedFor(context, PassId::Evaporation, executor, [&context](uint32_t begin, uint32_t end)
    {
        const CapturedInputs& in = *context.inputs;
        const WeatherParameters& p = in.params;
        WeatherFields& f = *context.fields;
        const bool hasInfluence = !in.influences.IsEmpty();
        for (uint32_t c = begin; c < end; ++c)
        {
            const float temp = f.temperature[c];
            float m = f.moisture[c];
            // 6.1 primary: self-limiting at saturation.
            const float open = in.hydrology.openWater[c];
            if (open > 0.0f)
                m += temp * p.oceanEvapRate * in.climate.evapMultiplier[c] * open * (1.0f - m);
            // 6.2 secondary: capped at the ground water the cell holds; surfaceWetness is latched 0 with no A5.
            const float wet = in.hydrology.surfaceWetness[c];
            if (wet > 0.0f)
            {
                float fromGround = wet * (temp * p.groundEvapRate);
                if (fromGround > wet) fromGround = wet;
                if (fromGround > 0.0f) m += fromGround;
            }
            f.moisture[c] = Clamp01(m);
            // Influence hook: dMoisture is added here (then clamped [0,1]); scratch is only valid when pass 0 ran.
            if (hasInfluence) f.moisture[c] = Clamp01(f.moisture[c] + context.tables->dMoisture[c]);
            // Hook C: a moisture hold is applied after the influence delta, so it wins.
            if (const uint32_t w = Winner(context, ForcingKind::MoistureHold, c))
                f.moisture[c] = Clamp01(in.forcings[w - 1].value);
        }
    });
}

// Pass 5a: outflow scratch for moisture and pressureAnomaly.
void RunMoistureOutPass(PassContext& context, Dia::ParallelExecutor::IParallelExecutor& executor)
{
    DIA_PROFILE_SCOPE("Weather.Pass5a.MoistureOut", kWeatherCategory);
    TimedFor(context, PassId::MoistureOut, executor, [&context](uint32_t begin, uint32_t end)
    {
        const float rate = context.inputs->params.moistureTransportRate;
        const float anomalyRate = context.inputs->params.anomalyTransportRate;   // storms move at their own pace
        const WeatherFields& f = *context.fields;
        GridTables& t = *context.tables;
        for (uint32_t c = begin; c < end; ++c)
        {
            // EC-16 (changed 2026-11-24, DECISION-141): a downwind-edge cell's outflow leaves the map (the cell loses it,
            // nothing is delivered), so the out share is the normal fraction here too.
            t.moistureOut[c] = f.moisture[c] * f.windSpeed[c] * rate;
            t.anomalyOut[c] = f.pressureAnomaly[c] * f.windSpeed[c] * anomalyRate;
        }
    });
}

namespace
{
    // Inflow to `c` from `out`: neighbour directions ascending (a neighbour n sends to c when its dirIndex points back
    // at c, i.e. (d+3)%6), then the edge term last.
    inline float GatherInflow(uint32_t c, const GridTables& t, const float* out, bool edgeInflow)
    {
        constexpr uint32_t kDirs = Dia::Geometry2D::kHexDirections;
        float inflow = 0.0f;
        for (uint32_t d = 0; d < kDirs; ++d)
        {
            const uint32_t n = t.neighbours[c * kDirs + d];
            if (n != Dia::Geometry2D::kNoCell && t.dirIndex[n] == (d + 3) % kDirs)
                inflow += out[n];
        }
        if (edgeInflow && t.neighbours[c * kDirs + (t.dirIndex[c] + 3) % kDirs] == Dia::Geometry2D::kNoCell)
            inflow += out[c];
        return inflow;
    }
}

// Pass 5b: gather. Reads only *Out and dirIndex of neighbours; writes its own cells.
void RunMoistureGatherPass(PassContext& context, Dia::ParallelExecutor::IParallelExecutor& executor)
{
    DIA_PROFILE_SCOPE("Weather.Pass5b.MoistureGather", kWeatherCategory);
    TimedFor(context, PassId::MoistureGather, executor, [&context](uint32_t begin, uint32_t end)
    {
        const bool edge = context.inputs->params.edgeInflow;
        WeatherFields& f = *context.fields;
        const GridTables& t = *context.tables;
        for (uint32_t c = begin; c < end; ++c)
        {
            f.moisture[c] = f.moisture[c] - t.moistureOut[c] + GatherInflow(c, t, &t.moistureOut[0u], edge);
            // GDD CHANGE-058: zero upwind inflow for the anomaly, so a low on the upwind edge is not re-fed.
            f.pressureAnomaly[c] = f.pressureAnomaly[c] - t.anomalyOut[c] + GatherInflow(c, t, &t.anomalyOut[0u], false);
        }
    });
}

// Pass 5c (GDD s4.1).
void RunAnomalyDecayPass(PassContext& context, Dia::ParallelExecutor::IParallelExecutor& executor)
{
    DIA_PROFILE_SCOPE("Weather.Pass5c.AnomalyDecay", kWeatherCategory);
    TimedFor(context, PassId::AnomalyDecay, executor, [&context](uint32_t begin, uint32_t end)
    {
        const WeatherParameters& p = context.inputs->params;
        WeatherFields& f = *context.fields;
        for (uint32_t c = begin; c < end; ++c)
        {
            float a = f.pressureAnomaly[c] * p.pressureAnomalyDecay;
            if (a > p.pressureAnomalyMax) a = p.pressureAnomalyMax;
            if (a < -p.pressureAnomalyMax) a = -p.pressureAnomalyMax;
            f.pressureAnomaly[c] = a;
        }
    });
}

// Pass 6a (GDD s8).
void RunHeatOutPass(PassContext& context, Dia::ParallelExecutor::IParallelExecutor& executor)
{
    DIA_PROFILE_SCOPE("Weather.Pass6a.HeatOut", kWeatherCategory);
    TimedFor(context, PassId::HeatOut, executor, [&context](uint32_t begin, uint32_t end)
    {
        const float rate = context.inputs->params.heatTransportRate;
        const WeatherFields& f = *context.fields;
        GridTables& t = *context.tables;
        for (uint32_t c = begin; c < end; ++c)
        {
            t.heatOut[c] = f.temperature[c] * f.windSpeed[c] * rate;   // EC-16: leaves the map at the downwind edge
        }
    });
}

// Pass 6b: temperature = max(temperature - out, 0) + inflow (CH-07). The [0,1] clamp is the finish pass's.
void RunHeatGatherPass(PassContext& context, Dia::ParallelExecutor::IParallelExecutor& executor)
{
    DIA_PROFILE_SCOPE("Weather.Pass6b.HeatGather", kWeatherCategory);
    TimedFor(context, PassId::HeatGather, executor, [&context](uint32_t begin, uint32_t end)
    {
        const bool edge = context.inputs->params.edgeInflow;
        WeatherFields& f = *context.fields;
        const GridTables& t = *context.tables;
        for (uint32_t c = begin; c < end; ++c)
        {
            const float rem = f.temperature[c] - t.heatOut[c];
            f.temperature[c] = (rem > 0.0f ? rem : 0.0f) + GatherInflow(c, t, &t.heatOut[0u], edge);
        }
    });
}

void RouteCondensate(PassContext& context, uint32_t cell, float amount)
{
    if (!(amount > 0.0f)) return;
    WeatherFields& f = *context.fields;
    f.precipitation[cell] += amount;
    if (f.temperature[cell] < context.inputs->params.snowThreshold)
    {
        const float pack = f.snowPack[cell] + amount;
        const float over = pack > 1.0f ? pack - 1.0f : 0.0f;
        f.snowPack[cell] = pack > 1.0f ? 1.0f : pack;
        const Dia::Core::Containers::DynamicArray<uint8_t>& eligible = context.inputs->hydrology.glacierEligible;
        if (over > 0.0f && cell < eligible.Size() && eligible[cell] != 0)
            context.handoff->glacierInput[cell] += over;   // discarded on other cells (soft)
    }
    else
    {
        f.waterToGround[cell] += amount;
    }
}

// Pass 7 Orographic (GDD s9). Reads the upwind neighbour's elevation, which no pass writes.
void RunOrographicPass(PassContext& context, Dia::ParallelExecutor::IParallelExecutor& executor)
{
    DIA_PROFILE_SCOPE("Weather.Pass7.Orographic", kWeatherCategory);
    TimedFor(context, PassId::Orographic, executor, [&context](uint32_t begin, uint32_t end)
    {
        const CapturedInputs& in = *context.inputs;
        const WeatherParameters& p = in.params;
        WeatherFields& f = *context.fields;
        const GridTables& t = *context.tables;
        const Dia::Core::Containers::DynamicArray<float>& elevation = context.terrain->elevation;
        constexpr uint32_t kDirs = Dia::Geometry2D::kHexDirections;
        for (uint32_t c = begin; c < end; ++c)
        {
            if (!(f.windSpeed[c] > 0.0f)) continue;   // EC-05: no lift on a stale direction
            const uint32_t up = t.neighbours[c * kDirs + (t.dirIndex[c] + 3) % kDirs];
            if (up == Dia::Geometry2D::kNoCell) continue;
            if (!(elevation[up] < elevation[c])) continue;

            const float gain = (elevation[c] - elevation[up]) * in.orographicFactor[c];   // factor 1.0f is exact
            f.temperature[c] -= gain * p.orographicCoolingRate;
            if (f.temperature[c] < p.condensationTemp)
            {
                float amount = f.moisture[c] * gain * p.orographicPrecipRate;
                if (amount > f.moisture[c]) amount = f.moisture[c];
                if (amount > 0.0f)
                {
                    f.moisture[c] -= amount;
                    RouteCondensate(context, c, amount);
                }
                f.cloudCover[c] = f.moisture[c] < 1.0f ? f.moisture[c] : 1.0f;
            }
        }
    });
}

// Pass 8 Precipitation (GDD s10). The GDD triggers on moisture above rain_threshold AND temperature below
// condensation_temp. RouteCondensate adds the amount to `precipitation` (exactly once) and splits snow and rain.
void RunPrecipitationPass(PassContext& context, Dia::ParallelExecutor::IParallelExecutor& executor)
{
    DIA_PROFILE_SCOPE("Weather.Pass8.Precipitation", kWeatherCategory);
    TimedFor(context, PassId::Precipitation, executor, [&context](uint32_t begin, uint32_t end)
    {
        const WeatherParameters& p = context.inputs->params;
        WeatherFields& f = *context.fields;
        const bool frontRain = context.inputs->fronts.count > 0 && p.frontsRainShare > 0.0f;
        for (uint32_t c = begin; c < end; ++c)
        {
            const bool gateOpen = f.moisture[c] > p.rainThreshold && f.temperature[c] < p.condensationTemp;
            // GDD CHANGE-058 (s10): a low deeper than the storm threshold boosts the natural amount. User decision 2026-12-11:
            // a deep low also opens a closed gate, forcing moisture x precip_rate x depth x gain out of the cell (zero at the
            // threshold, so the rule is continuous). Either way the amount is capped at the cell's moisture.
            // Living Weather: only a front's trough counts, as a share of its depth, added to the carried anomaly.
            float effectiveAnomaly = f.pressureAnomaly[c];
            if (frontRain)
            {
                const float front = context.tables->front[c];
                if (front < 0.0f) effectiveAnomaly += p.frontsRainShare * front;
            }
            const float depth = p.stormRainThreshold - effectiveAnomaly;
            float amount = 0.0f;
            if (gateOpen)
            {
                amount = (f.moisture[c] - p.rainThreshold) * p.precipRate;   // CH-09: never negative
                if (!(amount > 0.0f)) amount = 0.0f;
                if (depth > 0.0f) amount *= 1.0f + depth * p.stormRainGain;
            }
            else if (depth > 0.0f)
            {
                amount = f.moisture[c] * p.precipRate * depth * p.stormRainGain;
            }
            if (amount > f.moisture[c]) amount = f.moisture[c];
            if (gateOpen || amount > 0.0f)
            {
                f.moisture[c] -= amount;
                RouteCondensate(context, c, amount);
                f.cloudCover[c] = f.moisture[c] * 0.8f;   // clouds dissipate as rain falls
            }
            // Hook D: forced rain routes like natural condensate but consumes no moisture and leaves cloudCover alone.
            if (const uint32_t w = Winner(context, ForcingKind::Rain, c))
                RouteCondensate(context, c, context.inputs->forcings[w - 1].value);
        }
    });
}

// Pass 9 Snow melt (GDD s11.2) then the firn hand-off (GDD s11.3). The firn constants come from the latched hydrology.
void RunSnowMeltPass(PassContext& context, Dia::ParallelExecutor::IParallelExecutor& executor)
{
    DIA_PROFILE_SCOPE("Weather.Pass9.SnowMelt", kWeatherCategory);
    TimedFor(context, PassId::SnowMelt, executor, [&context](uint32_t begin, uint32_t end)
    {
        const CapturedInputs& in = *context.inputs;
        const WeatherParameters& p = in.params;
        const HydrologyInputs& h = in.hydrology;
        WeatherFields& f = *context.fields;
        const bool firnWeek = h.present && in.weekOfYear == h.glacierCheckWeek;
        for (uint32_t c = begin; c < end; ++c)
        {
            if (f.snowPack[c] > 0.0f && f.temperature[c] > p.meltThreshold)
            {
                float rate = (f.temperature[c] - p.meltThreshold) * p.meltRate;
                if (rate > 1.0f) rate = 1.0f;
                const float melt = f.snowPack[c] * rate;
                f.snowPack[c] -= melt;
                f.waterToGround[c] += melt;
                const float cooled = f.temperature[c] - melt * p.meltCooling;
                f.temperature[c] = cooled > 0.0f ? cooled : 0.0f;
            }
            if (firnWeek && c < h.glacierEligible.Size() && h.glacierEligible[c] != 0)
            {
                const float firn = f.snowPack[c] - h.glacierSnowFloor;
                if (firn > 0.0f)
                {
                    f.snowPack[c] -= firn;
                    context.handoff->glacierInput[c] += firn;
                }
            }
        }
    });
}

namespace
{
    // NaN maps to 0, which lies inside every range used here.
    inline float ClampRange(float v, float lo, float hi)
    {
        if (v != v) return 0.0f;
        return v < lo ? lo : (v > hi ? hi : v);
    }
}

// Finish (GDD s14, EC-20): clamp every field to its range, then the serial totals pass in cell order.
void RunFinishPass(PassContext& context, Dia::ParallelExecutor::IParallelExecutor& executor)
{
    DIA_PROFILE_SCOPE("Weather.Finish", kWeatherCategory);
    const bool timed = context.timing && context.profile;
    const auto wall0 = std::chrono::steady_clock::now();
    {
        DIA_PROFILE_SCOPE("Weather.Finish.Clamp", kWeatherCategory);
        TimedFor(context, PassId::Finish, executor, [&context](uint32_t begin, uint32_t end)
        {
            WeatherFields& f = *context.fields;
            WeatherHandoff& h = *context.handoff;
            for (uint32_t c = begin; c < end; ++c)
            {
                f.moisture[c]      = ClampRange(f.moisture[c], 0.0f, 1.0f);
                f.temperature[c]   = ClampRange(f.temperature[c], 0.0f, 1.0f);
                f.pressure[c]      = ClampRange(f.pressure[c], 0.0f, 1.0f);
                f.windSpeed[c]     = ClampRange(f.windSpeed[c], 0.0f, 1.0f);
                f.cloudCover[c]    = ClampRange(f.cloudCover[c], 0.0f, 1.0f);
                f.precipitation[c] = ClampRange(f.precipitation[c], 0.0f, 1.0f);
                f.snowPack[c]      = ClampRange(f.snowPack[c], 0.0f, 1.0f);
                f.waterToGround[c] = ClampRange(f.waterToGround[c], 0.0f, 2.0f);
                h.glacierInput[c]  = ClampRange(h.glacierInput[c], 0.0f, 2.0f);
                f.pressureAnomaly[c] = ClampRange(f.pressureAnomaly[c], -0.5f, 0.5f);
                const float w = f.windDirection[c];
                f.windDirection[c] = (w - w == 0.0f) ? Wrap2Pi(w) : 0.0f;   // non-finite -> 0
            }
        });
    }

    // Serial totals, cell order, calling thread: bit-identical at any range count.
    const auto totals0 = std::chrono::steady_clock::now();
    WeatherGridTotals& totals = *context.totals;
    const WeatherFields& f = *context.fields;
    const uint32_t n = context.tables->cellCount;
    double moistureSum = 0.0, snowSum = 0.0;
    uint32_t raining = 0;
    for (uint32_t c = 0; c < n; ++c)
    {
        moistureSum += static_cast<double>(f.moisture[c]);
        snowSum += static_cast<double>(f.snowPack[c]);
        if (f.precipitation[c] > 0.0f) ++raining;
    }
    totals.meanMoisture = n > 0 ? moistureSum / static_cast<double>(n) : 0.0;
    totals.totalSnowPack = snowSum;
    totals.rainingCellCount = raining;
    if (timed)
    {
        // The serial totals count toward the finish entry's CPU (the clamp part was added by TimedFor) and its wall.
        context.timing->cpuMicros[kProfileIndex(PassId::Finish)].fetch_add(MicrosSince(totals0), std::memory_order_relaxed);
        context.profile->wallMicros[kProfileIndex(PassId::Finish)] = MicrosSince(wall0);
    }
}

const char* PassName(uint32_t index)
{
    static const char* const kNames[WeatherStepProfile::kPassCount] =
    {
        "0 Influence", "1 Solar", "2 Pressure", "3 Wind", "4 Evaporation", "5a MoistureOut", "5b MoistureGather",
        "5c AnomalyDecay", "6a HeatOut", "6b HeatGather", "7 Orographic", "8 Precipitation", "9 SnowMelt", "Finish"
    };
    return index < WeatherStepProfile::kPassCount ? kNames[index] : "";
}

void RunPipelineUntil(PassContext& context, Dia::ParallelExecutor::IParallelExecutor& executor, PassId lastPass)
{
    ResolveForcings(context);
    RunInfluencePass(context, executor);   // pass 0; a no-op on an empty snapshot
    if (lastPass < PassId::Solar) return;
    RunSolarPass(context, executor);
    if (lastPass < PassId::Pressure) return;
    RunPressurePass(context, executor);
    if (lastPass < PassId::Wind) return;
    RunWindPass(context, executor);
    if (lastPass < PassId::Evaporation) return;
    RunEvaporationPass(context, executor);
    if (lastPass < PassId::MoistureOut) return;
    RunMoistureOutPass(context, executor);
    if (lastPass < PassId::MoistureGather) return;
    RunMoistureGatherPass(context, executor);
    if (lastPass < PassId::AnomalyDecay) return;
    RunAnomalyDecayPass(context, executor);
    if (lastPass < PassId::HeatOut) return;
    RunHeatOutPass(context, executor);
    if (lastPass < PassId::HeatGather) return;
    RunHeatGatherPass(context, executor);
    if (lastPass < PassId::Orographic) return;
    RunOrographicPass(context, executor);
    if (lastPass < PassId::Precipitation) return;
    RunPrecipitationPass(context, executor);
    if (lastPass < PassId::SnowMelt) return;
    RunSnowMeltPass(context, executor);
    if (lastPass < PassId::Finish) return;
    RunFinishPass(context, executor);
}

void RunPipeline(PassContext& context, Dia::ParallelExecutor::IParallelExecutor& executor)
{
    RunPipelineUntil(context, executor, PassId::kLast);
}

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
