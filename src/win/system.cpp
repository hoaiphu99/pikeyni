// Process names, elevation, autostart, tray icon and clipboard.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <windows.h>
#include <shellapi.h>

#include "../app.h"

namespace pk {

// ---------------------------------------------------------------------------
// processes
// ---------------------------------------------------------------------------
static std::wstring ExeOfProcess(DWORD pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return {};
    wchar_t path[1024];
    DWORD n = 1024;
    std::wstring name;
    if (QueryFullProcessImageNameW(h, 0, path, &n)) {
        name.assign(path, n);
        size_t slash = name.find_last_of(L'\\');
        if (slash != std::wstring::npos) name.erase(0, slash + 1);
    }
    CloseHandle(h);
    return name;
}

std::wstring ProcessName(HWND wnd) {
    DWORD pid = 0;
    GetWindowThreadProcessId(wnd, &pid);
    std::wstring name = ExeOfProcess(pid);
    // Store apps are hosted: the real process owns a child window.
    if (_wcsicmp(name.c_str(), L"ApplicationFrameHost.exe") == 0) {
        struct Find { DWORD host, child; } find{pid, 0};
        EnumChildWindows(
            wnd,
            [](HWND child, LPARAM lp) -> BOOL {
                auto* f = (Find*)lp;
                DWORD p = 0;
                GetWindowThreadProcessId(child, &p);
                if (p == f->host) return TRUE;
                f->child = p;
                return FALSE;
            },
            (LPARAM)&find);
        if (find.child) name = ExeOfProcess(find.child);
    }
    return name;
}

bool IsElevated() {
    HANDLE token;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION e{};
    DWORD n = 0;
    bool ok = GetTokenInformation(token, TokenElevation, &e, sizeof(e), &n) && e.TokenIsElevated;
    CloseHandle(token);
    return ok;
}

static std::wstring ExePath() {
    wchar_t path[1024];
    DWORD n = GetModuleFileNameW(nullptr, path, 1024);
    return std::wstring(path, n);
}

bool RelaunchElevated(const std::wstring& args) {
    std::wstring exe = ExePath();
    return (INT_PTR)ShellExecuteW(nullptr, L"runas", exe.c_str(), args.c_str(), nullptr, SW_SHOWNORMAL) > 32;
}

// ---------------------------------------------------------------------------
// autostart: Run key, or a logon task when Pikeyni must start elevated
// ---------------------------------------------------------------------------
static bool RunTool(std::wstring cmd) {
    wchar_t system[MAX_PATH];
    GetSystemDirectoryW(system, MAX_PATH);
    std::wstring exe = std::wstring(system) + L"\\schtasks.exe";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    cmd = L"\"" + exe + L"\" " + cmd;
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        nullptr, &si, &pi))
        return false;
    DWORD code = 1;
    if (WaitForSingleObject(pi.hProcess, 10000) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

bool ApplyAutostart(const Settings& s) {
    bool useTask = s.runAtStartup && s.runAsAdmin;
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, nullptr, 0,
                        KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return false;
    if (s.runAtStartup && !useTask) {
        std::wstring value = L"\"" + ExePath() + L"\" --autostart";
        RegSetValueExW(key, kAppName, 0, REG_SZ, (const BYTE*)value.c_str(),
                       (DWORD)((value.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(key, kAppName);
    }
    RegCloseKey(key);

    if (!IsElevated()) return !useTask;  // tasks need administrator rights
    if (useTask)
        return RunTool(L"/Create /F /TN Pikeyni /SC ONLOGON /RL HIGHEST /TR \"\\\"" + ExePath() +
                       L"\\\" --autostart\"");
    RunTool(L"/Delete /F /TN Pikeyni");
    return true;
}

// ---------------------------------------------------------------------------
// tray
// ---------------------------------------------------------------------------
HICON LetterIcon(wchar_t letter, bool filled, int size) {
    // Drawn 4x larger and box filtered down, which antialiases shape and text.
    const int k = 4, big = size * k;
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), big, -big, 1, 32, BI_RGB};
    DWORD* src = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void**)&src, nullptr, 0);
    HGDIOBJ oldBmp = SelectObject(dc, bmp);

    HBRUSH brush = CreateSolidBrush(filled ? RGB(20, 110, 90) : RGB(105, 110, 116));
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    RECT all{0, 0, big, big};
    FillRect(dc, &all, (HBRUSH)GetStockObject(BLACK_BRUSH));
    RoundRect(dc, 0, 0, big + 1, big + 1, big * 2 / 5, big * 2 / 5);
    GdiFlush();
    std::vector<bool> inside(big * big);
    for (int i = 0; i < big * big; ++i) inside[i] = (src[i] & 0xFFFFFF) != 0;

    HFONT font = CreateFontW(-big * 11 / 16, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                             ANTIALIASED_QUALITY, 0, L"Segoe UI");
    HGDIOBJ oldFont = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    DrawTextW(dc, &letter, 1, &all, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    GdiFlush();

    std::vector<DWORD> out(size * size);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            unsigned r = 0, g = 0, b = 0, n = 0;
            for (int j = 0; j < k; ++j)
                for (int i = 0; i < k; ++i) {
                    int p = (y * k + j) * big + x * k + i;
                    if (!inside[p]) continue;
                    r += (src[p] >> 16) & 255;
                    g += (src[p] >> 8) & 255;
                    b += src[p] & 255;
                    ++n;
                }
            if (n) out[y * size + x] = ((255 * n / (k * k)) << 24) | ((r / n) << 16) | ((g / n) << 8) | (b / n);
        }

    BITMAPINFO small = bi;
    small.bmiHeader.biWidth = size;
    small.bmiHeader.biHeight = -size;
    void* bits = nullptr;
    HBITMAP color = CreateDIBSection(dc, &small, DIB_RGB_COLORS, &bits, nullptr, 0);
    memcpy(bits, out.data(), out.size() * sizeof(DWORD));
    HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
    ICONINFO ii{TRUE, 0, 0, mask, color};
    HICON icon = CreateIconIndirect(&ii);

    SelectObject(dc, oldFont);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldBmp);
    DeleteObject(font);
    DeleteObject(brush);
    DeleteObject(bmp);
    DeleteObject(color);
    DeleteObject(mask);
    DeleteDC(dc);
    return icon;
}

