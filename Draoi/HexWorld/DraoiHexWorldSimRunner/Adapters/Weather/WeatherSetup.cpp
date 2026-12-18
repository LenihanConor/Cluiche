#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherSetup.h>

#include <cmath>
#include <cstdio>
#include <cstring>

namespace Draoi::HexWorld::SimRunner::Weather
{
    namespace
    {
        using ::Draoi::HexWorld::Weather::WeatherParameters;

        struct FloatKey
        {
            const char*             key;
            float WeatherParameters::* member;
        };

        // The sidecar's scalar simulation keys (WeatherParameters.cpp BindWeatherParameters), minus influence.* and baseline.*.
        const FloatKey kFloatKeys[] = {
            {"solar.latitude_cooling_factor", &WeatherParameters::latitudeCoolingFactor},
            {"solar.cloud_albedo", &WeatherParameters::cloudAlbedo},
            {"solar.water_heat_capacity", &WeatherParameters::waterHeatCapacity},
            {"solar.land_heat_capacity", &WeatherParameters::landHeatCapacity},
            {"solar.cloud_decay", &WeatherParameters::cloudDecay},
            {"solar.lapse_rate", &WeatherParameters::lapseRate},
            {"pressure.pressure_sensitivity", &WeatherParameters::pressureSensitivity},
            {"wind.prevailing_strength", &WeatherParameters::prevailingStrength},
            {"wind.pressure_strength", &WeatherParameters::pressureStrength},
            {"evaporation.ocean_evap_rate", &WeatherParameters::oceanEvapRate},
            {"evaporation.ground_evap_rate", &WeatherParameters::groundEvapRate},
            {"transport.moisture_transport_rate", &WeatherParameters::moistureTransportRate},
            {"transport.heat_transport_rate", &WeatherParameters::heatTransportRate},
            {"transport.anomaly_transport_rate", &WeatherParameters::anomalyTransportRate},
            {"orographic.cooling_rate", &WeatherParameters::orographicCoolingRate},
            {"orographic.condensation_temp", &WeatherParameters::condensationTemp},
            {"orographic.precip_rate", &WeatherParameters::orographicPrecipRate},
            {"precipitation.rain_threshold", &WeatherParameters::rainThreshold},
            {"precipitation.snow_threshold", &WeatherParameters::snowThreshold},
            {"precipitation.precip_rate", &WeatherParameters::precipRate},
            {"precipitation.storm_rain_threshold", &WeatherParameters::stormRainThreshold},
            {"precipitation.storm_rain_gain", &WeatherParameters::stormRainGain},
            {"snow.melt_threshold", &WeatherParameters::meltThreshold},
            {"snow.melt_rate", &WeatherParameters::meltRate},
            {"snow.melt_cooling", &WeatherParameters::meltCooling},
            {"init.initial_moisture_water", &WeatherParameters::initialMoistureWater},
            {"init.initial_moisture_land", &WeatherParameters::initialMoistureLand},
        };
        constexpr const char* kEdgeInflowKey = "boundary.edge_inflow";

        void Fail(AdapterError& err, unsigned int index, const char* command, const char* what, const char* detail = "")
        {
            char buf[256];
            std::snprintf(buf, sizeof buf, "setup[%u] %s: %s%s", index, command, what, detail);
            err.message.SetText(buf);
        }

        const SimParam* FindArg(const SetupCommand& cmd, const char* name)
        {
            const Dia::Core::StringCRC key(name);
            for (unsigned int i = 0; i < cmd.args.Size(); ++i)
            {
                if (cmd.args[i].key == key)
                {
                    return &cmd.args[i];
                }
            }
            return nullptr;
        }

        SimParam Number(const char* key, double value)
        {
            SimParam p;
            p.key = Dia::Core::StringCRC(key);
            p.number = value;
            return p;
        }

        SimParam Text(const char* key, const char* text)
        {
            SimParam p;
            p.key = Dia::Core::StringCRC(key);
            p.isText = true;
            p.text.SetText(text);
            return p;
        }

        // Reads a required numeric argument; false (with the entry named) when missing or text or not finite.
        bool NumberArg(const SetupCommand& cmd, unsigned int index, const char* name, double& out, AdapterError& err)
        {
            const SimParam* a = FindArg(cmd, name);
            if (a == nullptr || a->isText || !std::isfinite(a->number))
            {
                char tail[96];
                std::snprintf(tail, sizeof tail, "argument '%s' is missing or not a finite number", name);
                Fail(err, index, cmd.name.AsChar(), tail);
                return false;
            }
            out = a->number;
            return true;
        }
    }

    SetupCommand MakeStartWeekOffset(uint32_t weeks)
    {
        SetupCommand c;
        c.week = 0;
        c.name = Dia::Core::StringCRC(kSetupStartWeekOffset);
        c.args.Add(Number("weeks", double(weeks)));
        return c;
    }

