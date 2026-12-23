// Pikeyni - application state shared by the Windows layer and the UI.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>

#include <string>
#include <vector>

#include "core/core.h"

namespace pk {

constexpr wchar_t kAppName[] = L"Pikeyni";
constexpr wchar_t kVersion[] = L"1.0.0";
constexpr wchar_t kRepoUrl[] = L"https://github.com/hoaiphu99/pikeyni";

// messages of the hidden main window
constexpr UINT WM_APP_TRAY = WM_APP + 1;
constexpr UINT WM_APP_SHOW = WM_APP + 2;
constexpr UINT WM_APP_COMMAND = WM_APP + 3;  // wParam: Command

enum Command { kCmdSettings, kCmdConvertClipboard, kCmdCharsetBase = 100 };

struct App {
    Settings settings;
    AppMemory apps;
    std::vector<Macro> macros;
    Composer composer;

    std::wstring dir;          // data directory
    std::wstring currentExe;   // application that receives the keys
    HWND mainWnd = nullptr;    // hidden window: tray and messages
    HWND currentWnd = nullptr;

    // conversion page state, also used by the quick convert hotkey
    int convertFrom = 20;  // TCVN3
    int convertTo = kCharsetUnicode;
    ConvertOptions convertOptions;

    std::wstring ConfigFile() const { return dir + L"\\pikeyni.ini"; }
    std::wstring MacroFile() const { return dir + L"\\macro.txt"; }

    void Save() const;
    void SettingsChanged();  // apply, save and refresh
    void MacrosChanged();
    void SetVietnamese(bool on, bool byUser);
    void Toggle();
    bool ConvertClipboard();
};

extern App g_app;

// hook.cpp
bool InstallHooks();
void RemoveHooks();
void UpdateForeground();

// system.cpp
std::wstring ProcessName(HWND wnd);
bool IsElevated();
bool RelaunchElevated(const std::wstring& args);
bool ApplyAutostart(const Settings& s);
void AddTrayIcon(HWND wnd);
void UpdateTrayIcon();
void RemoveTrayIcon();
void ShowTrayMenu(HWND wnd);
HICON LetterIcon(wchar_t letter, bool filled, int size);
std::wstring ClipboardText(HWND owner);
bool SetClipboardText(HWND owner, const std::wstring& text);
struct ClipboardContent {
    std::wstring text;
    std::string rtf, html;  // "Rich Text Format" and "HTML Format"
};
ClipboardContent ReadClipboard(HWND owner);
bool WriteClipboard(HWND owner, const ClipboardContent& c);

// ui
void ShowSettingsWindow();
void RefreshSettingsWindow();
bool TranslateSettingsMessage(MSG& msg);

}  // namespace pk
