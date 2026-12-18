#include <gtest/gtest.h>

#include <ApplicationFlow/Modules/EditorModelModule.h>
#include <DiaCore/CRC/StringCRC.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

// Automation isolation (automation-launch.md, AC6): with persistence off the editor neither reads nor writes
// editor_state in the .cluicheproj. (.memory.json and the saved layout are guarded in PluginLoaderModule and
// covered by the E2E byte-identical check.)

namespace
{
	using Cluiche::Editor::EditorModelModule;

	const char* kState =
		"{\n"
		"  \"name\": \"t\",\n"
		"  \"editor_state\": { \"last_project\": \"a.diagame\", \"recent_projects\": [\"a.diagame\"],\n"
		"    \"window\": { \"x\": 1, \"y\": 2, \"width\": 800, \"height\": 600, \"maximized\": false } }\n"
		"}\n";

	std::string Slurp(const std::filesystem::path& p)
	{
		std::ifstream in(p, std::ios::binary);
		std::stringstream ss;
		ss << in.rdbuf();
		return ss.str();
	}

	class EditorPersistenceTest : public ::testing::Test
	{
	protected:
		void SetUp() override
		{
			mPath = std::filesystem::temp_directory_path() / "cluiche_editor_persistence_test.cluicheproj";
			std::ofstream(mPath, std::ios::binary) << kState;
		}
		void TearDown() override { std::error_code ec; std::filesystem::remove(mPath, ec); }

		std::filesystem::path mPath;
	};
}

TEST_F(EditorPersistenceTest, PersistenceIsOnByDefault)
{
	EditorModelModule m(Dia::Core::StringCRC("persist_default"));
	EXPECT_TRUE(m.IsPersistenceEnabled());
}

TEST_F(EditorPersistenceTest, DisabledReadRestoresNothing)
{
	EditorModelModule m(Dia::Core::StringCRC("persist_read_off"));
	m.SetPersistenceEnabled(false);
	m.ReadEditorState(mPath.string().c_str());
	EXPECT_FALSE(m.GetWindowState().hasStoredState);
	EXPECT_EQ(m.GetRecentProjectCount(), 0u);
}

TEST_F(EditorPersistenceTest, DisabledWriteLeavesFileByteIdentical)
{
	EditorModelModule m(Dia::Core::StringCRC("persist_write_off"));
	m.SetPersistenceEnabled(false);
	m.ReadEditorState(mPath.string().c_str());
	m.SaveWindowState(10, 20, 300, 400, true);   // would normally rewrite the file
	m.WriteEditorState();
	EXPECT_EQ(Slurp(mPath), std::string(kState));
}

TEST_F(EditorPersistenceTest, EnabledReadAndWriteStillWork)
{
	EditorModelModule m(Dia::Core::StringCRC("persist_on"));
	m.ReadEditorState(mPath.string().c_str());
	EXPECT_TRUE(m.GetWindowState().hasStoredState);
	EXPECT_EQ(m.GetWindowState().width, 800);
	m.SaveWindowState(10, 20, 300, 400, true);
	EXPECT_NE(Slurp(mPath), std::string(kState));
}
