#include <DraoiHexWorldSimRunner/RunReport.h>

#include <cmath>
#include <string>

namespace Draoi::HexWorld::SimRunner
{
    namespace
    {
        Json::Value Number(double v)
        {
            return std::isfinite(v) ? Json::Value(v) : Json::Value(Json::nullValue);   // NaN/Inf are not valid JSON
        }

        const char* KindName(CheckKind k) { return k == CheckKind::Hard ? "hard" : "default"; }

        const char* StateName(CheckState s)
        {
            switch (s)
            {
            case CheckState::Pass:          return "pass";
            case CheckState::Fail:          return "fail";
            case CheckState::MagnitudeMiss: return "magnitudeMiss";
            case CheckState::Pending:       return "pending";
            case CheckState::InvalidWorld:  return "invalidWorld";
            }
            return "pending";
        }

        const char* LabelName(PerformanceLabel l)
        {
            switch (l)
            {
            case PerformanceLabel::Within:      return "within";
            case PerformanceLabel::Over:        return "over";
            case PerformanceLabel::NotMeasured: return "notMeasured";
            }
            return "notMeasured";
        }

        Json::Value NameArray(const Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String128>& list)
        {
            Json::Value a(Json::arrayValue);
            for (unsigned int i = 0; i < list.Size(); ++i)
            {
                a.append(list[i].AsCStr());
            }
            return a;
        }
    }

    const char* VerdictName(Verdict v)
    {
        switch (v)
        {
        case Verdict::Pass:            return "pass";
        case Verdict::MagnitudeMisses: return "magnitudeMisses";
        case Verdict::Incomplete:      return "incomplete";
        case Verdict::HardFail:        return "hardFail";
        case Verdict::InvalidWorld:    return "invalidWorld";
        case Verdict::Cancelled:       return "cancelled";
        }
        return "incomplete";
    }

    void BuildReportJson(const RunReport& r, Json::Value& out, bool includeEnvironment)
    {
        Json::Value root(Json::objectValue);
        root["format"] = RunReport::kFormat;
        root["version"] = RunReport::kVersion;
        root["verdict"] = VerdictName(r.verdict);

        Json::Value world(Json::objectValue);
        world["id"] = r.world.id.AsCStr();
        world["preset"] = r.world.preset.AsCStr();
        world["seed"] = static_cast<Json::UInt64>(r.world.seed);
        world["size"] = static_cast<Json::UInt>(r.world.size);
        world["revision"] = r.world.revision.AsCStr();
        root["world"] = world;

        Json::Value runs(Json::arrayValue);
        for (unsigned int i = 0; i < r.runs.Size(); ++i)
        {
            const ReportRun& run = r.runs[i];
            Json::Value o(Json::objectValue);
            o["id"] = run.id.AsCStr();
            o["weeks"] = static_cast<Json::UInt>(run.weeks);
            o["executor"] = run.executor.AsCStr();
            o["elapsedMs"] = Number(run.elapsedMs);
            if (run.error.Length() > 0)
            {
                o["error"] = run.error.AsCStr();
            }
            runs.append(o);
        }
        root["runs"] = runs;

        Json::Value checks(Json::arrayValue);
        for (unsigned int i = 0; i < r.checks.Size(); ++i)
        {
            const ReportCheck& c = r.checks[i];
            Json::Value o(Json::objectValue);
            o["name"] = c.name.AsCStr();
            o["test"] = static_cast<Json::UInt>(c.result.test);
            o["kind"] = KindName(c.result.kind);
            o["state"] = StateName(c.result.state);
            o["measured"] = Number(c.result.measured);
            o["threshold"] = Number(c.result.threshold);
            o["detail"] = c.result.detail.AsCStr();
            if (c.runs.Size() > 0)
            {
                Json::Value ids(Json::arrayValue);
                for (unsigned int k = 0; k < c.runs.Size(); ++k)
                {
                    ids.append(c.runs[k].AsCStr());
                }
                o["runs"] = ids;
            }
            if (c.result.kind == CheckKind::Hard && c.result.state == CheckState::Fail)
            {
                o["reopenSection"] = c.result.reopenSection.AsCStr();
            }
            checks.append(o);
        }
        root["checks"] = checks;

        Json::Value baseline(Json::objectValue);
        baseline["recorded"] = NameArray(r.baseline.recorded);
        baseline["missed"] = NameArray(r.baseline.missed);
        baseline["unrecorded"] = NameArray(r.baseline.unrecorded);
        root["baseline"] = baseline;

        Json::Value edge;
        r.edgeCases.ToJson(edge);
        root["edgeCases"] = edge;

        if (r.hasPerformance)
        {
            Json::Value p(Json::objectValue);
            p["maxStepMs"] = Number(r.performance.maxStepMs);
            p["meanStepMs"] = Number(r.performance.meanStepMs);
            p["p95StepMs"] = Number(r.performance.p95StepMs);
            p["wallMs"] = Number(r.performance.wallMs);
            p["label"] = LabelName(r.performance.label);
            root["performance"] = p;
        }
        if (r.hasSimBlock)
        {
            root["sim"] = r.simBlock;
        }
        if (includeEnvironment)
        {
            Json::Value e(Json::objectValue);
            e["build"] = r.environment.build.AsCStr();
            e["cores"] = static_cast<Json::UInt>(r.environment.cores);
            e["workerCap"] = static_cast<Json::UInt>(r.environment.workerCap);
            e["gitRevision"] = r.environment.gitRevision.AsCStr();
            root["environment"] = e;
        }
        out = root;
    }

    void SerializeReport(const RunReport& report, bool includeEnvironment, Dia::Core::Containers::DynamicArray<char>& bytes)
    {
        Json::Value root;
        BuildReportJson(report, root, includeEnvironment);
        Json::StreamWriterBuilder b;
        b["indentation"] = "  ";
        b["precisionType"] = "significant";
        b["precision"] = 17;
        std::string text = Json::writeString(b, root);
        text += "\n";

        bytes.RemoveAll();
        if (bytes.Capacity() < text.size())
        {
            bytes.Reserve(static_cast<unsigned int>(text.size()));
        }
        for (char c : text)
        {
            bytes.Add(c);
        }
    }
}
