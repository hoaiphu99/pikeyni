// Core tests. A "screen" string receives the same edits an application would.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <windows.h>

#include <cstdio>

#include "../src/core/core.h"

using namespace pk;

static int fails = 0, total = 0;

static void Check(const std::string& name, const std::wstring& got, const std::wstring& want) {
    ++total;
    if (got == want) return;
    ++fails;
    std::printf("FAIL %s: got [%s] want [%s]\n", name.c_str(), Utf8(got).c_str(), Utf8(want).c_str());
}

// '\b' in keys means the Backspace key.
static std::wstring Type(Composer& c, const char* keys) {
    std::wstring screen;
    c.Reset();
    for (const char* p = keys; *p; ++p) {
        if (*p == '\b') {
            Edit e = c.Backspace();
            int n = e.swallow ? e.backspaces : 1;
            screen.erase(screen.size() - std::min<size_t>(n, screen.size()));
            screen += e.text;
            continue;
        }
        bool shift = *p >= 'A' && *p <= 'Z';
        Edit e = c.Key((wchar_t)*p, shift, false);
        if (!e.swallow) {
            screen += (wchar_t)*p;
        } else {
            screen.erase(screen.size() - std::min<size_t>(e.backspaces, screen.size()));
            screen += e.text;
        }
    }
    return screen;
}

int main() {
    Composer c;
    Settings s;
    c.Apply(s);

    Check("telex", Type(c, "tieengs Vieetj"), L"tiếng Việt");
    Check("telex dd", Type(c, "ddaay DDoong"), L"đây Đông");
    Check("telex w", Type(c, "nuowcs thuowr"), L"nước thuở");
    Check("free marking", Type(c, "toans"), L"toán");
    Check("old tone style", Type(c, "hoaf thuys"), L"hòa thúy");
    Check("double key cancels", Type(c, "ass"), L"as");
    Check("auto restore", Type(c, "windows "), L"windows ");
    Check("backspace", Type(c, "vieetj\b"), L"việ");
    Check("backspace moves tone", Type(c, "toans\b"), L"tóa");

    s.modernStyle = true;
    c.Apply(s);
    Check("modern tone style", Type(c, "hoaf thuys"), L"hoà thuý");
    s.modernStyle = false;

    s.inputMethod = kVni;
    c.Apply(s);
    Check("vni", Type(c, "tie61ng Vie65t d9i"), L"tiếng Việt đi");

    s.inputMethod = kViqr;
    c.Apply(s);
    Check("viqr", Type(c, "tie^'ng Vie^.t"), L"tiếng Việt");

    s.inputMethod = kSimpleTelex1;
    c.Apply(s);
    Check("simple telex w", Type(c, "w tuw"), L"w tư");
    s.inputMethod = kTelex;

    s.vietnamese = false;
    c.Apply(s);
    Check("english mode", Type(c, "tieengs"), L"tieengs");
    s.vietnamese = true;

    s.charset = 4;  // decomposed
    c.Apply(s);
    Check("decomposed", Type(c, "as"), L"a\x0301");
    s.charset = 40;  // VNI Windows: two units per marked letter
    c.Apply(s);
    Check("vni windows", Type(c, "as"), L"a\x00F9");
    Check("vni windows backspace", Type(c, "as\b"), L"");
    s.charset = 20;  // TCVN3
    c.Apply(s);
    Check("tcvn3", Type(c, "as"), L"\x00B8");
    s.charset = kCharsetUnicode;

    wchar_t dir[MAX_PATH];
    GetTempPathW(MAX_PATH, dir);
    std::wstring macroFile = std::wstring(dir) + L"pikeyni-test-macro.txt";
    SaveMacros(macroFile, {{L"vn", L"Việt Nam"}, {L"kg", L"không"}});
    Check("macro file round trip", std::to_wstring(LoadMacros(macroFile).size()), L"2");
    s.macroEnabled = true;
    c.Apply(s);
    c.LoadMacroTable(macroFile);
    Check("macro", Type(c, "vn kg "), L"Việt Nam không ");
    Check("macro caps", Type(c, "VN "), L"VIỆT NAM ");
    s.vietnamese = false;
    s.macroInEnglish = true;
    c.Apply(s);
    Check("macro in english mode", Type(c, "vn "), L"Việt Nam ");
    s = Settings();
    c.Apply(s);

    std::wstring out;
    ConvertOptions opt;
    ConvertText(kCharsetUnicode, 20, L"Tiếng Việt", out, opt);
    std::wstring back;
    ConvertText(20, kCharsetUnicode, out, back, opt);
    Check("tcvn3 round trip", back, L"Tiếng Việt");
    ConvertText(kCharsetUnicode, 40, L"Đường phố", out, opt);
    ConvertText(40, kCharsetUnicode, out, back, opt);
    Check("vni round trip", back, L"Đường phố");
    ConvertText(kCharsetUnicode, 4, L"á", out, opt);
    Check("to decomposed", out, L"a\x0301");
    ConvertText(4, kCharsetUnicode, out, back, opt);
    Check("from decomposed", back, L"á");
    opt.removeMarks = true;
    ConvertText(kCharsetUnicode, kCharsetUnicode, L"Đường phố Huế", out, opt);
    Check("remove marks", out, L"Duong pho Hue");
    opt = {};
    opt.upper = true;
    ConvertText(kCharsetUnicode, kCharsetUnicode, L"việt nam", out, opt);
    Check("upper", out, L"VIỆT NAM");

    AppMemory apps;
    Check("new app keeps mode", std::to_wstring(apps.Activate(L"Code.exe", false, kNewAppKeep)), L"0");
    apps.Remember(L"code.exe", true);
    Check("remembers per app", std::to_wstring(apps.Activate(L"CODE.EXE", false, kNewAppKeep)), L"1");
    Check("new app forced english", std::to_wstring(apps.Activate(L"x.exe", true, kNewAppEnglish)), L"0");

    std::wstring ini = std::wstring(dir) + L"pikeyni-test.ini";
    Settings a;
    a.inputMethod = kVni;
    a.modernStyle = true;
    SaveSettings(ini, a, apps);
    Settings b;
    AppMemory apps2;
    LoadSettings(ini, b, apps2);
    Check("settings round trip",
          std::to_wstring(b.inputMethod) + std::to_wstring(b.modernStyle) + std::to_wstring(apps2.apps().size()),
          L"112");
    DeleteFileW(ini.c_str());
    DeleteFileW(macroFile.c_str());

    std::printf("%d/%d passed\n", total - fails, total);
    return fails != 0;
}
