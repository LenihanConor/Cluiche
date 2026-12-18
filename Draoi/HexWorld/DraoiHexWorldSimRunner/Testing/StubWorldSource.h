// Test double: an IBakedWorldSource over a scripted table of worlds, with per-world failure and empty-terrain switches.
#pragma once

#include <DraoiHexWorldSimRunner/BakedWorld.h>
#include <DraoiHexWorldSimRunner/Testing/InMemoryWorldView.h>

#include <map>
#include <string>

namespace Draoi::HexWorld::SimRunner::Testing
{
    class StubWorldSource final : public IBakedWorldSource
    {
    public:
        // Worlds not added fail to load as "unknown world".
        StubWorldSource& AddWorld(const char* name, uint32_t cells, uint64_t hash = 1) { mWorlds[name] = {cells, hash, false, ""}; return *this; }
        StubWorldSource& FailWorld(const char* name, const char* reason) { mWorlds[name] = {0, 0, true, reason}; return *this; }
        StubWorldSource& EmptyWorld(const char* name) { mWorlds[name] = {0, 0, false, ""}; mEmpty[name] = true; return *this; }

        bool Load(Dia::Core::StringCRC worldId, BakedWorld& out, WorldSourceError& err) override
        {
            mLoadCount[worldId.AsChar()]++;
            auto it = mWorlds.find(worldId.AsChar());
            if (it == mWorlds.end()) { err.message.SetText("unknown world"); return false; }
            if (it->second.fail) { err.message.SetText(it->second.reason.c_str()); return false; }
            out.id = worldId;
            out.name.SetText(worldId.AsChar());
            out.size = it->second.cells;
            out.hash = it->second.hash;
            if (mEmpty.count(worldId.AsChar()) == 0) out.terrain = std::make_unique<InMemoryWorldView>(it->second.cells);
            else out.terrain.reset();
            return true;
        }
        int LoadCount(const char* name) const { auto it = mLoadCount.find(name); return it == mLoadCount.end() ? 0 : it->second; }

    private:
        struct Entry { uint32_t cells; uint64_t hash; bool fail; std::string reason; };
        std::map<std::string, Entry> mWorlds;
        std::map<std::string, bool>  mEmpty;
        std::map<std::string, int>   mLoadCount;
    };
}
