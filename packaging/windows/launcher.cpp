#include <windows.h>
#include <shellapi.h>
#include <string>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    std::wstring module(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, module.data(), DWORD(module.size()));
    if (!length || length >= DWORD(module.size()))
        return 1;
    module.resize(length);
    const auto slash = module.find_last_of(L"\\/");
    if (slash == std::wstring::npos)
        return 1;
    const std::wstring appDir = module.substr(0, slash + 1) + L"app";
    const std::wstring exe = appDir + L"\\HippoPlayer.exe";

    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring command = L"\"" + exe + L"\"";
    bool waitForExit = false;
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            command += L" \"";
            command += argv[i];
            command += L"\"";
            if (wcscmp(argv[i], L"--version") == 0 ||
                wcscmp(argv[i], L"--startup-smoke") == 0)
                waitForExit = true;
        }
        LocalFree(argv);
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    // Start in app/ exactly as when the inner executable is opened directly,
    // so relative runtime paths and plugin discovery match manual launching.
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        appDir.c_str(), &si, &pi)) {
        const std::wstring message = L"Could not start HippoPlayer:\n" + exe;
        MessageBoxW(nullptr, message.c_str(), L"HippoPlayer", MB_ICONERROR);
        return 1;
    }
    if (waitForExit) {
        WaitForSingleObject(pi.hProcess, INFINITE);
        DWORD code = 1;
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return int(code);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
