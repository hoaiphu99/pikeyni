// Entry point, hidden main window and application state changes.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include "app.h"

namespace pk {

App g_app;

static UINT g_taskbarCreated;
static constexpr wchar_t kMainClass[] = L"Pikeyni.Main";

void App::Save() const { SaveSettings(ConfigFile(), settings, apps); }

void App::SettingsChanged() {
    composer.Apply(settings);
    Save();
    UpdateTrayIcon();
    RefreshSettingsWindow();
}

void App::MacrosChanged() {
    SaveMacros(MacroFile(), macros);
    composer.LoadMacroTable(MacroFile());
}

void App::SetVietnamese(bool on, bool byUser) {
    settings.vietnamese = on;
    composer.Apply(settings);
    if (byUser) {
        if (settings.perApp) apps.Remember(currentExe, on);
        if (settings.beepOnSwitch) MessageBeep(on ? MB_ICONASTERISK : MB_OK);
        Save();
    }
    UpdateTrayIcon();
    RefreshSettingsWindow();
}

void App::Toggle() { SetVietnamese(!settings.vietnamese, true); }

bool App::ConvertClipboard() {
    ClipboardContent in = ReadClipboard(mainWnd), out;
    bool ok = !in.text.empty() && ConvertRun(convertFrom, convertTo, in.text, out.text, convertOptions);
    // A format that cannot be converted is dropped rather than left in the old charset.
    if (ok && !in.rtf.empty() && !ConvertRtf(convertFrom, convertTo, in.rtf, out.rtf, convertOptions))
        out.rtf.clear();
    if (ok && !in.html.empty() && !ConvertClipboardHtml(convertFrom, convertTo, in.html, out.html, convertOptions))
        out.html.clear();
    ok = ok && WriteClipboard(mainWnd, out);
    MessageBeep(ok ? MB_OK : MB_ICONHAND);
    return ok;
}

static LRESULT CALLBACK MainProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_APP_TRAY:
            if (lp == WM_LBUTTONUP) g_app.Toggle();
            else if (lp == WM_LBUTTONDBLCLK) ShowSettingsWindow();
            else if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU) ShowTrayMenu(wnd);
            return 0;
        case WM_APP_SHOW:
            ShowSettingsWindow();
            return 0;
        case WM_APP_COMMAND:
            if (wp == kCmdSettings) ShowSettingsWindow();
            else if (wp == kCmdConvertClipboard) g_app.ConvertClipboard();
            else if (wp >= kCmdCharsetBase) {
                g_app.settings.charset = (int)wp - kCmdCharsetBase;
                g_app.SettingsChanged();
            }
            return 0;
        case WM_ENDSESSION:
            if (wp) g_app.Save();
            return 0;
        case WM_CLOSE:
            DestroyWindow(wnd);
            return 0;
        case WM_DESTROY:
            g_app.Save();
            RemoveHooks();
            RemoveTrayIcon();
            PostQuitMessage(0);
            return 0;
    }
    if (msg == g_taskbarCreated) AddTrayIcon(wnd);  // Explorer restarted
    return DefWindowProcW(wnd, msg, wp, lp);
}

// A "portable.txt" next to the exe keeps all data in that folder, unless the
// folder cannot be written to.
static std::wstring PortableDir() {
    wchar_t path[1024];
    DWORD n = GetModuleFileNameW(nullptr, path, 1024);
    std::wstring dir(path, n);
    dir.erase(dir.find_last_of(L'\\'));
    if (GetFileAttributesW((dir + L"\\portable.txt").c_str()) == INVALID_FILE_ATTRIBUTES) return {};
    HANDLE probe = CreateFileW((dir + L"\\write.tmp").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (probe == INVALID_HANDLE_VALUE) return {};
    CloseHandle(probe);
    return dir;
}

static std::wstring DefaultDir() {
    std::wstring portable = PortableDir();
    if (!portable.empty()) return portable;
    wchar_t* base = nullptr;
    std::wstring dir = L".";
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &base)))
        dir = std::wstring(base) + L"\\" + kAppName;
    CoTaskMemFree(base);
    return dir;
}

}  // namespace pk

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    using namespace pk;
    bool autostart = false;
    std::wstring dir;
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; ++i) {
        if (!wcscmp(argv[i], L"--autostart")) autostart = true;
        else if (!wcscmp(argv[i], L"--data") && i + 1 < argc) dir = argv[++i];
    }
    LocalFree(argv);

    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\Pikeyni.SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        // A restart (elevation) waits for the old instance, otherwise show it.
        if (WaitForSingleObject(mutex, 1500) == WAIT_TIMEOUT) {
            if (HWND other = FindWindowW(kMainClass, nullptr)) {
                DWORD pid = 0;
                GetWindowThreadProcessId(other, &pid);
                AllowSetForegroundWindow(pid);
                PostMessageW(other, WM_APP_SHOW, 0, 0);
            }
            return 0;
        }
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    g_app.dir = dir.empty() ? DefaultDir() : dir;
    CreateDirectoryW(g_app.dir.c_str(), nullptr);
    LoadSettings(g_app.ConfigFile(), g_app.settings, g_app.apps);

    if (g_app.settings.runAsAdmin && !IsElevated()) {
        std::wstring args = autostart ? L"--autostart" : L"";
        if (!dir.empty()) args += L" --data \"" + dir + L"\"";
        ReleaseMutex(mutex);
        CloseHandle(mutex);
        if (RelaunchElevated(args)) return 0;
        mutex = CreateMutexW(nullptr, TRUE, L"Local\\Pikeyni.SingleInstance");  // UAC refused
    }

    // Refreshes the autostart entry, so that it follows a moved folder. The
    // logon task for an elevated start can only be written when elevated.
    if (g_app.settings.runAtStartup && (IsElevated() || !g_app.settings.runAsAdmin))
        ApplyAutostart(g_app.settings);

    g_app.macros = LoadMacros(g_app.MacroFile());
    g_app.composer.LoadKeymap(g_app.settings.userKeymap);
    g_app.composer.Apply(g_app.settings);
    g_app.composer.LoadMacroTable(g_app.MacroFile());

    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    WNDCLASSW wc{};
    wc.lpfnWndProc = MainProc;
    wc.hInstance = instance;
    wc.lpszClassName = kMainClass;
    RegisterClassW(&wc);
    g_app.mainWnd = CreateWindowExW(0, kMainClass, kAppName, WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    AddTrayIcon(g_app.mainWnd);

    if (!InstallHooks()) {
        MessageBoxW(nullptr, L"Không cài được bộ bắt phím. Hãy thử chạy lại Pikeyni.", kAppName, MB_ICONERROR);
        RemoveTrayIcon();
        return 1;
    }
    UpdateForeground();
    if (g_app.settings.showOnStartup && !autostart) ShowSettingsWindow();

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (TranslateSettingsMessage(msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    CoUninitialize();
    return 0;
}