    SetupCommand MakeApplyPreset(const char* presetId)
    {
        SetupCommand c;
        c.week = 0;
        c.name = Dia::Core::StringCRC(kSetupApplyPreset);
        c.args.Add(Text("preset", presetId));
        return c;
    }

    SetupCommand MakeSetParameter(const char* key, double value)
    {
        SetupCommand c;
        c.week = 0;
        c.name = Dia::Core::StringCRC(kSetupSetParameter);
        c.args.Add(Text("key", key));
        c.args.Add(Number("value", value));
        return c;
    }

    SetupCommand MakeStormForcing(uint32_t cell, double intensity, int32_t holdWeeks, uint32_t week)
    {
        SetupCommand c;
        c.week = week;
        c.name = Dia::Core::StringCRC(kSetupStormForcing);
        c.args.Add(Number("cell", double(cell)));
        c.args.Add(Number("intensity", intensity));
        c.args.Add(Number("hold_weeks", double(holdWeeks)));
        return c;
    }

    SetupCommand MakeStormInfluence(uint32_t cell, double strength, uint32_t radius, uint32_t week)
    {
        SetupCommand c;
        c.week = week;
        c.name = Dia::Core::StringCRC(kSetupStormInfluence);
        c.args.Add(Number("cell", double(cell)));
        c.args.Add(Number("strength", strength));
        c.args.Add(Number("radius", double(radius)));
        return c;
    }

    bool IsWeatherSetupParameter(const char* key)
    {
        if (key == nullptr)
        {
            return false;
        }
        if (std::strcmp(key, kEdgeInflowKey) == 0)
        {
            return true;
        }
        for (const FloatKey& k : kFloatKeys)
        {
            if (std::strcmp(k.key, key) == 0)
            {
                return true;
            }
        }
        return false;
    }

    bool ApplyWeatherSetupParameter(const char* key, double value, WeatherParameters& params)
    {
        if (key == nullptr)
        {
            return false;
        }
        if (std::strcmp(key, kEdgeInflowKey) == 0)
        {
            params.edgeInflow = value != 0.0;
            return true;
        }
        for (const FloatKey& k : kFloatKeys)
        {
            if (std::strcmp(k.key, key) == 0)
            {
                params.*(k.member) = static_cast<float>(value);
                return true;
            }
        }
        return false;
    }

