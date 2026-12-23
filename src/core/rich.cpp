// Charset conversion that keeps formatting: RTF and HTML.
// Only text is rewritten; all other markup is copied byte for byte. Legacy
// encodings depend on their fonts, so the font names are swapped as well.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <map>
#include <set>

#include "core.h"

namespace pk {
namespace {

// ---------------------------------------------------------------------------
// fonts
// ---------------------------------------------------------------------------
enum Family { kUnicodeFont, kTcvn, kVni, kVps };

constexpr int kTcvnId = 20, kVpsId = 21, kVniId = 40;

Family FamilyOfCharset(int id) {
    return id == kTcvnId ? kTcvn : id == kVniId ? kVni : id == kVpsId ? kVps : kUnicodeFont;
}

std::wstring Lower(std::wstring s) {
    if (!s.empty()) CharLowerBuffW(s.data(), (DWORD)s.size());
    return s;
}

Family FamilyOfFont(const std::wstring& name) {
    std::wstring n = Lower(name);
    if (n.rfind(L".vn", 0) == 0) return kTcvn;
    if (n.rfind(L"vni-", 0) == 0 || n.rfind(L"vni ", 0) == 0) return kVni;
    if (n.rfind(L"vps ", 0) == 0) return kVps;
    return kUnicodeFont;
}

bool IsSymbolFont(const std::wstring& name) {
    std::wstring n = Lower(name);
    return n == L"symbol" || n == L"marlett" || n == L"webdings" || n.rfind(L"wingdings", 0) == 0 ||
           n == L"cambria math";
}

std::wstring Counterpart(const std::wstring& name, Family to) {
    std::wstring n = Lower(name);
    auto has = [&](const wchar_t* part) { return n.find(part) != std::wstring::npos; };
    int shape = 0;  // serif
    if (has(L"courier") || has(L"consolas") || has(L"mono")) shape = 2;
    else if (has(L"arial") || has(L"helve") || has(L"calibri") || has(L"segoe") || has(L"tahoma") ||
             has(L"verdana") || has(L"aptos") || has(L"avant"))
        shape = 1;
    static const wchar_t* const table[4][3] = {
        {L"Times New Roman", L"Arial", L"Courier New"},
        {L".VnTime", L".VnArial", L".VnCourier"},
        {L"VNI-Times", L"VNI-Helve", L"VNI-Courier"},
        {L"VPS Times", L"VPS Helv", L"VPS Courier"},
    };
    return table[to][shape];
}

// Decides, for one document, which fonts are converted and renamed.
struct FontPlan {
    Family from, to;
    bool hasSource = false;  // the document uses fonts of the source encoding