static NOTIFYICONDATAW TrayData(HWND wnd) {
    NOTIFYICONDATAW d{sizeof(d)};
    d.hWnd = wnd;
    d.uID = 1;
    d.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    d.uCallbackMessage = WM_APP_TRAY;
    bool viet = g_app.settings.vietnamese;
    static HICON icons[2];
    if (!icons[viet])
        icons[viet] = LetterIcon(viet ? L'V' : L'E', viet, GetSystemMetrics(SM_CXSMICON));
    d.hIcon = icons[viet];
    wcscpy(d.szTip, viet ? L"Pikeyni · Tiếng Việt" : L"Pikeyni · Tiếng Anh");
    return d;
}

void AddTrayIcon(HWND wnd) {
    NOTIFYICONDATAW d = TrayData(wnd);
    Shell_NotifyIconW(NIM_ADD, &d);
}

void UpdateTrayIcon() {
    NOTIFYICONDATAW d = TrayData(g_app.mainWnd);
    Shell_NotifyIconW(NIM_MODIFY, &d);
}

void RemoveTrayIcon() {
    NOTIFYICONDATAW d = TrayData(g_app.mainWnd);
    Shell_NotifyIconW(NIM_DELETE, &d);
}

void ShowTrayMenu(HWND wnd) {
    enum { kToggle = 1, kOpen, kConvert, kSpell, kMacro, kPerApp, kExit, kIm = 20, kCs = 40 };
    Settings& s = g_app.settings;
    auto check = [](bool on) -> UINT { return MF_STRING | (on ? MF_CHECKED : 0); };

    HMENU im = CreatePopupMenu();
    const wchar_t* names[] = {L"Telex", L"VNI", L"VIQR", L"Microsoft", L"Tự định nghĩa",
                              L"Telex giản lược 1", L"Telex giản lược 2"};
    for (int i : {0, 1, 2, 5, 6, 3, 4}) {
        if (i == kUserDefined && s.userKeymap.empty()) continue;
        AppendMenuW(im, check(s.inputMethod == i), kIm + i, names[i]);
    }
    HMENU cs = CreatePopupMenu();
    for (size_t i = 0; i < Charsets().size(); ++i)
        AppendMenuW(cs, check(s.charset == Charsets()[i].id), kCs + i, Charsets()[i].name);

    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, check(s.vietnamese), kToggle,
                s.switchKey == kAltZ ? L"Gõ tiếng Việt\tAlt+Z" : L"Gõ tiếng Việt\tCtrl+Shift");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)im, L"Kiểu gõ");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)cs, L"Bảng mã");
    AppendMenuW(menu, check(s.spellCheck), kSpell, L"Kiểm tra chính tả");
    AppendMenuW(menu, check(s.macroEnabled), kMacro, L"Gõ tắt");
    AppendMenuW(menu, check(s.perApp), kPerApp, L"Nhớ kiểu gõ theo ứng dụng");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kConvert, L"Chuyển mã clipboard\tCtrl+Shift+F6");
    AppendMenuW(menu, MF_STRING, kOpen, L"Cài đặt…\tCtrl+Shift+F5");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kExit, L"Thoát");
    SetMenuDefaultItem(menu, kOpen, FALSE);

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(wnd);
    int id = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, 0, wnd, nullptr);
    PostMessageW(wnd, WM_NULL, 0, 0);
    DestroyMenu(menu);

    bool changed = true;
    if (id == kToggle) g_app.Toggle(), changed = false;
    else if (id == kOpen) ShowSettingsWindow(), changed = false;
    else if (id == kConvert) g_app.ConvertClipboard(), changed = false;
    else if (id == kSpell) s.spellCheck = !s.spellCheck;
    else if (id == kMacro) s.macroEnabled = !s.macroEnabled;
    else if (id == kPerApp) s.perApp = !s.perApp;
    else if (id == kExit) DestroyWindow(wnd), changed = false;
    else if (id >= kCs) s.charset = Charsets()[id - kCs].id;
    else if (id >= kIm) s.inputMethod = id - kIm;
    else changed = false;
    if (changed) g_app.SettingsChanged();
}

