#include <gtest/gtest.h>

#include <ApplicationFlow/EditorPaths.h>

#include <filesystem>
#include <string>

// EditorPaths: cwd-independent resolution of the editor's memory file, python stub and layout file.

namespace
{
	namespace fs = std::filesystem;
	using Cluiche::Editor::EditorPaths;

	struct CwdGuard
	{
		fs::path mSaved = fs::current_path();
		~CwdGuard() { fs::current_path(mSaved); }
	};

	bool Under(const std::string& path, const fs::path& root)
	{
		const std::string r = root.lexically_normal().generic_string();
		return fs::path(path).lexically_normal().generic_string().rfind(r, 0) == 0;
	}
}

TEST(EditorPaths, IdenticalForDifferentWorkingDirectories)
{
	CwdGuard guard;
	const fs::path exeDir = fs::temp_directory_path() / "dia_editor_paths" / "a" / "b" / "c" / "d" / "bin";

	fs::current_path(fs::temp_directory_path());
	const EditorPaths first = Cluiche::Editor::ResolveEditorPaths(exeDir.string());

	fs::current_path(fs::path(guard.mSaved).root_path());
	const EditorPaths second = Cluiche::Editor::ResolveEditorPaths(exeDir.string());

	EXPECT_EQ(first.memoryPath, second.memoryPath);
	EXPECT_EQ(first.stubPath, second.stubPath);
	EXPECT_EQ(first.layoutPath, second.layoutPath);
}

TEST(EditorPaths, MemoryAndStubLandUnderEditorOutRoot)
{
	const fs::path exeDir = fs::temp_directory_path() / "dia_editor_paths" / "a" / "b" / "c" / "d" / "bin";
	const EditorPaths p = Cluiche::Editor::ResolveEditorPaths(exeDir.string());
	const fs::path outRoot = exeDir / ".." / ".." / ".." / ".." / "out" / "CluicheEditor";

	EXPECT_TRUE(Under(p.memoryPath, outRoot));
	EXPECT_TRUE(Under(p.stubPath, outRoot));
	EXPECT_EQ(".memory.json", fs::path(p.memoryPath).filename().string());
	EXPECT_EQ("dia_editor.pyi", fs::path(p.stubPath).filename().string());
}

TEST(EditorPaths, LayoutResolvesAgainstExeFolder)
{
	const fs::path exeDir = fs::temp_directory_path() / "dia_editor_paths" / "bin";
	const EditorPaths p = Cluiche::Editor::ResolveEditorPaths(exeDir.string());

	EXPECT_TRUE(Under(p.layoutPath, exeDir));
	EXPECT_EQ("editor-layout.json", fs::path(p.layoutPath).filename().string());
}

TEST(EditorPaths, EnsureParentDirectoryCreatesMissingFolder)
{
	const fs::path root = fs::temp_directory_path() / "dia_editor_paths_ensure";
	fs::remove_all(root);
	const fs::path file = root / "scripts" / "dia_editor.pyi";

	EXPECT_TRUE(Cluiche::Editor::EnsureParentDirectory(file.string()));
	EXPECT_TRUE(fs::is_directory(root / "scripts"));
	fs::remove_all(root);
}
