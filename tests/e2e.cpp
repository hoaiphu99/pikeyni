// End to end test on a live desktop. It starts Pikeyni with a temporary data
// folder, opens two edit windows under different exe names, types into them
// with SendInput and checks the text. It also saves screenshots of every page.
//   e2e.exe <Pikeyni.exe> <work folder>
// Do not touch the keyboard or mouse while it runs.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <windows.h>
#include <gdiplus.h>

#include <cstdio>
#include <string>

static int fails = 0;

static std::string U8(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

// --- the helper window -------------------------------------------------------
static LRESULT CALLBACK HelperProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_SETFOCUS) SetFocus(GetDlgItem(wnd, 1));
    if (msg == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcW(wnd, msg, wp, lp);
}

static int Helper(const wchar_t* title, int x) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = HelperProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"Pikeyni.E2E";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassW(&wc);
    HWND wnd = CreateWindowW(wc.lpszClassName, title, WS_OVERLAPPEDWINDOW | WS_VISIBLE, x, 100, 500, 200, 0, 0,
                             wc.hInstance, 0);
    CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_WANTRETURN, 0, 0, 480, 160, wnd,
                  (HMENU)1, wc.hInstance, 0);
    SetFocus(GetDlgItem(wnd, 1));
    MSG m;
    while (GetMessageW(&m, 0, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}

// --- input -------------------------------------------------------------------
static void Key(WORD vk, bool up) {
    INPUT i{};
    i.type = INPUT_KEYBOARD;
    i.ki.wVk = vk;
    i.ki.wScan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    i.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
    SendInput(1, &i, sizeof(i));
    Sleep(8);
}

static bool Focus(HWND wnd) {
    for (int attempt = 0; attempt < 10; ++attempt) {
        if (GetForegroundWindow() == wnd) return true;
        Key(0xE8, false);  // unassigned key: grants the right to change the foreground
        Key(0xE8, true);
        SetForegroundWindow(wnd);
        Sleep(150);
    }
    return GetForegroundWindow() == wnd;
}

static void Require(HWND wnd) {
    if (GetForegroundWindow() != wnd) {
        std::printf("ABORT: the test window lost the focus\n");
        ExitProcess(2);
    }
}

static void Type(HWND wnd, const char* keys) {
    for (const char* p = keys; *p; ++p) {
        Require(wnd);
        bool shift = *p >= 'A' && *p <= 'Z';
        WORD vk = *p == '\b' ? VK_BACK : *p == '\n' ? VK_RETURN : *p == ' ' ? VK_SPACE
                  : (WORD)(*p >= 'a' && *p <= 'z' ? *p - 32 : *p);
        if (shift) Key(VK_SHIFT, false);
        Key(vk, false);
        Key(vk, true);
        if (shift) Key(VK_SHIFT, true);
        Sleep(12);
    }
    Sleep(250);
}

static void CtrlShift(HWND wnd) {
    Require(wnd);
    Key(VK_LCONTROL, false);
    Key(VK_LSHIFT, false);
    Key(VK_LSHIFT, true);
    Key(VK_LCONTROL, true);
    Sleep(250);
}

static std::wstring TextOf(HWND wnd) {
    wchar_t buf[512] = {};
    SendMessageW(GetDlgItem(wnd, 1), WM_GETTEXT, 512, (LPARAM)buf);
    return buf;
}

static void Clear(HWND wnd) {
    SendMessageW(GetDlgItem(wnd, 1), WM_SETTEXT, 0, (LPARAM)L"");
    // a click resets the engine, as it does for a real user
    Key(VK_LCONTROL, false);
    Key(VK_LCONTROL, true);
}

static void Check(const char* name, const std::wstring& got, const std::wstring& want) {
    if (got == want) {
        std::printf("ok   %s\n", name);
    } else {
        ++fails;
        std::printf("FAIL %s: got [%s] want [%s]\n", name, U8(got).c_str(), U8(want).c_str());
    }
}

// --- screenshots -------------------------------------------------------------
static void Capture(HWND wnd, const std::wstring& path) {
    RECT r;
    GetClientRect(wnd, &r);
    HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, r.right, r.bottom);
    SelectObject(dc, bmp);
    PrintWindow(wnd, dc, 1 /*client only*/ | 2 /*full content*/);
    {
        Gdiplus::Bitmap image(bmp, nullptr);
        CLSID png{0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
        image.Save(path.c_str(), &png, nullptr);
    }
    DeleteObject(bmp);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
}

static PROCESS_INFORMATION Start(std::wstring cmd) {
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        std::printf("cannot start a process, error %lu: %s\n", GetLastError(), U8(cmd).c_str());
        ExitProcess(2);
    }
    return pi;
}

static HWND WaitWindow(const wchar_t* cls, const wchar_t* title) {
    for (int i = 0; i < 100; ++i) {
        if (HWND w = FindWindowW(cls, title)) return w;
        Sleep(100);
    }
    return nullptr;
}