// ---------------------------------------------------------------------------
// clipboard
// ---------------------------------------------------------------------------
static bool Open(HWND owner) {
    for (int i = 0; i < 5; ++i) {
        if (OpenClipboard(owner)) return true;
        Sleep(10);
    }
    return false;
}

std::wstring ClipboardText(HWND owner) {
    std::wstring out;
    if (!Open(owner)) return out;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (auto* p = (const wchar_t*)GlobalLock(h)) {
            out.assign(p, wcsnlen(p, GlobalSize(h) / sizeof(wchar_t)));
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}

bool SetClipboardText(HWND owner, const std::wstring& text) {
    if (!Open(owner)) return false;
    EmptyClipboard();
    bool ok = false;
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
    if (h) {
        memcpy(GlobalLock(h), text.c_str(), (text.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(h);
        ok = SetClipboardData(CF_UNICODETEXT, h) != nullptr;
        if (!ok) GlobalFree(h);
    }
    CloseClipboard();
    return ok;
}

static std::string ClipboardBytes(UINT format) {
    std::string out;
    if (HANDLE h = GetClipboardData(format)) {
        if (auto* p = (const char*)GlobalLock(h)) {
            out.assign(p, strnlen(p, GlobalSize(h)));
            GlobalUnlock(h);
        }
    }
    return out;
}

static bool PutClipboard(UINT format, const void* data, size_t size) {
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!h) return false;
    memcpy(GlobalLock(h), data, size);
    GlobalUnlock(h);
    if (SetClipboardData(format, h)) return true;
    GlobalFree(h);
    return false;
}

static UINT RtfFormat() { return RegisterClipboardFormatW(L"Rich Text Format"); }
static UINT HtmlFormat() { return RegisterClipboardFormatW(L"HTML Format"); }

ClipboardContent ReadClipboard(HWND owner) {
    ClipboardContent c;
    c.text = ClipboardText(owner);
    if (!Open(owner)) return c;
    c.rtf = ClipboardBytes(RtfFormat());
    c.html = ClipboardBytes(HtmlFormat());
    CloseClipboard();
    return c;
}

bool WriteClipboard(HWND owner, const ClipboardContent& c) {
    if (!Open(owner)) return false;
    EmptyClipboard();
    bool ok = PutClipboard(CF_UNICODETEXT, c.text.c_str(), (c.text.size() + 1) * sizeof(wchar_t));
    if (!c.rtf.empty()) PutClipboard(RtfFormat(), c.rtf.c_str(), c.rtf.size() + 1);
    if (!c.html.empty()) PutClipboard(HtmlFormat(), c.html.c_str(), c.html.size() + 1);
    CloseClipboard();
    return ok;
}

}  // namespace pk
