#pragma once

#include <DiaApplicationFlow/MainModule.h>
#include <DiaEditor/MVC/EditorModel.h>
#include <DiaEditor/Project/ProjectContext.h>

#include <string>
#include <vector>

namespace Cluiche
{
	namespace Editor
	{
		struct WindowState
		{
			int x = 0;
			int y = 0;
			int width = 1280;
			int height = 720;
			bool maximized = false;
			bool hasStoredState = false;
		};

		class EditorModelModule : public Dia::ApplicationFlow::MainModule
		{
		public:
			static const Dia::Core::StringCRC kTypeId;

			explicit EditorModelModule(const Dia::Core::StringCRC& instanceId);

			Dia::Editor::EditorModel& GetModel() { return mModel; }
			const Dia::Editor::EditorModel& GetModel() const { return mModel; }

			// Default game-scope discovery roots when editor.cluicheproj has no "game_roots": the deployed
			// "<exeDir>/assets" plus, when it exists, the source Assets dir of the repo layout
			// Cluiche/bin/CluicheEditor/<cfg>/x64/ -> "<exeDir>/../../../../Assets". The source root keeps the
			// `..` segments (NormalizeGamePath resolves them, so game ids match File>Open / --project).
			static void ComputeDefaultGameRoots(const char* exeDir, std::vector<std::string>& outRoots);

			void SetProjectPath(const char* path);
			const char* GetProjectPath() const;

			unsigned int GetRecentProjectCount() const;
			const char* GetRecentProject(unsigned int index) const;

			const WindowState& GetWindowState() const { return mWindowState; }
			void SaveWindowState(int x, int y, int width, int height, bool maximized);

			// Persisted editor_state (editor.cluicheproj) read/write. Off under --automation (set in DoStart):
			// Read is then a no-op and Write never touches the file.
			void SetPersistenceEnabled(bool enabled) { mPersist = enabled; }
			bool IsPersistenceEnabled() const { return mPersist; }
			void ReadEditorState(const char* cluicheprojPath);
			void WriteEditorState();

		protected:
			Dia::ApplicationFlow::StartResult DoStart() override;
			void DoUpdate(const Dia::SimTime::MainTimeContext& ctx) override;
			Dia::ApplicationFlow::StopResult DoStop() override;

		private:
			void OnDiagameProjectChanged(const Dia::Editor::ProjectContext& ctx);

			Dia::Editor::EditorModel       mModel;

			static const unsigned int kMaxProjectPathLength = 512;
			static const unsigned int kMaxRecent = 5;

			char mProjectPath[kMaxProjectPathLength];    // .cluicheproj path (bare arg)
			char mDiagamePath[kMaxProjectPathLength];    // --project=<path> arg
			char mCluicheproj[kMaxProjectPathLength];    // path of loaded .cluicheproj for writeback
			char mRestoredLastProject[kMaxProjectPathLength];

			char mRecentProjects[kMaxRecent][kMaxProjectPathLength];
			unsigned int mRecentCount;

			WindowState mWindowState;
			bool mPersist = true;
		};
	}
}