int wmain(int argc, wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (argc == 4 && !wcscmp(argv[1], L"--window")) return Helper(argv[2], _wtoi(argv[3]));
    if (argc != 3) return 2;
    std::wstring app = argv[1], work = argv[2];
    CreateDirectoryW(work.c_str(), nullptr);
    for (const wchar_t* other : {L"EVKey", L"UniKey MainWnd"})
        if (FindWindowW(other, nullptr)) std::printf("warning: another input method is running\n");
    DeleteFileW((work + L"\\pikeyni.ini").c_str());
    if (FindWindowW(L"Pikeyni.Main", nullptr)) {
        std::printf("Close the running Pikeyni first.\n");
        return 2;
    }

    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring a = work + L"\\e2e_editor.exe", b = work + L"\\e2e_chat.exe";
    CopyFileW(self, a.c_str(), FALSE);
    CopyFileW(self, b.c_str(), FALSE);

    PROCESS_INFORMATION pa = Start(L"\"" + a + L"\" --window EditorE2E 60");
    HWND editor = WaitWindow(L"Pikeyni.E2E", L"EditorE2E"), chat = nullptr;
    PROCESS_INFORMATION pb{};
    PROCESS_INFORMATION pp = Start(L"\"" + app + L"\" --data \"" + work + L"\"");
    HWND settings = WaitWindow(L"Pikeyni.Settings", nullptr);
    Sleep(800);

    Gdiplus::GdiplusStartupInput gin;
    ULONG_PTR token;
    Gdiplus::GdiplusStartup(&token, &gin, nullptr);

    if (editor && settings) {
        UINT dpi = GetDpiForWindow(settings);
        auto click = [&](int x, int y) {
            LPARAM p = MAKELPARAM(MulDiv(x, dpi, 96), MulDiv(y, dpi, 96));
            PostMessageW(settings, WM_MOUSEMOVE, 0, p);
            PostMessageW(settings, WM_LBUTTONDOWN, MK_LBUTTON, p);
            PostMessageW(settings, WM_LBUTTONUP, 0, p);
            PostMessageW(settings, WM_MOUSEMOVE, 0, MAKELPARAM(MulDiv(400, dpi, 96), 2));
            Sleep(500);
        };

        if (!Focus(editor)) {
            std::printf("ABORT: cannot focus the test window\n");
            fails = 1;
        } else {
            Sleep(300);
            Type(editor, "tieengs Vieetj ddaay");
            Check("telex in a real window", TextOf(editor), L"tiếng Việt đây");
            Clear(editor);
            Type(editor, "toans\b");
            Check("backspace keeps the tone", TextOf(editor), L"tóa");
            Clear(editor);
            Type(editor, "windows hoaf\n");
            Check("restore and enter", TextOf(editor), L"windows hòa\r\n");

            Clear(editor);
            CtrlShift(editor);
            Type(editor, "tieengs");
            Check("ctrl+shift switches to English", TextOf(editor), L"tieengs");

            // Started only now, so that Pikeyni has never seen it.
            pb = Start(L"\"" + b + L"\" --window ChatE2E 600");
            chat = WaitWindow(L"Pikeyni.E2E", L"ChatE2E");
            Focus(chat);
            Sleep(400);
            Type(chat, "as");  // a new application keeps the current mode: English
            Check("new app keeps the mode", TextOf(chat), L"as");
            Clear(chat);
            CtrlShift(chat);
            Type(chat, "as");
            Check("chat switched to Vietnamese", TextOf(chat), L"á");

            Focus(editor);
            Sleep(400);
            Clear(editor);
            Type(editor, "as");
            Check("editor remembers English", TextOf(editor), L"as");

            Focus(chat);
            Sleep(400);
            Clear(chat);
            Type(chat, "as");
            Check("chat remembers Vietnamese", TextOf(chat), L"á");
        }

        const int sidebarY[] = {82, 118, 154, 190, 226, 262};
        const wchar_t* names[] = {L"general", L"apps", L"macros", L"convert", L"system", L"about"};
        for (int i = 0; i < 6; ++i) {
            click(90, sidebarY[i]);
            Capture(settings, work + L"\\page-" + names[i] + L".png");
        }
    } else {
        std::printf("FAIL: windows did not appear\n");
        fails = 1;
    }

    if (HWND main = FindWindowW(L"Pikeyni.Main", nullptr)) PostMessageW(main, WM_CLOSE, 0, 0);
    if (editor) PostMessageW(editor, WM_CLOSE, 0, 0);
    if (chat) PostMessageW(chat, WM_CLOSE, 0, 0);
    HANDLE all[] = {pp.hProcess, pa.hProcess, pb.hProcess};
    if (WaitForMultipleObjects(3, all, TRUE, 5000) != WAIT_OBJECT_0)
        for (HANDLE h : all) TerminateProcess(h, 1);
    Gdiplus::GdiplusShutdown(token);
    std::printf(fails ? "%d failure(s)\n" : "all passed\n", fails);
    return fails != 0;
}
