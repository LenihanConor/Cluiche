#include "EditorPaths.h"

#include <filesystem>
#include <system_error>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

namespace Cluiche
{
	namespace Editor
	{
		namespace fs = std::filesystem;

		EditorPaths ResolveEditorPaths(const std::string& exeDir)
		{
			const fs::path exe(exeDir);
			// Same root as ObservationModuleBase::DoStart: <exeDir>/../../../../out/<appName>.
			const fs::path outRoot = (exe / ".." / ".." / ".." / ".." / "out" / "CluicheEditor").lexically_normal();

			EditorPaths p;
			p.memoryPath = (outRoot / ".memory.json").generic_string();
			p.stubPath   = (outRoot / "scripts" / "dia_editor.pyi").generic_string();
			p.layoutPath = (exe / "assets" / "configs" / "editor-layout.json").lexically_normal().generic_string();
			return p;
		}

		bool EnsureParentDirectory(const std::string& filePath)
		{
			const fs::path parent = fs::path(filePath).parent_path();
			if (parent.empty())
				return true;
			std::error_code ec;
			fs::create_directories(parent, ec);
			return fs::is_directory(parent, ec);
		}

		std::string GetExeDirectory()
		{
			char exe[MAX_PATH] = {0};
			GetModuleFileNameA(nullptr, exe, MAX_PATH);
			return fs::path(exe).parent_path().string();
		}
	}
}