    FontPlan(int fromId, int toId) : from(FamilyOfCharset(fromId)), to(FamilyOfCharset(toId)) {}
    void See(const std::wstring& name) {
        if (from != kUnicodeFont && FamilyOfFont(name) == from) hasSource = true;
    }
    // In a mixed document only the legacy fonts hold legacy text.
    bool Converts(const std::wstring& font) const {
        if (IsSymbolFont(font)) return false;
        return !hasSource || FamilyOfFont(font) == from;
    }
    std::wstring Rename(const std::wstring& font) const {
        if (font.empty() || IsSymbolFont(font)) return font;
        Family f = FamilyOfFont(font);
        if (from != kUnicodeFont && f == from) return Counterpart(font, to);
        if (to != kUnicodeFont && !hasSource && f != to) return Counterpart(font, to);
        return font;
    }
    // TCVN3 fonts ending in H (.VnTimeH) draw every letter as a capital.
    ConvertOptions OptionsFor(const std::wstring& font, ConvertOptions o) const {
        if (from == kTcvn && to != kTcvn && FamilyOfFont(font) == kTcvn && !font.empty() &&
            (font.back() == L'H' || font.back() == L'h')) {
            o.upper = true;
            o.lower = false;
        }
        return o;
    }
};

// ---------------------------------------------------------------------------
// RTF
// ---------------------------------------------------------------------------
struct Token {
    enum Type { End, Open, Close, Word, Symbol, Hex, Text, Break } type = End;
    size_t begin = 0, end = 0;
    std::string name;
    long param = 0;
    bool hasParam = false;
};

Token Next(const std::string& s, size_t pos) {
    Token t;
    t.begin = t.end = pos;
    if (pos >= s.size()) return t;
    char c = s[pos];
    auto alpha = [](char ch) { return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'); };
    auto digit = [](char ch) { return ch >= '0' && ch <= '9'; };
    if (c == '{' || c == '}') {
        t.type = c == '{' ? Token::Open : Token::Close;
        t.end = pos + 1;
    } else if (c == '\r' || c == '\n') {
        t.type = Token::Break;
        t.end = pos + 1;
    } else if (c == '\\' && pos + 1 < s.size()) {
        char d = s[pos + 1];
        size_t p = pos + 1;
        if (alpha(d)) {
            while (p < s.size() && alpha(s[p])) t.name += s[p++];
            if (p < s.size() && (digit(s[p]) || (s[p] == '-' && p + 1 < s.size() && digit(s[p + 1])))) {
                bool negative = s[p] == '-';
                if (negative) ++p;
                for (int n = 0; p < s.size() && digit(s[p]); ++p, ++n)
                    if (n < 9) t.param = t.param * 10 + (s[p] - '0');
                if (negative) t.param = -t.param;
                t.hasParam = true;
            }
            if (p < s.size() && s[p] == ' ') ++p;
            t.type = Token::Word;
            if (t.name == "bin" && t.param > 0) p = std::min(s.size(), p + (size_t)t.param);
            t.end = p;
        } else if (d == '\'' && pos + 3 < s.size()) {
            t.type = Token::Hex;
            t.param = strtol(s.substr(pos + 2, 2).c_str(), nullptr, 16);
            t.end = pos + 4;
        } else {
            t.type = Token::Symbol;
            t.name = d;
            t.end = pos + 2;
        }
    } else {
        size_t p = pos;
        do ++p;
        while (p < s.size() && s[p] != '{' && s[p] != '}' && s[p] != '\\' && s[p] != '\r' && s[p] != '\n');
        t.type = Token::Text;
        t.end = p;
    }
    return t;
}

UINT CodePageOfFontCharset(long charset, UINT fallback) {
    switch (charset) {
        case 0: return 1252;
        case 128: return 932;
        case 129: return 949;
        case 134: return 936;
        case 136: return 950;
        case 161: return 1253;
        case 162: return 1254;
        case 163: return 1258;
        case 177: return 1255;
        case 178: return 1256;
        case 186: return 1257;
        case 204: return 1251;
        case 222: return 874;
        case 238: return 1250;
        default: return fallback;
    }
}

struct RtfFont {
    std::wstring name;
    long charset = -1;
};

struct Patch {
    size_t end;
    std::string text;
};

std::wstring Decode(UINT cp, const std::string& bytes) {
    if (bytes.empty()) return {};
    int n = MultiByteToWideChar(cp, 0, bytes.data(), (int)bytes.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(cp, 0, bytes.data(), (int)bytes.size(), w.data(), n);
    return w;
}

// Reads the font table and prepares the renaming of fonts in it.
void ReadFontTable(const std::string& s, size_t pos, std::map<long, RtfFont>& fonts,
                   std::vector<std::pair<size_t, size_t>>& nameRanges, std::vector<long>& rangeFont,
                   std::map<long, Token>& charsetTokens) {
    int depth = 0;  // relative to the font table group
    long current = -1;
    std::string name;
    bool closed = false;
    for (Token t = Next(s, pos); t.type != Token::End; t = Next(s, t.end)) {
        if (t.type == Token::Open) {
            ++depth;
        } else if (t.type == Token::Close) {
            if (--depth < 0) break;
        } else if (depth > 1) {
            continue;  // \*\panose, \*\falt
        } else if (t.type == Token::Word && t.name == "f") {
            current = t.param;
            name.clear();
            closed = false;
        } else if (t.type == Token::Word && t.name == "fcharset") {
            fonts[current].charset = t.param;
            charsetTokens[current] = t;
        } else if ((t.type == Token::Text || t.type == Token::Hex) && current >= 0 && !closed) {
            size_t stop = t.end;
            if (t.type == Token::Text) {
                size_t semi = s.find(';', t.begin);
                if (semi < t.end) stop = semi, closed = true;
                name += s.substr(t.begin, stop - t.begin);
            } else {
                name += (char)t.param;
            }
            if (stop > t.begin) {
                nameRanges.push_back({t.begin, stop});
                rangeFont.push_back(current);
            }
            fonts[current].name = Decode(1252, name);
        }
    }
}

void AppendRtfText(std::string& out, const std::wstring& text, long uc, bool legacy) {
    char buf[24];
    for (wchar_t c : text) {
        if (c == L'\\' || c == L'{' || c == L'}') {
            out += '\\';
            out += (char)c;
        } else if (c >= 0x20 && c < 0x7F) {
            out += (char)c;
        } else if (c == L'\t') {
            out += "\\tab ";
        } else {
            BOOL missing = TRUE;
            char byte = 0;
            if (legacy) WideCharToMultiByte(1252, 0, &c, 1, &byte, 1, nullptr, &missing);
            if (legacy && !missing) {  // legacy fonts expect the raw byte
                snprintf(buf, sizeof(buf), "\\'%02x", (unsigned char)byte);
                out += buf;
            } else {
                snprintf(buf, sizeof(buf), "\\u%d", (int)(short)c);
                out += buf;
                if (uc <= 0) out += ' ';
                else out.append((size_t)uc, '?');
            }
        }
    }
}

// ---------------------------------------------------------------------------
// HTML
// ---------------------------------------------------------------------------
const wchar_t* const kLatin1Entities =
    L"nbsp iexcl cent pound curren yen brvbar sect uml copy ordf laquo not shy reg macr deg plusmn sup2 sup3 "
    L"acute micro para middot cedil sup1 ordm raquo frac14 frac12 frac34 iquest Agrave Aacute Acirc Atilde Auml "
    L"Aring AElig Ccedil Egrave Eacute Ecirc Euml Igrave Iacute Icirc Iuml ETH Ntilde Ograve Oacute Ocirc Otilde "
    L"Ouml times Oslash Ugrave Uacute Ucirc Uuml Yacute THORN szlig agrave aacute acirc atilde auml aring aelig "
    L"ccedil egrave eacute ecirc euml igrave iacute icirc iuml eth ntilde ograve oacute ocirc otilde ouml divide "
    L"oslash ugrave uacute ucirc uuml yacute thorn yuml ";

std::wstring DecodeEntities(const std::wstring& s) {
    static const std::map<std::wstring, wchar_t> named = [] {
        std::map<std::wstring, wchar_t> m = {{L"amp", L'&'}, {L"lt", L'<'}, {L"gt", L'>'},
                                             {L"quot", L'"'}, {L"apos", L'\''}};
        std::wstring list = kLatin1Entities;
        wchar_t code = 0xA0;
        for (size_t a = 0, b; (b = list.find(L' ', a)) != std::wstring::npos; a = b + 1)
            m[list.substr(a, b - a)] = code++;
        return m;
    }();
    std::wstring out;
    for (size_t i = 0; i < s.size(); ++i) {
        size_t semi = s[i] == L'&' ? s.find(L';', i + 1) : std::wstring::npos;
        if (semi == std::wstring::npos || semi - i > 10) {
            out += s[i];
            continue;
        }
        std::wstring e = s.substr(i + 1, semi - i - 1);
        unsigned long code = 0;
        if (e.size() > 1 && e[0] == L'#')
            code = (e[1] == L'x' || e[1] == L'X') ? wcstoul(e.c_str() + 2, nullptr, 16)
                                                  : wcstoul(e.c_str() + 1, nullptr, 10);
        else if (auto it = named.find(e); it != named.end())
            code = it->second;
        if (code == 0 || code > 0xFFFF) {  // unknown: keep as written
            out += s[i];
            continue;
        }
        out += (wchar_t)code;
        i = semi;
    }
    return out;
}

std::wstring EncodeEntities(const std::wstring& s) {
    std::wstring out;
    for (wchar_t c : s) {
        if (c == L'&') out += L"&amp;";
        else if (c == L'<') out += L"&lt;";
        else if (c == L'>') out += L"&gt;";
        else if (c == 0xA0) out += L"&nbsp;";
        else out += c;
    }
    return out;
}

std::wstring Trim(const std::wstring& s) {
    size_t a = s.find_first_not_of(L" \t\r\n"), b = s.find_last_not_of(L" \t\r\n");
    return a == std::wstring::npos ? L"" : s.substr(a, b - a + 1);
}

// Calls fn(name) for every family of every *font-family declaration and returns
// the CSS with the names fn gave back.
template <class Fn>
std::wstring ForEachCssFont(std::wstring css, Fn fn) {
    for (size_t p; (p = css.find(L"&quot;")) != std::wstring::npos;) css.replace(p, 6, L"\x01");
    std::wstring lower = Lower(css);
    std::wstring out;
    size_t done = 0;
    for (size_t p = 0; (p = lower.find(L"font-family", p)) != std::wstring::npos;) {
        size_t colon = lower.find_first_not_of(L" \t\r\n", p + 11);
        p += 11;
        if (colon == std::wstring::npos || lower[colon] != L':') continue;
        size_t item = colon + 1;
        for (;;) {
            size_t stop = item;
            wchar_t quote = 0;
            for (; stop < css.size(); ++stop) {
                wchar_t c = css[stop];
                if (quote) {
                    if (c == quote) quote = 0;
                } else if (c == L'"' || c == L'\'' || c == 1) {
                    quote = c;
                } else if (c == L',' || c == L';' || c == L'}') {
                    break;
                }
            }
            size_t a = css.find_first_not_of(L" \t\r\n\"'\x01", item);
            if (a != std::wstring::npos && a < stop) {
                size_t b = css.find_last_not_of(L" \t\r\n\"'\x01", stop - 1);
                std::wstring name = css.substr(a, b - a + 1), renamed = fn(name);
                if (renamed != name) {
                    out += css.substr(done, a - done) + renamed;
                    done = b + 1;
                }
            }
            if (stop >= css.size() || css[stop] != L',') break;
            item = stop + 1;
        }
    }
    out += css.substr(done);
    for (size_t p; (p = out.find(L'\x01')) != std::wstring::npos;) out.replace(p, 1, L"&quot;");
    return out;
}

std::wstring FirstCssFont(const std::wstring& css) {
    std::wstring first;
    ForEachCssFont(css, [&](const std::wstring& n) {
        if (first.empty()) first = n;
        return n;
    });
    return first;
}

struct Attribute {
    std::wstring name;
    size_t begin, end;  // value inside the tag, without quotes
};

std::vector<Attribute> Attributes(const std::wstring& tag, std::wstring& element, bool& closing) {
    std::vector<Attribute> out;
    size_t i = 1;
    closing = i < tag.size() && tag[i] == L'/';
    if (closing) ++i;
    auto space = [](wchar_t c) { return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == L'/'; };
    while (i < tag.size() && !space(tag[i]) && tag[i] != L'>') element += tag[i++];
    element = Lower(element);
    while (i < tag.size()) {
        while (i < tag.size() && space(tag[i])) ++i;
        if (i >= tag.size() || tag[i] == L'>') break;
        std::wstring name;
        do name += tag[i++];
        while (i < tag.size() && !space(tag[i]) && tag[i] != L'=' && tag[i] != L'>');
        while (i < tag.size() && (tag[i] == L' ' || tag[i] == L'\r' || tag[i] == L'\n')) ++i;
        if (i >= tag.size() || tag[i] != L'=') continue;
        ++i;
        while (i < tag.size() && (tag[i] == L' ' || tag[i] == L'\r' || tag[i] == L'\n')) ++i;
        size_t a = i, b;
        if (i < tag.size() && (tag[i] == L'"' || tag[i] == L'\'')) {
            wchar_t q = tag[i];
            a = i + 1;
            b = tag.find(q, a);
            if (b == std::wstring::npos) b = tag.size();
            i = b + 1;
        } else {
            while (i < tag.size() && !iswspace(tag[i]) && tag[i] != L'>') ++i;
            b = i;
        }
        out.push_back({Lower(name), a, b});
    }
    return out;
}

// End of the construct that starts with '<' at p.
size_t MarkupEnd(const std::wstring& s, size_t p) {
    if (s.compare(p, 4, L"<!--") == 0) {
        size_t e = s.find(L"-->", p + 4);
        return e == std::wstring::npos ? s.size() : e + 3;
    }
    wchar_t quote = 0;
    for (size_t i = p + 1; i < s.size(); ++i) {
        if (quote) {
            if (s[i] == quote) quote = 0;
        } else if ((s[i] == L'"' || s[i] == L'\'') && s[i - 1] == L'=') {
            quote = s[i];
        } else if (s[i] == L'>') {
            return i + 1;
        }
    }
    return s.size();
}

// "p.MsoNormal, li.MsoNormal {font-family:...}" -> "p.msonormal" => font
std::map<std::wstring, std::wstring> StyleSheetFonts(const std::wstring& html) {
    std::map<std::wstring, std::wstring> out;
    std::wstring lower = Lower(html);
    for (size_t p = 0; (p = lower.find(L"<style", p)) != std::wstring::npos;) {
        size_t a = lower.find(L'>', p), b = lower.find(L"</style", p);
        if (a == std::wstring::npos || b == std::wstring::npos || b < a) break;
        std::wstring css = html.substr(a + 1, b - a - 1);
        p = b;
        for (const wchar_t* junk : {L"<!--", L"-->"})
            for (size_t j; (j = css.find(junk)) != std::wstring::npos;) css.erase(j, wcslen(junk));
        for (size_t j; (j = css.find(L"/*")) != std::wstring::npos;) {
            size_t e = css.find(L"*/", j + 2);
            css.erase(j, e == std::wstring::npos ? std::wstring::npos : e + 2 - j);
        }
        for (size_t at = 0, open; (open = css.find(L'{', at)) != std::wstring::npos;) {
            size_t close = css.find(L'}', open);
            if (close == std::wstring::npos) break;
            std::wstring selectors = css.substr(at, open - at), body = css.substr(open + 1, close - open - 1);
            at = close + 1;
            std::wstring font = FirstCssFont(body);
            if (font.empty() || selectors.find(L'@') != std::wstring::npos) continue;
            for (size_t s0 = 0; s0 <= selectors.size();) {
                size_t comma = std::min(selectors.find(L',', s0), selectors.size());
                std::wstring sel = Trim(selectors.substr(s0, comma - s0));
                size_t last = sel.find_last_of(L" >+~");
                if (last != std::wstring::npos) sel.erase(0, last + 1);
                if (!sel.empty()) out[Lower(sel)] = font;
                s0 = comma + 1;
            }
        }
    }
    return out;
}

std::wstring RewriteHtml(const std::wstring& html, int from, int to, const ConvertOptions& opt) {
    FontPlan plan(from, to);
    // first pass: which fonts does the document name?
    for (size_t p = 0; (p = html.find(L'<', p)) != std::wstring::npos;) {
        size_t e = MarkupEnd(html, p);
        std::wstring tag = html.substr(p, e - p), element;
        bool closing;
        for (const Attribute& a : Attributes(tag, element, closing)) {
            std::wstring value = tag.substr(a.begin, a.end - a.begin);
            if (a.name == L"face") plan.See(value);
            if (a.name == L"style") ForEachCssFont(value, [&](const std::wstring& n) { plan.See(n); return n; });
        }
        p = e;
    }
    const auto sheet = StyleSheetFonts(html);
    for (const auto& [selector, font] : sheet) plan.See(font);
    auto rename = [&](const std::wstring& n) { return plan.Rename(n); };

    struct Open {
        std::wstring element, font;
    };
    std::vector<Open> stack;
    auto fontNow = [&] { return stack.empty() ? std::wstring() : stack.back().font; };
    static const std::set<std::wstring> voids = {L"area", L"base", L"br",    L"col",    L"embed", L"hr",
                                                 L"img",  L"input", L"link", L"meta",  L"param", L"source", L"wbr"};
    std::wstring out;
    size_t p = 0;
    while (p < html.size()) {
        bool markup = html[p] == L'<' && p + 1 < html.size() &&
                      (iswalpha(html[p + 1]) || html[p + 1] == L'/' || html[p + 1] == L'!' || html[p + 1] == L'?');
        if (!markup) {  // text
            size_t e = html.find(L'<', p + 1);
            if (e == std::wstring::npos) e = html.size();
            std::wstring raw = html.substr(p, e - p);
            p = e;
            std::wstring font = fontNow(), text = DecodeEntities(raw), converted;
            if (Trim(text).empty() || !plan.Converts(font) ||
                !ConvertRun(from, to, text, converted, plan.OptionsFor(font, opt))) {
                out += raw;
                continue;
            }
            std::wstring encoded = converted == text ? raw : EncodeEntities(converted);
            // Text without any font would not show up in a legacy encoding.
            if (font.empty() && plan.to != kUnicodeFont && !plan.hasSource)
                encoded = L"<span style=\"font-family:'" + Counterpart(L"", plan.to) + L"'\">" + encoded + L"</span>";
            out += encoded;
            continue;
        }
        size_t e = MarkupEnd(html, p);
        std::wstring tag = html.substr(p, e - p);
        p = e;
        if (tag.size() < 2 || tag[1] == L'!' || tag[1] == L'?') {
            out += tag;
            continue;
        }
        std::wstring element;
        bool closing;
        std::vector<Attribute> attributes = Attributes(tag, element, closing);
        if (closing) {
            for (size_t i = stack.size(); i-- > 0;)
                if (stack[i].element == element) {
                    stack.resize(i);
                    break;
                }
            out += tag;
            continue;
        }

        std::wstring inlineFont, face, classes, rewritten;
        size_t done = 0;
        for (const Attribute& a : attributes) {
            std::wstring value = tag.substr(a.begin, a.end - a.begin), changed = value;
            if (a.name == L"style") {
                inlineFont = FirstCssFont(value);
                changed = ForEachCssFont(value, rename);
            } else if (a.name == L"face") {
                face = value;
                changed = plan.Rename(value);
            } else if (a.name == L"class") {
                classes = Lower(value);
            } else if (element == L"meta" && (a.name == L"charset" || a.name == L"content")) {
                std::wstring low = Lower(value);
                size_t c = a.name == L"charset" ? 0 : low.find(L"charset=");
                if (c != std::wstring::npos)
                    changed = value.substr(0, c) + (a.name == L"charset" ? L"utf-8" : L"charset=utf-8");
            }
            if (changed != value) {
                rewritten += tag.substr(done, a.begin - done) + changed;
                done = a.end;
            }
        }
        out += rewritten + tag.substr(done);

        if (element == L"style" || element == L"script" || element == L"title" || element == L"xml") {
            std::wstring lower = Lower(html.substr(p));
            size_t close = lower.find(L"</" + element);
            size_t stop = close == std::wstring::npos ? html.size() : p + close;
            std::wstring body = html.substr(p, stop - p);
            out += element == L"style" ? ForEachCssFont(body, rename) : body;
            p = stop;
            continue;
        }
        if (voids.count(element) || (tag.size() > 2 && tag[tag.size() - 2] == L'/')) continue;

        std::wstring font = inlineFont.empty() ? face : inlineFont;
        std::wstring cls = classes.substr(0, classes.find(L' '));
        for (const std::wstring& key : {element + L"." + cls, L"." + cls, element}) {
            if (!font.empty()) break;
            if (auto it = sheet.find(key); it != sheet.end()) font = it->second;
        }
        if (font.empty()) font = fontNow();
        if (element == L"p" && !stack.empty() && stack.back().element == L"p") stack.pop_back();
        stack.push_back({element, font});
    }
    return out;
}

}  // namespace

// ---------------------------------------------------------------------------
// public
// ---------------------------------------------------------------------------
bool ConvertRun(int from, int to, const std::wstring& in, std::wstring& out, const ConvertOptions& opt) {
    bool byteSource = from != kCharsetUnicode && from != 4 /*decomposed*/;
    out.clear();
    // Characters a byte encoding cannot hold are already Unicode: keep them.
    auto holds = [&](wchar_t c) {
        if (!byteSource || c < 128) return true;
        UINT cp = from == 5 /*CP 1258*/ ? 1258 : 1252;
        char buf[4];
        BOOL missing = FALSE;
        WideCharToMultiByte(cp, 0, &c, 1, buf, 4, nullptr, &missing);
        return !missing;
    };
    for (size_t a = 0; a < in.size();) {
        bool ok = holds(in[a]);
        size_t b = a + 1;
        while (b < in.size() && holds(in[b]) == ok) ++b;
        std::wstring part = in.substr(a, b - a), done;
        if (ok) {
            if (!ConvertText(from, to, part, done, opt)) return false;
            out += done;
        } else {
            out += part;
        }
        a = b;
    }
    return true;
}

bool ConvertRtf(int from, int to, const std::string& in, std::string& out, const ConvertOptions& opt) {
    out.clear();
    if (in.rfind("{\\rtf", 0) != 0) return false;

    FontPlan plan(from, to);
    std::map<long, RtfFont> fonts;
    std::vector<std::pair<size_t, size_t>> nameRanges;
    std::vector<long> rangeFont;
    std::map<long, Token> charsetTokens;
    long defaultFont = 0;
    UINT ansi = 1252;
    for (Token t = Next(in, 0); t.type != Token::End; t = Next(in, t.end)) {
        if (t.type != Token::Word) continue;
        if (t.name == "deff") defaultFont = t.param;
        if (t.name == "ansicpg") ansi = (UINT)t.param;
        if (t.name == "fonttbl") {
            ReadFontTable(in, t.end, fonts, nameRanges, rangeFont, charsetTokens);
            break;
        }
    }
    for (const auto& f : fonts) plan.See(f.second.name);

    // edits of the font table, keyed by their start
    std::map<size_t, Patch> patches;
    std::set<long> named;
    for (size_t i = 0; i < nameRanges.size(); ++i) {
        long id = rangeFont[i];
        std::wstring name = fonts[id].name, renamed = plan.Rename(name);
        if (renamed == name) continue;
        patches[nameRanges[i].first] = {nameRanges[i].second, named.insert(id).second ? Utf8(renamed) : ""};
        if (auto it = charsetTokens.find(id); it != charsetTokens.end())
            patches[it->second.begin] = {it->second.end, in[it->second.end - 1] == ' ' ? "\\fcharset0 " : "\\fcharset0"};
    }

    struct State {
        long font, uc;
        bool skip;
    };
    std::vector<State> stack{{defaultFont, 1, false}};
    static const std::set<std::string> destinations = {
        "fonttbl",  "colortbl",  "stylesheet", "info",       "pict",           "objdata", "datastore",
        "themedata", "listtable", "listoverridetable", "rsidtbl", "latentstyles", "xmlnstbl", "filetbl",
        "revtbl",   "generator", "colorschememapping", "fldinst"};

    std::wstring run;
    std::string bytes;       // undecoded part of the run
    size_t runBegin = 0, runEnd = 0;
    bool inRun = false;
    bool wordOpen = false;   // output ends in a control word without delimiter
    long skipFallback = 0;   // characters after \u that only old readers use
    bool legacyTarget = plan.to != kUnicodeFont;

    auto codePage = [&](long font) {
        if (plan.from != kUnicodeFont) return (UINT)1252;
        return from == 5 ? 1258u : CodePageOfFontCharset(fonts[font].charset, ansi);
    };
    auto decodePending = [&] {
        run += Decode(codePage(stack.back().font), bytes);
        bytes.clear();
    };
    auto flush = [&] {
        if (!inRun) return;
        decodePending();
        inRun = false;
        const std::wstring& font = fonts[stack.back().font].name;
        std::wstring converted;
        if (!run.empty() && plan.Converts(font) &&
            ConvertRun(from, to, run, converted, plan.OptionsFor(font, opt)) && converted != run) {
            if (wordOpen) out += ' ';
            AppendRtfText(out, converted, stack.back().uc, legacyTarget);
            wordOpen = false;
        } else {
            out.append(in, runBegin, runEnd - runBegin);
            Token last = Next(in, runBegin);
            while (last.end < runEnd) last = Next(in, last.end);
            wordOpen = last.type == Token::Word && in[last.end - 1] != ' ';
        }
        run.clear();
    };
    auto take = [&](const Token& t) {
        if (!inRun) inRun = true, runBegin = t.begin;
        runEnd = t.end;
    };

    for (Token t = Next(in, 0); t.type != Token::End; t = Next(in, t.end)) {
        State& s = stack.back();
        if (!s.skip) {
            bool isText = t.type == Token::Text || t.type == Token::Hex;
            if (isText && skipFallback > 0) {
                if (t.type == Token::Hex) {
                    --skipFallback;
                    take(t);
                    continue;
                }
                size_t n = std::min<size_t>(skipFallback, t.end - t.begin);
                skipFallback -= (long)n;
                take(t);
                for (size_t i = t.begin + n; i < t.end; ++i) bytes += in[i];
                continue;
            }
            if (isText) {
                take(t);
                if (t.type == Token::Hex) bytes += (char)t.param;
                else bytes.append(in, t.begin, t.end - t.begin);
                continue;
            }
            if (t.type == Token::Word && t.name == "u" && t.hasParam) {
                take(t);
                decodePending();
                wchar_t c = (wchar_t)(unsigned short)t.param;
                if (plan.from != kUnicodeFont && c >= 0xF020 && c <= 0xF0FF) c -= 0xF000;  // symbol mapping
                run += c;
                skipFallback = s.uc;
                continue;
            }
            if (t.type == Token::Symbol && (t.name == "\\" || t.name == "{" || t.name == "}")) {
                take(t);
                if (skipFallback > 0) --skipFallback;
                else bytes += t.name;
                continue;
            }
            if (t.type == Token::Break && inRun) {
                runEnd = t.end;
                continue;
            }
        }
        flush();
        skipFallback = 0;

        if (auto it = patches.find(t.begin); it != patches.end()) {
            if (wordOpen && !it->second.text.empty() && it->second.text[0] != '\\') out += ' ';
            out += it->second.text;
            wordOpen = it->second.text == "\\fcharset0";
            t.end = it->second.end;
            continue;
        }
        out.append(in, t.begin, t.end - t.begin);
        wordOpen = t.type == Token::Word && in[t.end - 1] != ' ';

        if (t.type == Token::Open) {
            State child = stack.back();
            Token first = Next(in, t.end);
            if ((first.type == Token::Symbol && first.name == "*") ||
                (first.type == Token::Word && destinations.count(first.name)))
                child.skip = true;
            stack.push_back(child);
        } else if (t.type == Token::Close) {
            if (stack.size() > 1) stack.pop_back();
        } else if (t.type == Token::Word && !s.skip) {
            if (t.name == "f") s.font = t.param;
            else if (t.name == "plain") s.font = defaultFont;
            else if (t.name == "uc") s.uc = t.param;
        }
    }
    flush();
    return true;
}

bool ConvertHtml(int from, int to, const std::string& in, std::string& out, const ConvertOptions& opt) {
    size_t skip = in.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
    bool utf8 = in.size() == skip || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, in.data() + skip,
                                                          (int)(in.size() - skip), nullptr, 0) > 0;
    std::wstring html = utf8 ? Wide(in.substr(skip)) : Decode(1252, in);
    out = Utf8(RewriteHtml(html, from, to, opt));
    return true;
}

bool ConvertClipboardHtml(int from, int to, const std::string& in, std::string& out,
                          const ConvertOptions& opt) {
    auto offset = [&](const char* key) -> long {
        size_t p = in.find(key);
        return p == std::string::npos ? -1 : atol(in.c_str() + p + strlen(key));
    };
    long startHtml = offset("StartHTML:"), endHtml = offset("EndHTML:");
    long startFrag = offset("StartFragment:"), endFrag = offset("EndFragment:");
    long size = (long)in.size();
    if (startFrag < 0 || endFrag < startFrag || endFrag > size) return false;
    if (startHtml < 0 || startHtml > startFrag) startHtml = startFrag;
    if (endHtml < endFrag || endHtml > size) endHtml = endFrag;

    const std::string open = "<!--StartFragment-->", close = "<!--EndFragment-->";
    std::string html = in.substr(startHtml, endHtml - startHtml);
    if (html.find("<!--StartFragment") == std::string::npos) {
        html.insert(endFrag - startHtml, close);
        html.insert(startFrag - startHtml, open);
    }
    std::string converted;
    if (!ConvertHtml(from, to, html, converted, opt)) return false;
    size_t a = converted.find("<!--StartFragment"), b = converted.find("<!--EndFragment");
    if (a == std::string::npos || b == std::string::npos) return false;
    a = converted.find("-->", a) + 3;

    const char* format = "Version:0.9\r\nStartHTML:%010u\r\nEndHTML:%010u\r\nStartFragment:%010u\r\nEndFragment:%010u\r\n";
    char header[160];
    unsigned n = (unsigned)snprintf(header, sizeof(header), format, 0u, 0u, 0u, 0u);
    snprintf(header, sizeof(header), format, n, n + (unsigned)converted.size(), n + (unsigned)a, n + (unsigned)b);
    out = header + converted;
    return true;
}

}  // namespace pk
