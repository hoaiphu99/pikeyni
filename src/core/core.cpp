// SPDX-License-Identifier: GPL-2.0-or-later
#include "core.h"

#include <windows.h>

#include <algorithm>
#include <cwctype>

#include "unikey.h"
#include "vnconv.h"

namespace pk {

// ---------------------------------------------------------------------------
// text and files
// ---------------------------------------------------------------------------
static std::string Narrow(UINT cp, const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(cp, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(cp, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

static std::wstring Widen(UINT cp, const char* p, int len) {
    if (len <= 0) return {};
    int n = MultiByteToWideChar(cp, 0, p, len, nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(cp, 0, p, len, w.data(), n);
    return w;
}

std::string Utf8(const std::wstring& w) { return Narrow(CP_UTF8, w); }
std::wstring Wide(const std::string& s) { return Widen(CP_UTF8, s.data(), (int)s.size()); }

static bool ReadAll(const std::wstring& path, std::string& data) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(h, &size) && size.QuadPart < 64 * 1024 * 1024;
    if (ok) {
        data.resize((size_t)size.QuadPart);
        DWORD got = 0;
        ok = data.empty() || (ReadFile(h, data.data(), (DWORD)data.size(), &got, nullptr) &&
                              got == data.size());
    }
    CloseHandle(h);
    return ok;
}

// Write to a temporary file first so that a crash cannot truncate the target.
static bool WriteAll(const std::wstring& path, const std::string& data) {
    std::wstring tmp = path + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    bool ok = WriteFile(h, data.data(), (DWORD)data.size(), &put, nullptr) && put == data.size();
    CloseHandle(h);
    ok = ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
    if (!ok) DeleteFileW(tmp.c_str());
    return ok;
}

static std::vector<std::wstring> Lines(const std::string& data) {
    size_t start = data.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
    std::vector<std::wstring> out;
    while (start < data.size()) {
        size_t end = data.find('\n', start);
        if (end == std::string::npos) end = data.size();
        std::string line = data.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        out.push_back(Wide(line));
        start = end + 1;
    }
    return out;
}

// ---------------------------------------------------------------------------
// charsets
// ---------------------------------------------------------------------------
const std::vector<Charset>& Charsets() {
    static const std::vector<Charset> list = {
        {kCharsetUnicode, L"Unicode dựng sẵn"},
        {CONV_CHARSET_UNIDECOMPOSED, L"Unicode tổ hợp"},
        {CONV_CHARSET_TCVN3, L"TCVN3 (ABC)"},
        {CONV_CHARSET_VNIWIN, L"VNI Windows"},
        {CONV_CHARSET_VIQR, L"VIQR"},
        {CONV_CHARSET_WINCP1258, L"Vietnamese locale CP 1258"},
        {CONV_CHARSET_UNIUTF8, L"UTF-8 literal"},
        {CONV_CHARSET_UNIREF, L"NCR Decimal"},
        {CONV_CHARSET_UNIREF_HEX, L"NCR Hex"},
        {CONV_CHARSET_UNI_CSTRING, L"Unicode C string"},
        {CONV_CHARSET_VPS, L"VPS"},
        {CONV_CHARSET_VISCII, L"VISCII"},
        {CONV_CHARSET_BKHCM1, L"BK HCM 1"},
        {CONV_CHARSET_BKHCM2, L"BK HCM 2"},
        {CONV_CHARSET_VIETWAREX, L"Vietware X"},
        {CONV_CHARSET_VIETWAREF, L"Vietware F"},
        {CONV_CHARSET_VNIMAC, L"VNI Mac"},
        {CONV_CHARSET_ISC, L"ISC"},
    };
    return list;
}

const wchar_t* CharsetName(int id) {
    for (const auto& c : Charsets())
        if (c.id == id) return c.name;
    return Charsets().front().name;
}

// ---------------------------------------------------------------------------
// per-application memory
// ---------------------------------------------------------------------------
std::wstring AppMemory::Key(const std::wstring& exe) {
    std::wstring k = exe;
    if (!k.empty()) CharLowerBuffW(k.data(), (DWORD)k.size());
    return k;
}

bool AppMemory::Activate(const std::wstring& exe, bool current, int newAppMode) {
    std::wstring k = Key(exe);
    auto it = apps_.find(k);
    if (it != apps_.end()) return it->second;
    bool mode = newAppMode == kNewAppVietnamese ? true
                : newAppMode == kNewAppEnglish  ? false
                                                : current;
    apps_[k] = mode;
    return mode;
}

void AppMemory::Remember(const std::wstring& exe, bool vietnamese) {
    if (!exe.empty()) apps_[Key(exe)] = vietnamese;
}

// ---------------------------------------------------------------------------
// settings (UTF-8 ini file)
// ---------------------------------------------------------------------------
namespace {
struct IntField { const wchar_t* name; int Settings::* field; int min, max; };
struct BoolField { const wchar_t* name; bool Settings::* field; };

const IntField kInts[] = {
    {L"inputMethod", &Settings::inputMethod, 0, 6},
    {L"charset", &Settings::charset, 0, 43},
    {L"switchKey", &Settings::switchKey, 0, 1},
    {L"newAppMode", &Settings::newAppMode, 0, 2},
};
const BoolField kBools[] = {
    {L"vietnamese", &Settings::vietnamese},
    {L"freeMarking", &Settings::freeMarking},
    {L"modernStyle", &Settings::modernStyle},
    {L"spellCheck", &Settings::spellCheck},
    {L"autoRestore", &Settings::autoRestore},
    {L"macroEnabled", &Settings::macroEnabled},
    {L"macroInEnglish", &Settings::macroInEnglish},
    {L"perApp", &Settings::perApp},
    {L"useClipboard", &Settings::useClipboard},
    {L"fixAutocomplete", &Settings::fixAutocomplete},
    {L"runAtStartup", &Settings::runAtStartup},
    {L"runAsAdmin", &Settings::runAsAdmin},
    {L"showOnStartup", &Settings::showOnStartup},
    {L"beepOnSwitch", &Settings::beepOnSwitch},
};
}  // namespace

bool LoadSettings(const std::wstring& file, Settings& s, AppMemory& apps) {
    std::string data;
    if (!ReadAll(file, data)) return false;
    std::wstring section;
    for (const auto& line : Lines(data)) {
        if (line.empty() || line[0] == L';') continue;
        if (line[0] == L'[') { section = line; continue; }
        size_t eq = line.rfind(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring key = line.substr(0, eq), value = line.substr(eq + 1);
        if (section == L"[apps]") {
            apps.Remember(key, value == L"1");
            continue;
        }
        if (key == L"userKeymap") s.userKeymap = value;
        for (const auto& f : kInts)
            if (key == f.name) {
                int v = _wtoi(value.c_str());
                if (v >= f.min && v <= f.max) s.*f.field = v;
            }
        for (const auto& f : kBools)
            if (key == f.name) s.*f.field = value == L"1";
    }
    return true;
}

bool SaveSettings(const std::wstring& file, const Settings& s, const AppMemory& apps) {
    std::wstring out = L"; Pikeyni\n[general]\n";
    for (const auto& f : kInts) out += std::wstring(f.name) + L"=" + std::to_wstring(s.*f.field) + L"\n";
    for (const auto& f : kBools) out += std::wstring(f.name) + (s.*f.field ? L"=1\n" : L"=0\n");
    out += L"userKeymap=" + s.userKeymap + L"\n[apps]\n";
    for (const auto& [exe, viet] : apps.apps()) out += exe + (viet ? L"=1\n" : L"=0\n");
    return WriteAll(file, Utf8(out));
}

// ---------------------------------------------------------------------------
// macros: same file format as UniKey ("shortcut:expansion", UTF-8)
// ---------------------------------------------------------------------------
static const char kMacroHeader[] = "\xEF\xBB\xBF;DO NOT DELETE THIS LINE*** version=1 ***\n";

std::vector<Macro> LoadMacros(const std::wstring& file) {
    std::vector<Macro> out;
    std::string data;
    if (!ReadAll(file, data)) return out;
    for (const auto& line : Lines(data)) {
        if (line.empty() || line[0] == L';') continue;
        size_t colon = line.find(L':');
        if (colon == 0 || colon == std::wstring::npos) continue;
        out.emplace_back(line.substr(0, std::min(colon, kMaxMacroKey)),
                         line.substr(colon + 1, kMaxMacroText));
        if (out.size() >= kMaxMacros) break;
    }
    return out;
}

bool SaveMacros(const std::wstring& file, const std::vector<Macro>& macros) {
    std::string out = kMacroHeader;
    for (const auto& [k, v] : macros) out += Utf8(k) + ":" + Utf8(v) + "\n";
    return WriteAll(file, out);
}

// ---------------------------------------------------------------------------
// typing
// ---------------------------------------------------------------------------
Composer::Composer() {
    static bool ready = false;
    if (!ready) {
        UnikeySetup();
        ready = true;
    }
    Apply(s_);
}

void Composer::Apply(const Settings& s) {
    s_ = s;
    UnikeyOptions o;
    CreateDefaultUnikeyOptions(&o);
    o.freeMarking = s.freeMarking;
    o.modernStyle = s.modernStyle;
    o.spellCheckEnabled = s.spellCheck;
    o.autoNonVnRestore = s.spellCheck && s.autoRestore;
    o.macroEnabled = s.macroEnabled;
    o.alwaysMacro = s.macroEnabled && s.macroInEnglish;
    UnikeySetOptions(&o);

    int im = s.inputMethod;
    if (im == kUserDefined && !keymapLoaded_) im = kTelex;
    UnikeySetInputMethod((UkInputMethod)im);
    UnikeySetOutputCharset(s.charset);
    UnikeySetVietMode(s.vietnamese);
}

bool Composer::LoadMacroTable(const std::wstring& file) {
    // The engine rewrites files without a version header, so only hand it
    // files written by SaveMacros. An empty list clears the engine table.
    if (GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES) SaveMacros(file, {});
    return UnikeyLoadMacroTable(Utf8(file).c_str()) != 0;
}

bool Composer::LoadKeymap(const std::wstring& file) {
    if (file.empty() || GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    keymapLoaded_ = UnikeyLoadUserKeyMap(Utf8(file).c_str()) != 0;
    if (keymapLoaded_) Apply(s_);
    return keymapLoaded_;
}

bool Composer::active() const {
    return s_.vietnamese || (s_.macroEnabled && s_.macroInEnglish);
}

void Composer::Reset() { UnikeyResetBuf(); }

Edit Composer::Collect(bool handled) const {
    Edit e;
    if (!handled) return e;
    e.swallow = true;
    e.backspaces = UnikeyBackspaces;
    const char* p = (const char*)UnikeyBuf;
    int n = UnikeyBufChars;
    if (UnikeyOutput == UkKeyOutput) {  // raw key strokes being restored
        e.text = Widen(1252, p, n);
        return e;
    }
    switch (s_.charset) {
        case kCharsetUnicode:
            e.text = Widen(CP_UTF8, p, n);
            break;
        case CONV_CHARSET_UNIDECOMPOSED:
            for (int i = 0; i + 1 < n; i += 2)
                e.text += (wchar_t)((unsigned char)p[i] | ((unsigned char)p[i + 1] << 8));
            break;
        case CONV_CHARSET_WINCP1258:
            e.text = Widen(1258, p, n);
            break;
        default:  // legacy fonts and ASCII forms
            e.text = Widen(1252, p, n);
            break;
    }
    return e;
}

Edit Composer::Key(wchar_t ch, bool shift, bool capsLock) {
    if (!active()) return {};
    if (ch > 255) {
        Reset();
        return {};
    }
    UnikeySetCapsState(shift, capsLock);
    UnikeyBackspaces = 0;
    UnikeyBufChars = 0;
    UnikeyFilter(ch);
    return Collect(UnikeyBackspaces > 0 || UnikeyBufChars > 0);
}

void Composer::Put(wchar_t ch) {
    if (active() && ch <= 255) UnikeyPutChar(ch);
}

Edit Composer::Backspace() {
    if (!active()) return {};
    UnikeyBackspacePress();
    // A plain one-character delete is left to the application.
    return Collect(UnikeyBackspaces > 1 || UnikeyBufChars > 0);
}

// ---------------------------------------------------------------------------
// conversion
// ---------------------------------------------------------------------------
bool ConvertBytes(int from, int to, const std::string& in, std::string& out,
                  const ConvertOptions& opt) {
    if (from == kCharsetUnicode) from = CONV_CHARSET_UNIUTF8;
    if (to == kCharsetUnicode) to = CONV_CHARSET_UNIUTF8;
    out.clear();
    if (in.empty()) return true;
    if (in.size() > 16 * 1024 * 1024) return false;

    VnConvOptions vo;
    VnConvResetOptions(&vo);
    vo.removeTone = opt.removeMarks;
    vo.toUpper = opt.upper;
    vo.toLower = opt.lower;
    VnConvSetOptions(&vo);

    // vnconv reads and writes "decomposed" as UTF-16LE; this interface uses UTF-8.
    std::string src = in;
    if (from == CONV_CHARSET_UNIDECOMPOSED) {
        std::wstring w = Wide(in);
        src.assign((const char*)w.data(), w.size() * 2);
    }
    std::vector<UKBYTE> buf(src.size() * 10 + 64);
    int inLen = (int)src.size();
    src.append(2, '\0');
    int outLen = (int)buf.size();
    int err = VnConvert(from, to, (UKBYTE*)src.data(), buf.data(), &inLen, &outLen);

    VnConvResetOptions(&vo);
    VnConvSetOptions(&vo);
    if (err != VNCONV_NO_ERROR) return false;
    if (to == CONV_CHARSET_UNIDECOMPOSED)
        out = Utf8(std::wstring((const wchar_t*)buf.data(), outLen / 2));
    else
        out.assign((const char*)buf.data(), outLen);
    return true;
}

// How clipboard text of a charset maps to bytes.
static UINT TextCodePage(int charset) {
    switch (charset) {
        case kCharsetUnicode:
        case CONV_CHARSET_UNIDECOMPOSED:
        case CONV_CHARSET_UNIUTF8:
            return CP_UTF8;
        case CONV_CHARSET_WINCP1258:
            return 1258;
        default:
            return 1252;
    }
}

bool ConvertText(int from, int to, const std::wstring& in, std::wstring& out,
                 const ConvertOptions& opt) {
    // Real Unicode text (either form) goes through UTF-8; "UTF-8 literal"
    // text is made of 1252 characters that hold UTF-8 bytes.
    UINT inCp = from == CONV_CHARSET_UNIUTF8 ? 1252 : TextCodePage(from);
    UINT outCp = to == CONV_CHARSET_UNIUTF8 ? 1252 : TextCodePage(to);
    std::string result;
    if (!ConvertBytes(from, to, Narrow(inCp, in), result, opt)) return false;
    out = Widen(outCp, result.data(), (int)result.size());
    return true;
}

bool ConvertFile(int from, int to, const std::wstring& inPath,
                 const std::wstring& outPath, const ConvertOptions& opt) {
    std::string in, out;
    if (!ReadAll(inPath, in)) return false;
    size_t dot = inPath.find_last_of(L'.');
    std::wstring ext = dot == std::wstring::npos ? L"" : inPath.substr(dot);
    if (_wcsicmp(ext.c_str(), L".rtf") == 0)
        return ConvertRtf(from, to, in, out, opt) && WriteAll(outPath, out);
    if (_wcsicmp(ext.c_str(), L".htm") == 0 || _wcsicmp(ext.c_str(), L".html") == 0)
        return ConvertHtml(from, to, in, out, opt) && WriteAll(outPath, out);
    bool unicodeIn = from == kCharsetUnicode || from == CONV_CHARSET_UNIUTF8;
    if (unicodeIn && in.compare(0, 2, "\xFF\xFE") == 0) {  // UTF-16LE file
        in = Utf8(std::wstring((const wchar_t*)(in.data() + 2), (in.size() - 2) / 2));
    } else if (unicodeIn && in.compare(0, 3, "\xEF\xBB\xBF") == 0) {
        in.erase(0, 3);
    }
    if (!ConvertBytes(from, to, in, out, opt)) return false;
    return WriteAll(outPath, out);
}

}  // namespace pk
