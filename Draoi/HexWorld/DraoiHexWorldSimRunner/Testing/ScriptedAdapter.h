// Test double: an IWorldSimAdapter that publishes deterministic layer values and records what the runner handed it.
// value(layer l, week w, cell c) = 100*w + c + 0.5*l + "offset" param; ReverseOrder7 can be made to diverge by one value.
#pragma once

#include <DraoiHexWorldSimRunner/WorldSimAdapter.h>

#include <string>
#include <vector>

namespace Draoi::HexWorld::SimRunner::Testing
{
    class ScriptedAdapter final : public IWorldSimAdapter
    {
    public:
        struct StartCall
        {
            std::string  world;
            uint32_t     cells = 0;
            SimParams    params;
            SetupList    setup;
            RunConfig    config;
        };

        explicit ScriptedAdapter(std::vector<std::string> layers = {"scripted.a", "scripted.b"}) : mLayers(std::move(layers)) {}

        // Behaviour switches.
        bool         divergeOnReverse = false;     // week 2, cell 1 of layer 0 is off by one value under ReverseOrder7
        std::string  failStartForWorld;            // Start fails for this world name
        uint32_t     failStepAtWeek = 0;           // StepWeek fails when stepping this (1-based) week
        double       cpuMsPerStep = 1.0;
        std::vector<std::string> startOrder;       // run order as seen by the adapter: "<world>/<weeks>"

        // Observations.
        std::vector<StartCall> starts;
        int stepCalls = 0;
        int committedCalls = 0;

        Dia::Core::StringCRC SimKind() const override { return Dia::Core::StringCRC("sim.scripted"); }

        bool Start(const BakedWorld& world, const SimParams& params, const SetupList& setup, const RunConfig& config, AdapterError& err) override
        {
            StartCall call;
            call.world = world.id.AsChar();
            call.cells = world.terrain ? world.terrain->CellCount() : 0;
            call.params = params;
            call.setup = setup;
            call.config = config;
            starts.push_back(call);
            startOrder.push_back(call.world + "/" + std::to_string(config.weeks));
            if (!failStartForWorld.empty() && call.world == failStartForWorld) { err.message.SetText("scripted start failure"); return false; }
            mCells = call.cells;
            mWeek = 0;
            mConfig = config;
            mOffset = 0.0;
            for (unsigned int i = 0; i < params.Size(); ++i)
                if (params[i].key == Dia::Core::StringCRC("offset")) mOffset = params[i].number;
            return true;
        }
        bool StepWeek(AdapterError& err) override
        {
            ++stepCalls;
            ++mWeek;
            if (failStepAtWeek != 0 && mWeek == failStepAtWeek) { err.message.SetText("scripted step failure"); return false; }
            return true;
        }
        void CommittedLayers(RecordingTrace& trace) override
        {
            ++committedCalls;
            std::vector<float> values(mCells);
            for (size_t l = 0; l < mLayers.size(); ++l)
            {
                for (uint32_t c = 0; c < mCells; ++c)
                {
                    values[c] = static_cast<float>(100.0 * mWeek + c + 0.5 * double(l) + mOffset);
                    if (divergeOnReverse && mConfig.executor == ExecutorKind::ReverseOrder7 && l == 0 && mWeek == 2 && c == 1) values[c] += 0.25f;
                }
                trace.AppendLayer(Dia::Core::StringCRC(mLayers[l].c_str()), mLayers[l].c_str(), values.data(), mCells);
            }
        }
        StepProfile GetLastProfile() const override
        {
            StepProfile p;
            p.cpuMs = cpuMsPerStep * double(mWeek);
            p.rangeCount = mConfig.executor == ExecutorKind::ReverseOrder7 ? 7u : 4u;
            return p;
        }

    private:
        std::vector<std::string> mLayers;
        uint32_t     mCells = 0;
        uint32_t     mWeek = 0;
        double       mOffset = 0.0;
        RunConfig    mConfig;
    };
}
