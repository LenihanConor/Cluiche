#include "DiaPythonConsoleEditor/DiaPythonConsolePlugin.h"
#include <DiaEditor/Plugin/EditorPluginRegistrationMacros.h>
#include <DiaEditor/Plugin/PluginServiceLocator.h>
#include <DiaEditor/EditorActions/EditorActionRegistryService.h>
#include <DiaEditor/EditorActions/EditorActionDescriptor.h>
#include <DiaEditor/EditorActions/EditorActionRegistry.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaPython/DiaPython.h>
#include <DiaAPI/CommandRegistry/CommandRegistry.h>

#include <atomic>
#include <string>

using namespace Dia::PythonConsole;

REGISTER_EDITOR_PLUGIN(DiaPythonConsolePlugin, "DiaPythonConsole")

const Dia::Core::StringCRC DiaPythonConsolePlugin::kUniqueId("python_console");

namespace
{
    struct OutputRedirectionGuard
    {
        ~OutputRedirectionGuard() { Dia::Python::RestoreOutput(); }
    };

    std::atomic<int> gExecuteCount{0};
    std::atomic<int> gLastExitCode{0};

    // Console semantics: a bare expression echoes its repr (like a REPL), anything else runs as statements.
    // The user's code travels hex-encoded so no quoting or escaping can break the wrapper.
    std::string WrapForConsole(const std::string& code)
    {
        static const char* kHex = "0123456789abcdef";
        std::string hex;
        hex.reserve(code.size() * 2);
        for (unsigned char c : code)
        {
            hex += kHex[c >> 4];
            hex += kHex[c & 0xF];
        }
        std::string wrapped =
            "__dia_src = bytes.fromhex('" + hex + "').decode('utf-8')\n"
            "try:\n"
            "    __dia_code = compile(__dia_src, '<console>', 'eval')\n"
            "except SyntaxError:\n"
            "    __dia_code = None\n"
            "try:\n"
            "    if __dia_code is not None:\n"
            "        __dia_val = eval(__dia_code, globals())\n"
            "        if __dia_val is not None:\n"
            "            print(repr(__dia_val))\n"
            "    else:\n"
            "        exec(compile(__dia_src, '<console>', 'exec'), globals())\n"
            "finally:\n"
            "    for __dia_n in ('__dia_src', '__dia_code', '__dia_val', '__dia_n'):\n"
            "        globals().pop(__dia_n, None)\n";
        return wrapped;
    }

    Json::Value HandleExecute(const Json::Value& params)
    {
        if (!params.isMember("code"))
            return Dia::Editor::EditorPluginBase::MakeErrorResponse("code parameter is required");

        std::string code = params["code"].asString();
        if (code.empty())
            return Dia::Editor::EditorPluginBase::MakeErrorResponse("code parameter is required");

        std::string capturedStdout;
        std::string capturedStderr;

        Dia::Python::RedirectOutput(
            [&capturedStdout](const char* text) { capturedStdout += text; },
            [&capturedStderr](const char* text) { capturedStderr += text; }
        );
        OutputRedirectionGuard guard;

        const int exitCode = Dia::Python::ExecuteString(WrapForConsole(code).c_str());
        gLastExitCode = exitCode;
        ++gExecuteCount;

        Json::Value result;
        result["stdout"] = capturedStdout;
        result["stderr"] = capturedStderr;
        result["returnValue"] = "";
        return Dia::Editor::EditorPluginBase::MakeSuccessResponse(result);
    }

    Json::Value HandleRunFile(const Json::Value& params)
    {
        if (!params.isMember("path"))
            return Dia::Editor::EditorPluginBase::MakeErrorResponse("path parameter is required");

        std::string path = params["path"].asString();
        if (path.empty())
            return Dia::Editor::EditorPluginBase::MakeErrorResponse("path parameter is required");

        std::string capturedStdout;
        std::string capturedStderr;

        Dia::Python::RedirectOutput(
            [&capturedStdout](const char* text) { capturedStdout += text; },
            [&capturedStderr](const char* text) { capturedStderr += text; }
        );
        OutputRedirectionGuard guard;

        int exitCode = Dia::Python::ExecuteScript(path.c_str());

        Json::Value result;
        result["stdout"] = capturedStdout;
        result["stderr"] = capturedStderr;
        result["exitCode"] = exitCode;
        return Dia::Editor::EditorPluginBase::MakeSuccessResponse(result);
    }
} // anonymous namespace

