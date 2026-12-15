#pragma once

#include <string>

namespace Cluiche
{
	namespace Editor
	{
		// Resolved, cwd-independent paths for the editor's persisted files.
		//   memoryPath / stubPath : under <exeDir>/../../../../out/CluicheEditor (the DiaObservation
		//                           session out root, see ObservationModuleBase::DoStart)
		//   layoutPath            : <exeDir>/assets/configs/editor-layout.json
		struct EditorPaths
		{
			std::string memoryPath;
			std::string stubPath;
			std::string layoutPath;
		};

		EditorPaths ResolveEditorPaths(const std::string& exeDir);

		// Creates the parent directory of filePath if missing. Returns true if it exists afterwards.
		bool EnsureParentDirectory(const std::string& filePath);

		// Folder of the running executable (Windows).
		std::string GetExeDirectory();
	}
}
