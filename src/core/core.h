// Pikeyni - platform independent core: typing engine wrapper, settings,
// per-application memory, macros and charset conversion.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace pk {

// ---- text helpers ----------------------------------------------------------
std::string Utf8(const std::wstring& w);
std::wstring Wide(const std::string& utf8);

// ---- charsets --------------------------------------------------------------
struct Charset {
    int id;               // vnconv id
    const wchar_t* name;  // shown in the UI
};
const std::vector<Charset>& Charsets();
const wchar_t* CharsetName(int id);
constexpr int kCharsetUnicode = 12;  // CONV_CHARSET_XUTF8, precomposed Unicode

// ---- input methods ---------------------------------------------------------
// Values match UkInputMethod of the engine.
enum InputMethod {
    kTelex, kVni, kViqr, kMsVi, kUserDefined, kSimpleTelex1, kSimpleTelex2
};

// ---- settings --------------------------------------------------------------
enum SwitchKey { kCtrlShift, kAltZ };
enum NewAppMode { kNewAppVietnamese, kNewAppEnglish, kNewAppKeep };

struct Settings {
    int inputMethod = kTelex;
    int charset = kCharsetUnicode;
    int switchKey = kCtrlShift;
    bool vietnamese = true;

    bool freeMarking = true;
    bool modernStyle = false;  // oà, uý instead of òa, úy
    bool spellCheck = true;
    bool autoRestore = true;   // give back raw keys for non-Vietnamese words

    bool macroEnabled = false;
    bool macroInEnglish = false;

    bool perApp = true;
    int newAppMode = kNewAppKeep;

    bool useClipboard = false;
    bool fixAutocomplete = true;  // browser address bar, Excel cells
    bool runAtStartup = false;
    bool runAsAdmin = false;
    bool showOnStartup = true;
    bool beepOnSwitch = false;

    std::wstring userKeymap;  // path of the user-defined input method file
};

// Per-application Vietnamese/English memory, keyed by lower-case exe name.
class AppMemory {
public:
    static std::wstring Key(const std::wstring& exe);
    // Mode to use when `exe` gets the focus. Unknown applications are
    // remembered with the mode chosen by `newAppMode`.
    bool Activate(const std::wstring& exe, bool current, int newAppMode);
    void Remember(const std::wstring& exe, bool vietnamese);
    void Forget(const std::wstring& exe) { apps_.erase(Key(exe)); }
    void Clear() { apps_.clear(); }
    const std::map<std::wstring, bool>& apps() const { return apps_; }

private:
    std::map<std::wstring, bool> apps_;
};

bool LoadSettings(const std::wstring& file, Settings& s, AppMemory& apps);
bool SaveSettings(const std::wstring& file, const Settings& s, const AppMemory& apps);

// ---- macros ----------------------------------------------------------------
using Macro = std::pair<std::wstring, std::wstring>;  // shortcut, expansion
constexpr size_t kMaxMacroKey = 15;
constexpr size_t kMaxMacroText = 1000;
constexpr size_t kMaxMacros = 1024;
std::vector<Macro> LoadMacros(const std::wstring& file);
bool SaveMacros(const std::wstring& file, const std::vector<Macro>& macros);

// ---- typing ----------------------------------------------------------------
struct Edit {
    bool swallow = false;  // true: drop the real key, apply the edit below
    int backspaces = 0;
    std::wstring text;
};

class Composer {
public:
    Composer();
    void Apply(const Settings& s);
    bool LoadMacroTable(const std::wstring& file);
    bool LoadKeymap(const std::wstring& file);
    void Reset();
    Edit Key(wchar_t ch, bool shift, bool capsLock);
    void Put(wchar_t ch);  // record a key without transforming it
    Edit Backspace();
    bool active() const;   // false: keys do not need to be looked at

private:
    Edit Collect(bool handled) const;
    Settings s_;
    bool keymapLoaded_ = false;
};

// ---- conversion ------------------------------------------------------------
struct ConvertOptions {
    bool removeMarks = false;
    bool upper = false;
    bool lower = false;
};
// Converts raw bytes between two vnconv charsets.
bool ConvertBytes(int from, int to, const std::string& in, std::string& out,
                  const ConvertOptions& opt);
// Converts text as it appears in the clipboard (legacy charsets show up as
// Windows-1252 characters).
bool ConvertText(int from, int to, const std::wstring& in, std::wstring& out,
                 const ConvertOptions& opt);
// Like ConvertText, but leaves characters the source charset cannot hold.
bool ConvertRun(int from, int to, const std::wstring& in, std::wstring& out,
                const ConvertOptions& opt);
// Conversion that keeps formatting; legacy fonts are swapped as well (rich.cpp).
bool ConvertRtf(int from, int to, const std::string& in, std::string& out,
                const ConvertOptions& opt);
bool ConvertHtml(int from, int to, const std::string& in, std::string& out,
                 const ConvertOptions& opt);
// The "HTML Format" clipboard format: header plus UTF-8 HTML.
bool ConvertClipboardHtml(int from, int to, const std::string& in, std::string& out,
                          const ConvertOptions& opt);
// .rtf, .htm and .html files keep their formatting, others are plain text.
bool ConvertFile(int from, int to, const std::wstring& inPath,
                 const std::wstring& outPath, const ConvertOptions& opt);

}  // namespace pk