namespace Dia::PythonConsole {

DiaPythonConsolePlugin::DiaPythonConsolePlugin()
    : EditorPluginBase({
        "Python Console",
        "1.0.0",
        "Interactive Python REPL — execute dia_editor actions and run .py scripts",
        "dia://plugins/pythonconsole/index.html",
        Dia::Editor::LayoutMode::kDockable,
        nullptr,
        nullptr,
        false
    })
{}

void DiaPythonConsolePlugin::OnPluginLoad()
{
    DIA_LOG_INFO("Editor", "DiaPythonConsolePlugin: OnPluginLoad");

    if (!Dia::Python::IsInitialized())
    {
        bool ok = Dia::Python::Initialize("External/Python311/", "External/Python/", false);
        if (!ok)
            DIA_LOG_ERROR("Editor", "DiaPythonConsolePlugin: Failed to initialize Python interpreter");
    }

    RegisterHandler(Dia::Core::StringCRC("python_console.execute"), HandleExecute);
    RegisterHandler(Dia::Core::StringCRC("python_console.run_file"), HandleRunFile);

    if (GetServices() != nullptr)
    {
        Dia::Editor::EditorActionRegistryService* regSvc =
            GetServices()->GetService<Dia::Editor::EditorActionRegistryService>();
        if (regSvc != nullptr && regSvc->GetRegistry() != nullptr)
        {
            Dia::Editor::EditorActionRegistry* api = regSvc->GetRegistry();

            Dia::Editor::EditorActionDescriptor executeAction;
            executeAction.name           = Dia::Core::StringCRC("python_console.execute");
            executeAction.meta.description    = "Execute a Python code string in the editor's embedded interpreter. Required param: code (string). Returns { stdout, stderr, returnValue }. Runs on main thread.";
            executeAction.meta.category       = "python_console";
            executeAction.meta.owner          = "DiaPythonConsolePlugin";
            executeAction.meta.effect         = Dia::API::CommandEffect::kDestructive;  // arbitrary code can do anything
            executeAction.dispatchThread = Dia::Editor::DispatchThread::kMainThread;
            executeAction.handler        = HandleExecute;
            api->RegisterAction(executeAction);

            Dia::Editor::EditorActionDescriptor runFileAction;
            runFileAction.name           = Dia::Core::StringCRC("python_console.run_file");
            runFileAction.meta.description    = "Execute a Python script file. Required param: path (string, absolute). Returns { stdout, stderr, exitCode }. Runs on main thread.";
            runFileAction.meta.category       = "python_console";
            runFileAction.meta.owner          = "DiaPythonConsolePlugin";
            runFileAction.meta.effect         = Dia::API::CommandEffect::kDestructive;  // arbitrary code can do anything
            runFileAction.dispatchThread = Dia::Editor::DispatchThread::kMainThread;
            runFileAction.handler        = HandleRunFile;
            api->RegisterAction(runFileAction);

            Dia::Editor::EditorActionDescriptor getStateAction;
            getStateAction.name           = Dia::Core::StringCRC("python_console.get_state");
            getStateAction.meta.description    = "Returns { loaded, python_initialized, execute_count, last_exit_code } for the Python console. Read-only; used by the editor smoke journey.";
            getStateAction.meta.category       = "python_console";
            getStateAction.meta.owner          = "DiaPythonConsolePlugin";
            getStateAction.meta.effect         = Dia::API::CommandEffect::kObserve;
            getStateAction.dispatchThread = Dia::Editor::DispatchThread::kCallerThread;
            getStateAction.handler        = [](const Json::Value& /*params*/) -> Json::Value
            {
                Json::Value result;
                result["loaded"] = true;
                result["python_initialized"] = Dia::Python::IsInitialized();
                result["execute_count"] = gExecuteCount.load();
                result["last_exit_code"] = gLastExitCode.load();
                return result;
            };
            api->RegisterAction(getStateAction);

            DIA_LOG_INFO("Editor", "DiaPythonConsolePlugin: Dual-registered execute/run_file actions in EditorActionRegistry");
        }
    }
}

void DiaPythonConsolePlugin::OnPluginUnload()
{
    DIA_LOG_INFO("Editor", "DiaPythonConsolePlugin: OnPluginUnload");

    if (GetServices() != nullptr)
    {
        Dia::Editor::EditorActionRegistryService* regSvc =
            GetServices()->GetService<Dia::Editor::EditorActionRegistryService>();
        if (regSvc != nullptr && regSvc->GetRegistry() != nullptr)
        {
            regSvc->GetRegistry()->DeregisterActionsForOwner(Dia::Core::StringCRC("DiaPythonConsolePlugin"));
        }
    }

    Dia::Python::Shutdown();
}

} // namespace Dia::PythonConsole
