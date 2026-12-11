// CoW shipped hydrology data: the sidecar shipped with the game is byte-identical to the copy the Draoi tests read
// (Draoi/HexWorld/DraoiHexWorldHydrology/Testing/Data), so the Draoi suites exercise exactly what CoW ships.
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
    namespace fs = std::filesystem;

    fs::path FindRepoRoot()
    {
        std::error_code ec;
        fs::path dir = fs::absolute(fs::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            if (fs::exists(dir / "Cluiche/Assets/CoW/Global/Hydrology", ec)) { return dir; }
            if (dir == dir.parent_path()) { break; }
            dir = dir.parent_path();
        }
        return {};
    }

    std::string ReadText(const fs::path& p)
    {
        std::ifstream in(p, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }
}

TEST(CoWHydrologyShipped, SidecarIsByteIdenticalToTheDraoiTestingCopy)
{
    const fs::path root = FindRepoRoot();
    ASSERT_FALSE(root.empty());
    const std::string shipped = ReadText(root / "Cluiche/Assets/CoW/Global/Hydrology/hydro_parameters.schema.json");
    const std::string copy    = ReadText(root / "Draoi/HexWorld/DraoiHexWorldHydrology/Testing/Data/hydro_parameters.schema.json");
    ASSERT_FALSE(shipped.empty());
    EXPECT_EQ(shipped, copy);
}
