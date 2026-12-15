////////////////////////////////////////////////////////////////////////////////
// CluicheEditor entry point — v2 bootstrap
//
// Project path injection:
//   The project path is NOT parsed here.  EditorModelModule::DoStart() reads
//   GetCommandLineW() directly, which is process-wide and always available.
//   This avoids any coupling between Main and individual modules.
//
// Module registration:
//   Each module's .cpp registers itself at static-init time via DIA_MODULE.
//   As long as those translation units are linked in, no explicit include or
//   call is needed here.
////////////////////////////////////////////////////////////////////////////////
#include <windows.h>
#include <stdio.h>
#include <include/cef_app.h>

#include <DiaUICEF/CEFProcessHandler.h>

#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/TypeRegistry.h>
#include <DiaApplicationFlow/Manifest/ApplicationManifestLoaderV2.h>
#include <DiaApplicationFlow/Manifest/ApplicationManifestV3.h>

#include <CoW/Editor/CoWEditor.h>

#include <ApplicationFlow/EditorLaunchOptions.h>
#include <ApplicationFlow/EditorReadiness.h>

#include <chrono>
#include <memory>
#include <thread>

namespace
{
    // Under --automation a start-up failure prints DIA_FAILED (and goes to the ready file if one was given).
    void ReportStartupFailure(const char* reason)
    {
        const Cluiche::Editor::EditorLaunchOptions& launch = Cluiche::Editor::EditorLaunchOptions::Get();
        if (!launch.Automation())
            return;
        Cluiche::Editor::ReadinessReporter reporter(true);
        Cluiche::Editor::StdoutReadinessSink stdoutSink;
        reporter.AddSink(&stdoutSink);
        const std::string readyFile = launch.EffectiveReadyFile();
        Cluiche::Editor::FileReadinessSink fileSink(readyFile);
        if (!readyFile.empty())
            reporter.AddSink(&fileSink);
        reporter.Fail(reason);
    }
}

int APIENTRY wWinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/, LPWSTR /*lpCmdLine*/, int /*nCmdShow*/)
{
    // CEF subprocess guard: must come before ANY Dia initialization.
    CefMainArgs mainArgs(hInstance);
    CefRefPtr<Dia::UICEF::CEFProcessHandler> cefApp = new Dia::UICEF::CEFProcessHandler("");
    int exitCode = CefExecuteProcess(mainArgs, cefApp.get(), nullptr);
    if (exitCode >= 0)
        return exitCode;

    // Keep the CoWEditor static library linked so its REGISTER_EDITOR_PLUGIN static initialisers run
    // before PluginLoaderModule loads plugins (an unreferenced static lib can be dropped by the linker).
    CoW::Editor::RegisterCoWEditorPlugins();

    // Heap-allocate manifest — the struct grows with module/channel count and
    // can overflow the default 1MB stack (see CluicheTest/Main.cpp for the same
    // pattern). Application holds it by const reference, so it must outlive app.
    std::unique_ptr<Dia::ApplicationFlow::ApplicationManifestV3> manifestOwner(
        new Dia::ApplicationFlow::ApplicationManifestV3());
    Dia::ApplicationFlow::ApplicationManifestV3& manifest = *manifestOwner;
    Dia::ApplicationFlow::LoadResult loadResult =
        Dia::ApplicationFlow::ApplicationManifestLoaderV2::LoadFromFile("assets/configs/editor.diaapp", manifest);

    if (loadResult != Dia::ApplicationFlow::LoadResult::kSuccess)
    {
        ReportStartupFailure("failed to load manifest 'assets/configs/editor.diaapp'");
        printf("CluicheEditor: failed to load manifest 'assets/configs/editor.diaapp' (result: %d)\n",
               static_cast<int>(loadResult));
        return 1;
    }

    Dia::ApplicationFlow::TypeRegistry& registry = Dia::ApplicationFlow::TypeRegistry::Global();
    Dia::ApplicationFlow::Application app(manifest, registry);

    if (!app.Start())
    {
        ReportStartupFailure("application failed to start");
        printf("CluicheEditor: application failed to start\n");
        return 1;
    }

    // Frame-paced main loop at 120 Hz.  The editor is GUI-only; an uncapped
    // loop wastes CPU spinning without matching renderer output.  Sleep off
    // any time left in the frame budget after Update returns.
    using Clock    = std::chrono::steady_clock;
    using Duration = std::chrono::duration<float>;
    constexpr Duration kFrameBudget{1.0f / 120.0f};

    auto lastFrameStart = Clock::now();
    while (true)
    {
        const auto frameStart = Clock::now();
        const float deltaTime = std::chrono::duration_cast<Duration>(frameStart - lastFrameStart).count();
        lastFrameStart = frameStart;

        if (!app.Update(deltaTime))
            break;

        const auto elapsed   = Clock::now() - frameStart;
        const auto remaining = kFrameBudget - elapsed;
        if (remaining.count() > 0.0f)
            std::this_thread::sleep_for(remaining);
    }
    return app.GetExitCode();
}
