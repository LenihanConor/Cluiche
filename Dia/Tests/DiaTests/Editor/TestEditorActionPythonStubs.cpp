#include <gtest/gtest.h>
#include <DiaEditor/EditorActions/EditorActionPythonModule.h>
#include <DiaEditor/EditorActions/EditorActionRegistry.h>

#include <chrono>
#include <filesystem>
#include <string>

using namespace Dia::Editor;

namespace
{
	std::filesystem::path MakeTempRoot()
	{
		const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
		return std::filesystem::temp_directory_path() / ("dia_pyi_test_" + std::to_string(stamp));
	}
}

TEST(EditorActionPythonStubs, EmitCreatesMissingParentDirectories)
{
	const std::filesystem::path root = MakeTempRoot();
	const std::filesystem::path file = root / "out" / "scripts" / "dia_editor.pyi";
	ASSERT_FALSE(std::filesystem::exists(root));

	EditorActionRegistry registry;
	EXPECT_TRUE(EmitPythonStubs(&registry, file.string().c_str()));
	EXPECT_TRUE(std::filesystem::exists(file));

	std::error_code ec;
	std::filesystem::remove_all(root, ec);
}

TEST(EditorActionPythonStubs, EmitIntoExistingDirectoryStillWorks)
{
	const std::filesystem::path root = MakeTempRoot();
	std::filesystem::create_directories(root);
	const std::filesystem::path file = root / "dia_editor.pyi";

	EditorActionRegistry registry;
	EXPECT_TRUE(EmitPythonStubs(&registry, file.string().c_str()));
	EXPECT_TRUE(std::filesystem::exists(file));

	std::error_code ec;
	std::filesystem::remove_all(root, ec);
}

TEST(EditorActionPythonStubs, NullPathFails)
{
	EditorActionRegistry registry;
	EXPECT_FALSE(EmitPythonStubs(&registry, nullptr));
}
