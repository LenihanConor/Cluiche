// TestToonLog.cpp - AC 6 (Observability): shader cook or load failure logs the file and error.

#include <gtest/gtest.h>

#include <DiaToonShading/ToonParams.h>
#include <DiaToonShading/Testing/SampleParams.h>
#include <DiaCellLayers/Testing/LogCapture.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace Dia::ToonShading;
using Dia::Attribute::ParamError;
using Dia::CellLayers::Testing::LogCapture;

namespace
{
    const char* kSidecarPath = "Dia/DiaToonShading/Testing/Data/sample_params.schema.json";

    std::string ReadSidecar()
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const std::filesystem::path candidate = dir / kSidecarPath;
            if (std::filesystem::is_regular_file(candidate, ec))
            {
                std::ifstream in(candidate, std::ios::binary);
                std::stringstream ss;
                ss << in.rdbuf();
                return ss.str();
            }
            const std::filesystem::path parent = dir.parent_path();
            if (parent == dir) break;
            dir = parent;
        }
        ADD_FAILURE() << "sidecar not found: " << kSidecarPath;
        return std::string();
    }

    const std::string& SidecarText() { static const std::string t = ReadSidecar(); return t; }
}

TEST(ToonLog, LoadNonexistentSidecarEmitsErrorWithPath)
{
    LogCapture log("TOON");

    ToonParamBlock<SampleParams> block;
    ParamError err;
    const bool ok = block.Load("", "nonexistent_file.schema.json", err);

    EXPECT_FALSE(ok);
    EXPECT_EQ(log.Errors(), 1u) << "expected exactly one error log entry";
    EXPECT_EQ(log.Errors("nonexistent_file.schema.json"), 1u) << "error message must contain the file name";
}

TEST(ToonLog, LoadValidSidecarEmitsNoError)
{
    LogCapture log("TOON");

    ToonParamBlock<SampleParams> block;
    ParamError err;
    const bool ok = block.Load(SidecarText().c_str(), "sample_params.schema.json", err);

    EXPECT_TRUE(ok);
    EXPECT_EQ(log.Errors(), 0u) << "successful load must emit no TOON error";
}
