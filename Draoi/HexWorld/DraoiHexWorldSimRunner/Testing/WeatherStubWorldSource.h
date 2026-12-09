// Test double: an IBakedWorldSource serving hand-built weather terrains by id, until a real bundle source exists.
// Unknown ids fail with a named error (the runner reports InvalidWorld), never a crash.
#pragma once

#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherWorldView.h>
#include <DraoiHexWorldSimRunner/BakedWorld.h>

#include <DiaObservation/Log/DiaLog.h>

#include <cstdio>
#include <map>
#include <memory>
#include <string>

namespace Draoi::HexWorld::SimRunner::Weather::Testing
{
    class WeatherStubWorldSource final : public IBakedWorldSource
    {
    public:
        // The terrain is copied. Adding an id again replaces it.
        WeatherStubWorldSource& AddWorld(const char* id, const ::Draoi::HexWorld::Weather::WeatherTerrain& terrain, uint64_t hash = 1)
        {
            mWorlds[id] = Entry{std::make_unique<WeatherWorldView>(terrain), hash};
            return *this;
        }

        bool Load(Dia::Core::StringCRC worldId, BakedWorld& out, WorldSourceError& err) override
        {
            ++mLoadCount;
            auto it = mWorlds.find(worldId.AsChar());
            if (it == mWorlds.end())
            {
                char buf[128];
                std::snprintf(buf, sizeof buf, "unknown world '%s'", worldId.AsChar());
                err.message.SetText(buf);
                DIA_LOG_WARNING("SimRunner", "WeatherStubWorldSource: %s", buf);
                return false;
            }
            const WeatherWorldView& stored = *it->second.view;
            out.id = worldId;
            out.name.SetText(worldId.AsChar());
            out.size = stored.CellCount();
            out.hash = it->second.hash;
            out.terrain = std::make_unique<WeatherWorldView>(stored.Terrain());
            return true;
        }

        int LoadCount() const { return mLoadCount; }

    private:
        struct Entry
        {
            std::unique_ptr<WeatherWorldView> view;
            uint64_t                          hash = 1;
        };
        std::map<std::string, Entry> mWorlds;
        int                          mLoadCount = 0;
    };
}
