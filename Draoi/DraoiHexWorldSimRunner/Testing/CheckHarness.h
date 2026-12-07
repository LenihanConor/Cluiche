// Test harness: every check needs a pass trace and a fail trace row that behaves. Reusable by any game.
#pragma once

#include <DraoiHexWorldSimRunner/CheckGuards.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedTrace.h>
#include <DraoiHexWorldSimRunner/WorldSimTrace.h>

#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Draoi::HexWorld::SimRunner::Testing
{
    using TraceBuilder = std::function<std::unique_ptr<IWorldSimTrace>()>;   // any trace kind; a lambda returning unique_ptr<Derived> converts

    // One row per registered check id. Comparison builders are set only for two-trace checks.
    struct CheckRow
    {
        std::string  id;
        TraceBuilder passTrace;
        TraceBuilder failTrace;
        TraceBuilder passComparison;
        TraceBuilder failComparison;
    };

    // One problem string per violation of the harness contract; empty when every check has a row that behaves.
    inline std::vector<std::string> HarnessProblems(const std::vector<const ICheck*>& checks, const std::vector<CheckRow>& rows)
    {
        std::vector<std::string> problems;

        for (const ICheck* check : checks)
        {
            const CheckRow* row = nullptr;
            for (const CheckRow& r : rows)
                if (Dia::Core::StringCRC(r.id.c_str()) == check->Id()) { row = &r; break; }
            if (row == nullptr)
            {
                problems.push_back(std::string("no pass+fail trace row for check ") + check->Id().AsChar());
                continue;
            }
            const std::string id = check->Id().AsChar();
            const CheckKind kind = check->Kind();

            auto run = [&](const TraceBuilder& trace, const TraceBuilder& cmp) {
                std::unique_ptr<IWorldSimTrace> primary = trace();
                std::unique_ptr<IWorldSimTrace> second = cmp ? cmp() : nullptr;
                WorldInfo world;
                world.view = &primary->World();   // the trace's own terrain view
                const CheckInputs inputs{*primary, second.get(), world};
                return EvaluateWithGuards(*check, inputs);
            };

            const CheckResult pass = run(row->passTrace, row->passComparison);
            if (pass.state != CheckState::Pass) problems.push_back(id + ": pass trace did not return Pass");
            if (pass.detail.Length() == 0) problems.push_back(id + ": pass detail empty");

            const CheckResult fail = run(row->failTrace, row->failComparison);
            const CheckState expected = (kind == CheckKind::Hard) ? CheckState::Fail : CheckState::MagnitudeMiss;
            if (fail.state != expected) problems.push_back(id + ": fail trace did not return the failing state for its kind");
            if (fail.detail.Length() == 0) problems.push_back(id + ": fail detail empty");
            if (std::isnan(fail.measured) && kind == CheckKind::Default) problems.push_back(id + ": measured not populated");
            if (kind == CheckKind::Hard && fail.state == CheckState::Fail && fail.reopenSection.Length() == 0 &&
                check->Test() != 7 && check->Test() != 9)
                problems.push_back(id + ": hard fail has no reopenSection");
        }
        return problems;
    }
}
