#include <windows.h>
#include <shellapi.h>

#include <string>

#include "cli.h"
#include "common.h"

namespace {

typedef int(WINAPI* RunGuiFunction)();

int showGuiLoadError(const std::wstring& detail) {
    std::wstring message = L"无法加载图形界面组件 WstTJToolsGui.dll。\n\n";
    message += detail;
    message += L"\n\n可以继续使用命令行模式，例如：\n  WstTJTools.exe --help";
    MessageBoxW(nullptr, message.c_str(), L"WstTJTools", MB_ICONERROR | MB_OK);
    return 1;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    if (argc > 1) {
        const int rc = runCli(argc, argv);
        if (argv) LocalFree(argv);
        return rc;
    }
    if (argv) LocalFree(argv);

    const std::wstring dllPath = wt::joinPath(wt::exeDir(), L"WstTJToolsGui.dll");
    HMODULE gui = LoadLibraryW(dllPath.c_str());
    if (!gui) {
        const DWORD error = GetLastError();
        return showGuiLoadError(L"路径: " + dllPath + L"\n原因: " + wt::win32ErrorMessage(error));
    }

    auto runGui = reinterpret_cast<RunGuiFunction>(
        GetProcAddress(gui, "WstTJToolsRunGui"));
    if (!runGui) {
        const DWORD error = GetLastError();
        FreeLibrary(gui);
        return showGuiLoadError(L"路径: " + dllPath + L"\n原因: 导出函数缺失（" +
                                wt::win32ErrorMessage(error) + L"）");
    }

    const int rc = runGui();
    // Qt keeps process-wide state; let the process exit unload it.
    return rc;
}