    bool ParseWeatherSetup(const SetupList& setup, const RunConfig& config, uint32_t cellCount, WeatherSetupPlan& out, AdapterError& err)
    {
        out = WeatherSetupPlan();
        out.info.spinUpWeeks = config.spinUpWeeks;

        const Dia::Core::StringCRC nOffset(kSetupStartWeekOffset), nPreset(kSetupApplyPreset), nParam(kSetupSetParameter),
            nStorm(kSetupStormForcing), nStormInfluence(kSetupStormInfluence);

        for (unsigned int i = 0; i < setup.Size(); ++i)
        {
            const SetupCommand& cmd = setup[i];
            const char* name = cmd.name.AsChar();
            if (cmd.name == nOffset)
            {
                double weeks = 0.0;
                if (cmd.week != 0) { Fail(err, i, name, "applies before the run starts, week must be 0"); return false; }
                if (out.info.hasStartWeekOffset) { Fail(err, i, name, "given twice"); return false; }
                if (!NumberArg(cmd, i, "weeks", weeks, err)) { return false; }
                if (weeks < 0.0 || weeks > 4294967295.0 || weeks != std::floor(weeks))
                {
                    Fail(err, i, name, "weeks must be a whole number of weeks, 0 or more");
                    return false;
                }
                out.info.hasStartWeekOffset = true;
                out.info.startWeekOffset = static_cast<uint32_t>(weeks);
            }
            else if (cmd.name == nPreset)
            {
                if (cmd.week != 0) { Fail(err, i, name, "applies before the run starts, week must be 0"); return false; }
                if (out.info.hasPreset) { Fail(err, i, name, "given twice"); return false; }
                const SimParam* a = FindArg(cmd, "preset");
                if (a == nullptr || !a->isText || a->text.Length() == 0)
                {
                    Fail(err, i, name, "argument 'preset' is missing or empty");
                    return false;
                }
                if (config.spinUpWeeks != 0)
                {
                    Fail(err, i, name, "a preset run skips spin-up, spinUpWeeks must be 0");
                    return false;
                }
                out.info.hasPreset = true;
                out.presetId = Dia::Core::StringCRC(a->text.AsCStr());
                out.info.presetId = out.presetId;
            }
            else if (cmd.name == nParam)
            {
                double value = 0.0;
                if (cmd.week != 0) { Fail(err, i, name, "applies before the run starts, week must be 0"); return false; }
                const SimParam* k = FindArg(cmd, "key");
                if (k == nullptr || !k->isText || k->text.Length() == 0)
                {
                    Fail(err, i, name, "argument 'key' is missing or empty");
                    return false;
                }
                if (!NumberArg(cmd, i, "value", value, err)) { return false; }
                if (!IsWeatherSetupParameter(k->text.AsCStr()))
                {
                    Fail(err, i, name, "unknown parameter key ", k->text.AsCStr());
                    return false;
                }
                for (unsigned int p = 0; p < out.params.Size(); ++p)
                {
                    if (std::strcmp(out.params[p].key.AsCStr(), k->text.AsCStr()) == 0)
                    {
                        Fail(err, i, name, "parameter set twice: ", k->text.AsCStr());
                        return false;
                    }
                }
                if (out.params.Size() == kMaxWeatherParamSets) { Fail(err, i, name, "too many parameter overrides"); return false; }
                WeatherParamSet set;
                set.key.SetText(k->text.AsCStr());
                set.value = value;
                out.params.Add(set);
            }
            else if (cmd.name == nStorm)
            {
                double cell = 0.0, intensity = 0.0, hold = 0.0;
                if (out.info.hasStorm) { Fail(err, i, name, "given twice"); return false; }
                if (!NumberArg(cmd, i, "cell", cell, err) || !NumberArg(cmd, i, "intensity", intensity, err)
                    || !NumberArg(cmd, i, "hold_weeks", hold, err))
                {
                    return false;
                }
                if (cell < 0.0 || cell != std::floor(cell) || cell >= double(cellCount))
                {
                    char tail[96];
                    std::snprintf(tail, sizeof tail, "cell %.0f is out of range (cell count %u)", cell, cellCount);
                    Fail(err, i, name, tail);
                    return false;
                }
                if (intensity < 0.0 || intensity > 1.0) { Fail(err, i, name, "intensity must be in [0, 1]"); return false; }
                if (hold < 1.0 || hold != std::floor(hold) || hold > 65535.0)
                {
                    char tail[96];
                    std::snprintf(tail, sizeof tail, "hold_weeks %.0f must be a whole number from 1 to 65535", hold);
                    Fail(err, i, name, tail);
                    return false;
                }
                if (cmd.week < 1 || cmd.week > config.weeks)
                {
                    char tail[96];
                    std::snprintf(tail, sizeof tail, "week %u is outside the run's published weeks 1..%u", cmd.week, config.weeks);
                    Fail(err, i, name, tail);
                    return false;
                }
                out.info.hasStorm = true;
                out.info.stormSpawnCell = static_cast<uint32_t>(cell);
                out.info.stormIntensity = static_cast<float>(intensity);
                out.info.stormStartWeek = cmd.week;
                out.info.holdWeeks = static_cast<uint32_t>(hold);
                out.info.stormReleaseWeek = config.spinUpWeeks + (cmd.week - 1) + out.info.holdWeeks;
            }
            else if (cmd.name == nStormInfluence)
            {
                double cell = 0.0, strength = 0.0, radius = 0.0;
                if (out.info.hasStorm) { Fail(err, i, name, "given twice"); return false; }
                if (!NumberArg(cmd, i, "cell", cell, err) || !NumberArg(cmd, i, "strength", strength, err)
                    || !NumberArg(cmd, i, "radius", radius, err))
                {
                    return false;
                }
                if (cell < 0.0 || cell != std::floor(cell) || cell >= double(cellCount))
                {
                    char tail[96];
                    std::snprintf(tail, sizeof tail, "cell %.0f is out of range (cell count %u)", cell, cellCount);
                    Fail(err, i, name, tail);
                    return false;
                }
                if (!(strength > 0.0) || strength > 1.0) { Fail(err, i, name, "strength must be in (0, 1]"); return false; }
                if (radius < 0.0 || radius != std::floor(radius) || radius > 65535.0)
                {
                    char tail[96];
                    std::snprintf(tail, sizeof tail, "radius %.0f must be a whole number from 0 to 65535", radius);
                    Fail(err, i, name, tail);
                    return false;
                }
                if (cmd.week < 1 || cmd.week > config.weeks)
                {
                    char tail[96];
                    std::snprintf(tail, sizeof tail, "week %u is outside the run's published weeks 1..%u", cmd.week, config.weeks);
                    Fail(err, i, name, tail);
                    return false;
                }
                out.info.hasStorm = true;
                out.info.stormIsInfluence = true;
                out.info.stormSpawnCell = static_cast<uint32_t>(cell);
                out.info.stormIntensity = static_cast<float>(strength);
                out.info.stormRadius = static_cast<uint32_t>(radius);
                out.info.stormStartWeek = cmd.week;
                out.info.holdWeeks = 1;   // a one-week impulse: the published week it lands is the release week
                out.info.stormReleaseWeek = config.spinUpWeeks + (cmd.week - 1) + out.info.holdWeeks;
            }
            else
            {
                Fail(err, i, name, "unknown weather setup command");
                return false;
            }
        }
        return true;
    }
}
