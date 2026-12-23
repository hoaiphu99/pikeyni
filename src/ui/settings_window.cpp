// The settings window.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>

#include <algorithm>
#include <functional>

#include "../app.h"
#include "canvas.h"

namespace pk {
namespace {

constexpr wchar_t kClass[] = L"Pikeyni.Settings";
constexpr float kWidth = 800, kHeight = 580;
constexpr float kSide = 192;                        // sidebar width
constexpr float kLeft = kSide + 32;                 // content left edge
constexpr float kRight = kWidth - 32;               // content right edge
constexpr float kContent = kRight - kLeft;
constexpr int kEditKey = 101, kEditText = 102;

enum Page { kGeneral, kAppsPage, kMacroPage, kConvertPage, kSystemPage, kAboutPage, kPageCount };
const wchar_t* const kPageNames[] = {L"Bộ gõ", L"Ứng dụng", L"Gõ tắt", L"Chuyển mã", L"Hệ thống", L"Giới thiệu"};
const wchar_t* const kInputNames[] = {L"Telex", L"VNI", L"VIQR", L"Microsoft", L"Tự định nghĩa",
                                      L"Telex giản lược 1", L"Telex giản lược 2"};

struct Hit {
    Box box;
    std::function<void()> action;
};

struct Ui {
    HWND wnd = nullptr;
    HWND editKey = nullptr, editText = nullptr;
    HFONT editFont = nullptr;
    HBRUSH editBrush = nullptr;
    Canvas canvas;
    Theme theme{};
    std::vector<Hit> hits;
    int page = kGeneral;
    int hover = -1;
    int focus = -1;          // keyboard focus, index into hits
    float scroll = 0;        // list of the current page
    float maxScroll = 0;
    int selectedMacro = -1;
    std::wstring status;     // feedback line of the macro and convert pages
    bool statusError = false;
} ui;

void Redraw() {
    if (ui.wnd) InvalidateRect(ui.wnd, nullptr, FALSE);
}

float Scale() { return GetDpiForWindow(ui.wnd) / 96.0f; }

void SetStatus(const std::wstring& text, bool error = false) {
    ui.status = text;
    ui.statusError = error;
    Redraw();
}

// ---------------------------------------------------------------------------
// controls
// ---------------------------------------------------------------------------
int AddHit(const Box& b, std::function<void()> action) {
    ui.hits.push_back({b, std::move(action)});
    return (int)ui.hits.size() - 1;
}

bool Hovered(int index) { return index == ui.hover; }

void FocusRing(int index, const Box& b, float radius) {
    if (index == ui.focus)
        ui.canvas.Stroke({b.x - 3, b.y - 3, b.w + 6, b.h + 6}, ui.theme.accent, radius + 3, 2);
}

void Toggle(float right, float cy, bool on, std::function<void()> action) {
    Box b{right - 38, cy - 10, 38, 20};
    int i = AddHit(b, std::move(action));
    Canvas& c = ui.canvas;
    if (on) {
        c.Fill(b, ui.theme.accent, 10);
        c.Circle(b.x + 28, cy, 7, ui.theme.onAccent);
    } else {
        c.Stroke(b, Hovered(i) ? ui.theme.muted : ui.theme.border, 10);
        c.Circle(b.x + 10, cy, 6, ui.theme.muted);
    }
    FocusRing(i, b, 10);
}

// A labelled row with a switch on the right. Returns the next y.
float ToggleRow(float y, const wchar_t* title, const wchar_t* note, bool on, std::function<void()> action) {
    float h = note ? 52.0f : 40.0f;
    Canvas& c = ui.canvas;
    if (note) {
        c.Text(title, {kLeft, y + 7, kContent - 60, 20}, Font::Body, ui.theme.text);
        c.Text(note, {kLeft, y + 27, kContent - 60, 18}, Font::Small, ui.theme.muted);
    } else {
        c.Text(title, {kLeft, y, kContent - 60, h}, Font::Body, ui.theme.text);
    }
    Toggle(kRight, y + h / 2, on, std::move(action));
    return y + h;
}

// Flip a boolean setting.
std::function<void()> Flip(bool Settings::* field) {
    return [field] {
        g_app.settings.*field = !(g_app.settings.*field);
        g_app.SettingsChanged();
    };
}

void Button(const Box& b, const std::wstring& label, bool primary, std::function<void()> action) {
    int i = AddHit(b, std::move(action));
    Canvas& c = ui.canvas;
    if (primary) {
        c.Fill(b, ui.theme.accent, 6);
        if (Hovered(i)) c.Stroke(b, ui.theme.text, 6);
        c.Text(label, b, Font::Strong, ui.theme.onAccent, Align::Center);
    } else {
        c.Fill(b, Hovered(i) ? ui.theme.hover : ui.theme.field, 6);
        c.Stroke(b, ui.theme.border, 6);
        c.Text(label, b, Font::Body, ui.theme.text, Align::Center);
    }
    FocusRing(i, b, 6);
}

void Segmented(float x, float y, float w, const std::vector<std::wstring>& items, int selected,
               std::function<void(int)> choose) {
    Canvas& c = ui.canvas;
    float each = w / items.size();
    c.Fill({x, y, w, 30}, ui.theme.hover, 7);
    for (size_t n = 0; n < items.size(); ++n) {
        Box b{x + each * n + 2, y + 2, each - 4, 26};
        int i = AddHit(b, [choose, n] { choose((int)n); });
        bool on = (int)n == selected;
        if (on) {
            c.Fill(b, ui.theme.dark ? ui.theme.border : ui.theme.bg, 5);
            c.Stroke(b, ui.theme.border, 5);
        }
        c.Text(items[n], b, on ? Font::Strong : Font::Body, on || Hovered(i) ? ui.theme.text : ui.theme.muted,
               Align::Center);
        FocusRing(i, b, 5);
    }
}

// Shows a native menu below the control; returns the chosen index or -1.
int PopupList(const Box& b, const std::vector<std::wstring>& items, int selected) {
    HMENU menu = CreatePopupMenu();
    for (size_t i = 0; i < items.size(); ++i)
        AppendMenuW(menu, MF_STRING | ((int)i == selected ? MF_CHECKED : 0), i + 1, items[i].c_str());
    POINT pt{(LONG)(b.x * Scale()), (LONG)((b.y + b.h + 2) * Scale())};
    ClientToScreen(ui.wnd, &pt);
    int id = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, ui.wnd, nullptr);
    DestroyMenu(menu);
    return id - 1;
}

void Dropdown(const Box& b, const std::vector<std::wstring>& items, int selected,
              std::function<void(int)> choose) {
    int i = AddHit(b, [b, items, selected, choose] {
        int n = PopupList(b, items, selected);
        if (n >= 0) choose(n);
    });
    Canvas& c = ui.canvas;
    c.Fill(b, Hovered(i) ? ui.theme.hover : ui.theme.field, 6);
    c.Stroke(b, ui.theme.border, 6);
    c.Text(selected >= 0 ? items[selected] : L"", {b.x + 12, b.y, b.w - 36, b.h}, Font::Body, ui.theme.text);
    float cx = b.x + b.w - 17, cy = b.y + b.h / 2;
    c.Line(cx - 4, cy - 2, cx, cy + 2, ui.theme.muted, 1.4f);
    c.Line(cx, cy + 2, cx + 4, cy - 2, ui.theme.muted, 1.4f);
    FocusRing(i, b, 6);
}

void Title(const wchar_t* title, const wchar_t* note) {
    ui.canvas.Text(title, {kLeft, 22, kContent, 28}, Font::Title, ui.theme.text);
    ui.canvas.Text(note, {kLeft, 52, kContent, 18}, Font::Small, ui.theme.muted);
}

void Separator(float y) { ui.canvas.Line(kLeft, y + 0.5f, kRight, y + 0.5f, ui.theme.line); }

void Section(float y, const wchar_t* label) {
    ui.canvas.Text(label, {kLeft, y, kContent, 20}, Font::Strong, ui.theme.text);
}

void StatusLine(float y) {
    ui.canvas.Text(ui.status, {kLeft, y, kContent, 18}, Font::Small,
                   ui.statusError ? ui.theme.danger : ui.theme.muted);
}

// ---------------------------------------------------------------------------
// file dialogs
// ---------------------------------------------------------------------------
std::wstring FileDialog(bool save, const wchar_t* filter, const wchar_t* suggested = L"") {
    wchar_t path[1024] = {};
    wcsncpy(path, suggested, 1023);
    OPENFILENAMEW o{sizeof(o)};
    o.hwndOwner = ui.wnd;
    o.lpstrFilter = filter;
    o.lpstrFile = path;
    o.nMaxFile = 1024;
    o.lpstrDefExt = L"txt";
    o.Flags = OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    bool ok = save ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o);
    return ok ? path : L"";
}

constexpr wchar_t kTextFilter[] = L"Tệp văn bản (*.txt)\0*.txt\0Tất cả (*.*)\0*.*\0";
constexpr wchar_t kDocumentFilter[] =
    L"Văn bản, RTF, HTML\0*.txt;*.rtf;*.htm;*.html\0Tất cả (*.*)\0*.*\0";

// ---------------------------------------------------------------------------
// page: general
// ---------------------------------------------------------------------------
void GeneralPage() {
    Settings& s = g_app.settings;
    Canvas& c = ui.canvas;
    Title(L"Bộ gõ", L"Kiểu gõ, bảng mã và cách bỏ dấu tiếng Việt.");

    float y = 88;
    c.Text(L"Ngôn ngữ đang gõ", {kLeft, y, 200, 30}, Font::Body, ui.theme.text);
    Segmented(kRight - 260, y, 260, {L"Tiếng Việt", L"Tiếng Anh"}, s.vietnamese ? 0 : 1,
              [](int n) { g_app.SetVietnamese(n == 0, true); });

    y += 44;
    c.Text(L"Kiểu gõ", {kLeft, y, 200, 30}, Font::Body, ui.theme.text);
    std::vector<std::wstring> names;
    std::vector<int> ids;
    for (int i : {0, 1, 2, 5, 6, 3, 4}) {
        if (i == kUserDefined && s.userKeymap.empty()) continue;
        ids.push_back(i);
        names.push_back(kInputNames[i]);
    }
    int sel = (int)(std::find(ids.begin(), ids.end(), s.inputMethod) - ids.begin());
    if (sel == (int)ids.size()) sel = 0;
    Dropdown({kRight - 260, y, 260, 30}, names, sel, [ids](int n) {
        g_app.settings.inputMethod = ids[n];
        g_app.SettingsChanged();
    });

    y += 44;
    c.Text(L"Bảng mã", {kLeft, y, 200, 30}, Font::Body, ui.theme.text);
    std::vector<std::wstring> sets;
    int cs = 0;
    for (size_t i = 0; i < Charsets().size(); ++i) {
        sets.push_back(Charsets()[i].name);
        if (Charsets()[i].id == s.charset) cs = (int)i;
    }
    Dropdown({kRight - 260, y, 260, 30}, sets, cs, [](int n) {
        g_app.settings.charset = Charsets()[n].id;
        g_app.SettingsChanged();
    });

    y += 44;
    c.Text(L"Phím chuyển Việt/Anh", {kLeft, y, 200, 30}, Font::Body, ui.theme.text);
    Segmented(kRight - 260, y, 260, {L"Ctrl + Shift", L"Alt + Z"}, s.switchKey, [](int n) {
        g_app.settings.switchKey = n;
        g_app.SettingsChanged();
    });

    y += 50;
    Separator(y);
    y += 8;
    y = ToggleRow(y, L"Bỏ dấu tự do", L"Gõ dấu ở cuối từ: toans → toán", s.freeMarking, Flip(&Settings::freeMarking));
    y = ToggleRow(y, L"Đặt dấu kiểu mới (oà, uý)", L"Tắt để dùng kiểu cũ: òa, úy", s.modernStyle,
                  Flip(&Settings::modernStyle));
    y = ToggleRow(y, L"Kiểm tra chính tả", L"Không bỏ dấu cho vần không có trong tiếng Việt", s.spellCheck,
                  Flip(&Settings::spellCheck));
    ToggleRow(y, L"Khôi phục phím với từ sai", L"Trả lại đúng các phím đã gõ khi từ không phải tiếng Việt",
              s.spellCheck && s.autoRestore, [] {
                  Settings& s = g_app.settings;
                  s.autoRestore = !(s.spellCheck && s.autoRestore);
                  if (s.autoRestore) s.spellCheck = true;
                  g_app.SettingsChanged();
              });
}

// ---------------------------------------------------------------------------
// scrolling list helper
// ---------------------------------------------------------------------------
void BeginList(const Box& area, float contentHeight) {
    ui.maxScroll = std::max(0.0f, contentHeight - (area.h - 2));
    ui.scroll = std::clamp(ui.scroll, 0.0f, ui.maxScroll);
    ui.canvas.Stroke(area, ui.theme.line, 8);
    ui.canvas.PushClip({area.x + 1, area.y + 1, area.w - 2, area.h - 2});
}

void EndList(const Box& area, size_t firstHit) {
    ui.canvas.PopClip();
    // Rows scrolled out of view must not react to the mouse.
    for (size_t i = firstHit; i < ui.hits.size(); ++i) {
        Box& b = ui.hits[i].box;
        if (b.y + b.h / 2 < area.y || b.y + b.h / 2 > area.y + area.h) b.w = 0;
    }
    if (ui.maxScroll > 0) {
        float track = area.h - 12;
        float thumb = std::max(24.0f, track * area.h / (area.h + ui.maxScroll));
        float top = area.y + 6 + (track - thumb) * ui.scroll / ui.maxScroll;
        ui.canvas.Fill({area.x + area.w - 7, top, 3, thumb}, ui.theme.border, 1.5f);
    }
}

// ---------------------------------------------------------------------------
// page: applications
// ---------------------------------------------------------------------------
void AppsPage() {
    Settings& s = g_app.settings;
    Canvas& c = ui.canvas;
    Title(L"Ứng dụng", L"Mỗi ứng dụng tự giữ kiểu gõ tiếng Việt hoặc tiếng Anh của nó.");

    float y = ToggleRow(80, L"Nhớ kiểu gõ theo ứng dụng", nullptr, s.perApp, Flip(&Settings::perApp));
    y += 4;
    c.Text(L"Ứng dụng mở lần đầu", {kLeft, y, 180, 30}, Font::Body, ui.theme.text);
    Segmented(kRight - 340, y, 340, {L"Tiếng Việt", L"Tiếng Anh", L"Giữ nguyên"}, s.newAppMode, [](int n) {
        g_app.settings.newAppMode = n;
        g_app.SettingsChanged();
    });

    y += 46;
    Box area{kLeft, y, kContent, kHeight - y - 62};
    const auto& apps = g_app.apps.apps();
    BeginList(area, apps.size() * 40.0f);
    size_t first = ui.hits.size();
    float row = area.y + 1 - ui.scroll;
    if (apps.empty())
        c.Text(L"Chưa có ứng dụng nào. Chuyển sang một ứng dụng để thêm vào danh sách.", area, Font::Small,
               ui.theme.muted, Align::Center);
    for (const auto& [exe, viet] : apps) {
        if (row + 40 > area.y && row < area.y + area.h) {
            std::wstring name = exe;
            c.Text(name, {area.x + 14, row, area.w - 230, 40}, Font::Body, ui.theme.text);
            Segmented(area.x + area.w - 196, row + 5, 140, {L"Việt", L"Anh"}, viet ? 0 : 1, [name](int n) {
                g_app.apps.Remember(name, n == 0);
                if (AppMemory::Key(g_app.currentExe) == name && g_app.settings.perApp)
                    g_app.SetVietnamese(n == 0, false);
                g_app.Save();
                Redraw();
            });
            Box del{area.x + area.w - 44, row + 6, 28, 28};
            int i = AddHit(del, [name] {
                g_app.apps.Forget(name);
                g_app.Save();
                Redraw();
            });
            if (Hovered(i)) c.Fill(del, ui.theme.hover, 6);
            float cx = del.x + 14, cy = del.y + 14;
            c.Line(cx - 4, cy - 4, cx + 4, cy + 4, ui.theme.muted, 1.4f);
            c.Line(cx - 4, cy + 4, cx + 4, cy - 4, ui.theme.muted, 1.4f);
            FocusRing(i, del, 6);
            c.Line(area.x + 14, row + 40, area.x + area.w - 14, row + 40, ui.theme.line);
        }
        row += 40;
    }
    EndList(area, first);

    Button({kRight - 130, kHeight - 48, 130, 30}, L"Xóa danh sách", false, [] {
        if (g_app.apps.apps().empty()) return;
        if (MessageBoxW(ui.wnd, L"Xóa toàn bộ kiểu gõ đã nhớ của các ứng dụng?", kAppName,
                        MB_OKCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2) != IDOK)
            return;
        g_app.apps.Clear();
        g_app.Save();
        Redraw();
    });
}

// ---------------------------------------------------------------------------
// page: macros
// ---------------------------------------------------------------------------
std::wstring EditValue(HWND edit) {
    std::wstring s(GetWindowTextLengthW(edit) + 1, 0);
    s.resize(GetWindowTextW(edit, s.data(), (int)s.size()));
    return s;
}

void SelectMacro(int index) {
    ui.selectedMacro = index;
    bool valid = index >= 0 && index < (int)g_app.macros.size();
    SetWindowTextW(ui.editKey, valid ? g_app.macros[index].first.c_str() : L"");
    SetWindowTextW(ui.editText, valid ? g_app.macros[index].second.c_str() : L"");
    Redraw();
}

void SaveMacroEntry() {
    std::wstring key = EditValue(ui.editKey), text = EditValue(ui.editText);
    if (key.empty() || text.empty()) return SetStatus(L"Nhập cả từ viết tắt và nội dung.", true);
    if (key.find_first_of(L": \t") != std::wstring::npos)
        return SetStatus(L"Từ viết tắt không được chứa dấu cách hoặc dấu hai chấm.", true);
    auto& list = g_app.macros;
    auto it = std::find_if(list.begin(), list.end(),
                           [&](const Macro& m) { return _wcsicmp(m.first.c_str(), key.c_str()) == 0; });
    if (it != list.end()) it->second = text;
    else if (list.size() < kMaxMacros) list.emplace_back(key, text);
    else return SetStatus(L"Bảng gõ tắt đã đầy.", true);
    g_app.MacrosChanged();
    SelectMacro(-1);
    SetFocus(ui.editKey);
    SetStatus(L"Đã lưu “" + key + L"”.");
}

void DeleteMacroEntry() {
    if (ui.selectedMacro < 0 || ui.selectedMacro >= (int)g_app.macros.size())
        return SetStatus(L"Chọn một dòng trong danh sách để xóa.", true);
    g_app.macros.erase(g_app.macros.begin() + ui.selectedMacro);
    g_app.MacrosChanged();
    SelectMacro(-1);
    SetStatus(L"Đã xóa.");
}

void ImportMacros() {
    std::wstring path = FileDialog(false, kTextFilter);
    if (path.empty()) return;
    std::vector<Macro> loaded = LoadMacros(path);
    if (loaded.empty()) return SetStatus(L"Không đọc được mục gõ tắt nào từ tệp này.", true);
    size_t added = 0;
    for (const Macro& m : loaded) {
        auto it = std::find_if(g_app.macros.begin(), g_app.macros.end(), [&](const Macro& old) {
            return _wcsicmp(old.first.c_str(), m.first.c_str()) == 0;
        });
        if (it != g_app.macros.end()) it->second = m.second;
        else if (g_app.macros.size() < kMaxMacros) g_app.macros.push_back(m);
        else continue;
        ++added;
    }
    g_app.MacrosChanged();
    SetStatus(L"Đã nhập " + std::to_wstring(added) + L" mục.");
}

void PlaceEdit(HWND edit, const Box& b) {
    float k = Scale();
    ui.canvas.Fill(b, ui.theme.field, 6);
    ui.canvas.Stroke(b, GetFocus() == edit ? ui.theme.accent : ui.theme.border, 6);
    SetWindowPos(edit, nullptr, (int)((b.x + 10) * k), (int)((b.y + 5) * k), (int)((b.w - 20) * k),
                 (int)(20 * k), SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void MacroPage() {
    Settings& s = g_app.settings;
    Canvas& c = ui.canvas;
    Title(L"Gõ tắt", L"Gõ từ viết tắt rồi nhấn phím cách để thay bằng nội dung đầy đủ.");

    float y = ToggleRow(80, L"Bật gõ tắt", nullptr, s.macroEnabled, Flip(&Settings::macroEnabled));
    y = ToggleRow(y, L"Dùng gõ tắt cả khi đang ở tiếng Anh", nullptr, s.macroInEnglish,
                  Flip(&Settings::macroInEnglish));

    y += 10;
    PlaceEdit(ui.editKey, {kLeft, y, 130, 30});
    PlaceEdit(ui.editText, {kLeft + 138, y, kContent - 138 - 88, 30});
    Button({kRight - 80, y, 80, 30}, L"Lưu", true, SaveMacroEntry);

    y += 40;
    Box area{kLeft, y, kContent, kHeight - y - 74};
    BeginList(area, g_app.macros.size() * 34.0f);
    size_t first = ui.hits.size();
    float row = area.y + 1 - ui.scroll;
    if (g_app.macros.empty())
        c.Text(L"Chưa có mục gõ tắt nào.", area, Font::Small, ui.theme.muted, Align::Center);
    for (size_t n = 0; n < g_app.macros.size(); ++n, row += 34) {
        if (row + 34 <= area.y || row >= area.y + area.h) continue;
        Box b{area.x + 4, row + 2, area.w - 14, 30};
        int i = AddHit(b, [n] { SelectMacro((int)n); });
        if ((int)n == ui.selectedMacro || Hovered(i)) c.Fill(b, ui.theme.hover, 6);
        c.Text(g_app.macros[n].first, {b.x + 10, b.y, 116, b.h}, Font::Strong, ui.theme.text);
        c.Text(g_app.macros[n].second, {b.x + 134, b.y, b.w - 144, b.h}, Font::Body, ui.theme.text);
        FocusRing(i, b, 6);
    }
    EndList(area, first);

    StatusLine(kHeight - 70);
    float by = kHeight - 48;
    Button({kLeft, by, 80, 30}, L"Xóa", false, DeleteMacroEntry);
    Button({kRight - 196, by, 94, 30}, L"Nhập tệp…", false, ImportMacros);
    Button({kRight - 94, by, 94, 30}, L"Xuất tệp…", false, [] {
        std::wstring path = FileDialog(true, kTextFilter, L"ukmacro.txt");
        if (path.empty()) return;
        bool ok = SaveMacros(path, g_app.macros);
        SetStatus(ok ? L"Đã xuất bảng gõ tắt." : L"Không ghi được tệp.", !ok);
    });
}

// ---------------------------------------------------------------------------
// page: convert
// ---------------------------------------------------------------------------
void CharsetPicker(float y, const wchar_t* label, int* value) {
    ui.canvas.Text(label, {kLeft, y, 200, 30}, Font::Body, ui.theme.text);
    std::vector<std::wstring> names;
    int sel = 0;
    for (size_t i = 0; i < Charsets().size(); ++i) {
        names.push_back(Charsets()[i].name);
        if (Charsets()[i].id == *value) sel = (int)i;
    }
    Dropdown({kRight - 260, y, 260, 30}, names, sel, [value](int n) {
        *value = Charsets()[n].id;
        Redraw();
    });
}

void ConvertPage() {
    Title(L"Chuyển mã", L"Đổi bảng mã cho văn bản trong clipboard hoặc trong tệp.");
    CharsetPicker(88, L"Bảng mã nguồn", &g_app.convertFrom);
    CharsetPicker(132, L"Bảng mã đích", &g_app.convertTo);
    Button({kRight - 100, 176, 100, 30}, L"Đảo chiều", false, [] {
        std::swap(g_app.convertFrom, g_app.convertTo);
        Redraw();
    });

    ConvertOptions& o = g_app.convertOptions;
    ui.canvas.Text(L"Chữ hoa, chữ thường", {kLeft, 220, 200, 30}, Font::Body, ui.theme.text);
    Segmented(kRight - 340, 220, 340, {L"Giữ nguyên", L"CHỮ HOA", L"chữ thường"}, o.upper ? 1 : o.lower ? 2 : 0,
              [](int n) {
                  g_app.convertOptions.upper = n == 1;
                  g_app.convertOptions.lower = n == 2;
                  Redraw();
              });
    float y = ToggleRow(262, L"Bỏ dấu tiếng Việt", nullptr, o.removeMarks, [] {
        g_app.convertOptions.removeMarks = !g_app.convertOptions.removeMarks;
        Redraw();
    });

    y += 14;
    Separator(y);
    y += 18;
    Button({kLeft, y, 170, 32}, L"Chuyển clipboard", true, [] {
        bool ok = g_app.ConvertClipboard();
        SetStatus(ok ? L"Đã chuyển mã. Dán để dùng kết quả." : L"Clipboard không có văn bản để chuyển.", !ok);
    });
    Button({kLeft + 180, y, 130, 32}, L"Chuyển tệp…", false, [] {
        std::wstring in = FileDialog(false, kDocumentFilter);
        if (in.empty()) return;
        // the result keeps the type of the source file
        size_t dot = in.find_last_of(L'.');
        std::wstring ext = dot == std::wstring::npos || in.find(L'\\', dot) != std::wstring::npos
                               ? L".txt" : in.substr(dot);
        std::wstring suggested = in.substr(in.find_last_of(L'\\') + 1);
        suggested = suggested.substr(0, suggested.find_last_of(L'.')) + L"-chuyen-ma" + ext;
        std::wstring out = FileDialog(true, kDocumentFilter, suggested.c_str());
        if (out.empty()) return;
        bool ok = ConvertFile(g_app.convertFrom, g_app.convertTo, in, out, g_app.convertOptions);
        SetStatus(ok ? L"Đã ghi tệp kết quả." : L"Không chuyển được tệp. Kiểm tra bảng mã nguồn.", !ok);
    });
    StatusLine(y + 44);
    ui.canvas.Text(L"Phím tắt Ctrl + Shift + F6 chuyển clipboard theo lựa chọn ở trên. "
                   L"Định dạng RTF và HTML được giữ, font cũ được đổi theo bảng mã đích.",
                   {kLeft, y + 72, kContent, 40}, Font::Small, ui.theme.muted, Align::Left, true);
}

// ---------------------------------------------------------------------------
// page: system
// ---------------------------------------------------------------------------
void SystemPage() {
    Settings& s = g_app.settings;
    Title(L"Hệ thống", L"Khởi động và tương thích với các ứng dụng.");
    float y = 80;
    y = ToggleRow(y, L"Khởi động cùng Windows", nullptr, s.runAtStartup, [] {
        Settings& s = g_app.settings;
        s.runAtStartup = !s.runAtStartup;
        bool ok = ApplyAutostart(s);
        g_app.SettingsChanged();
        if (!ok) SetStatus(L"Cần chạy Pikeyni với quyền quản trị để đổi mục khởi động.", true);
    });
    y = ToggleRow(y, L"Chạy với quyền quản trị", L"Cần để gõ được trong các ứng dụng chạy quyền Admin",
                  s.runAsAdmin, [] {
                      Settings& s = g_app.settings;
                      s.runAsAdmin = !s.runAsAdmin;
                      if (IsElevated() || !s.runAtStartup) ApplyAutostart(s);
                      g_app.SettingsChanged();
                      if (s.runAsAdmin && !IsElevated())
                          SetStatus(L"Có hiệu lực từ lần mở Pikeyni tiếp theo.");
                  });
    y = ToggleRow(y, L"Mở cửa sổ này khi khởi động", nullptr, s.showOnStartup, Flip(&Settings::showOnStartup));
    y = ToggleRow(y, L"Phát âm thanh khi chuyển Việt/Anh", nullptr, s.beepOnSwitch, Flip(&Settings::beepOnSwitch));
    Separator(y + 6);
    y += 14;
    y = ToggleRow(y, L"Sửa lỗi tự hoàn thành", L"Cho thanh địa chỉ trình duyệt và ô tính Excel",
                  s.fixAutocomplete, Flip(&Settings::fixAutocomplete));
    y = ToggleRow(y, L"Gửi ký tự qua clipboard", L"Dùng khi một ứng dụng cũ hiển thị sai chữ có dấu",
                  s.useClipboard, Flip(&Settings::useClipboard));
    Separator(y + 6);
    y += 16;
    ui.canvas.Text(L"Kiểu gõ tự định nghĩa", {kLeft, y, 200, 20}, Font::Body, ui.theme.text);
    std::wstring name = s.userKeymap.empty() ? L"Chưa chọn tệp" : s.userKeymap;
    ui.canvas.Text(name, {kLeft, y + 20, kContent - 130, 18}, Font::Small, ui.theme.muted);
    Button({kRight - 110, y + 4, 110, 30}, L"Chọn tệp…", false, [] {
        std::wstring path = FileDialog(false, kTextFilter);
        if (path.empty()) return;
        if (!g_app.composer.LoadKeymap(path)) return SetStatus(L"Tệp kiểu gõ không hợp lệ.", true);
        g_app.settings.userKeymap = path;
        g_app.settings.inputMethod = kUserDefined;
        g_app.SettingsChanged();
        SetStatus(L"Đã dùng kiểu gõ tự định nghĩa.");
    });
    StatusLine(kHeight - 28);
}

// ---------------------------------------------------------------------------
// page: about
// ---------------------------------------------------------------------------
void AboutPage() {
    Canvas& c = ui.canvas;
    Title(L"Pikeyni", (std::wstring(L"Phiên bản ") + kVersion).c_str());
    c.Text(L"Bộ gõ tiếng Việt cho Windows, nhớ kiểu gõ theo từng ứng dụng.", {kLeft, 88, kContent, 22},
           Font::Body, ui.theme.text);
    c.Text(L"Engine gõ và chuyển mã dựa trên UniKey của tác giả Phạm Kim Long (unikey.org). "
           L"Pikeyni là phần mềm độc lập, không phải sản phẩm của dự án UniKey.\n\n"
           L"Phát hành theo giấy phép GNU GPL, không kèm bảo hành. Bạn được tự do dùng, sửa và chia sẻ "
           L"theo các điều khoản của giấy phép.",
           {kLeft, 120, kContent, 140}, Font::Body, ui.theme.muted, Align::Left, true);

    float y = 262;
    Section(y, L"Phím tắt");
    y += 28;
    const wchar_t* keys[][2] = {
        {L"Chuyển Việt/Anh", g_app.settings.switchKey == kAltZ ? L"Alt + Z" : L"Ctrl + Shift"},
        {L"Mở cài đặt", L"Ctrl + Shift + F5"},
        {L"Chuyển mã clipboard", L"Ctrl + Shift + F6"},
        {L"Unicode, TCVN3, VNI, VIQR", L"Ctrl + Shift + F1 … F4"},
        {L"Ngắt từ đang gõ", L"Nhấn Ctrl"},
    };
    for (auto& k : keys) {
        c.Text(k[0], {kLeft, y, 260, 28}, Font::Body, ui.theme.text);
        c.Text(k[1], {kRight - 260, y, 260, 28}, Font::Body, ui.theme.muted, Align::Right);
        y += 28;
        Separator(y);
    }
    Button({kLeft, kHeight - 52, 150, 30}, L"Mã nguồn", false,
           [] { ShellExecuteW(ui.wnd, L"open", kRepoUrl, nullptr, nullptr, SW_SHOWNORMAL); });
}

// ---------------------------------------------------------------------------
// frame
// ---------------------------------------------------------------------------
void ShowPage(int page) {
    ui.page = page;
    ui.scroll = 0;
    ui.focus = -1;
    ui.hover = -1;
    ui.status.clear();
    ui.selectedMacro = -1;
    if (page != kMacroPage) {
        ShowWindow(ui.editKey, SW_HIDE);
        ShowWindow(ui.editText, SW_HIDE);
        SetFocus(ui.wnd);
    } else {
        SetWindowTextW(ui.editKey, L"");
        SetWindowTextW(ui.editText, L"");
    }
    Redraw();
}

void Paint() {
    PAINTSTRUCT ps;
    BeginPaint(ui.wnd, &ps);
    Canvas& c = ui.canvas;
    if (c.Begin(ui.wnd, ui.theme.bg)) {
        ui.hits.clear();
        ui.maxScroll = 0;
        c.Fill({0, 0, kSide, kHeight}, ui.theme.sidebar);
        c.Line(kSide - 0.5f, 0, kSide - 0.5f, kHeight, ui.theme.line);
        c.Text(kAppName, {22, 18, kSide - 30, 30}, Font::Title, ui.theme.text);
        float y = 66;
        for (int p = 0; p < kPageCount; ++p, y += 36) {
            Box b{10, y, kSide - 20, 32};
            int i = AddHit(b, [p] { ShowPage(p); });
            bool on = p == ui.page;
            if (on || Hovered(i)) c.Fill(b, ui.theme.hover, 6);
            if (on) c.Fill({b.x, b.y + 8, 3, 16}, ui.theme.accent, 1.5f);
            c.Text(kPageNames[p], {b.x + 14, b.y, b.w - 18, b.h}, on ? Font::Strong : Font::Body, ui.theme.text);
            FocusRing(i, b, 6);
        }
        bool viet = g_app.settings.vietnamese;
        c.Circle(26, kHeight - 30, 4, viet ? ui.theme.accent : ui.theme.muted);
        c.Text(viet ? L"Đang gõ tiếng Việt" : L"Đang gõ tiếng Anh", {38, kHeight - 40, kSide - 44, 20},
               Font::Small, ui.theme.muted);

        switch (ui.page) {
            case kGeneral: GeneralPage(); break;
            case kAppsPage: AppsPage(); break;
            case kMacroPage: MacroPage(); break;
            case kConvertPage: ConvertPage(); break;
            case kSystemPage: SystemPage(); break;
            default: AboutPage(); break;
        }
        c.End();
    }
    EndPaint(ui.wnd, &ps);
}

void Activate(int index) {
    if (index < 0 || index >= (int)ui.hits.size()) return;
    auto action = ui.hits[index].action;  // the list is rebuilt while it runs
    action();
    Redraw();
}

int HitAt(LPARAM lp) {
    float x = GET_X_LPARAM(lp) / Scale(), y = GET_Y_LPARAM(lp) / Scale();
    for (int i = (int)ui.hits.size() - 1; i >= 0; --i)
        if (ui.hits[i].box.Contains(x, y)) return i;
    return -1;
}

void MoveFocus(int step) {
    int n = (int)ui.hits.size();
    for (int tries = 0; tries < n; ++tries) {
        ui.focus = (ui.focus + step + n) % n;
        if (ui.hits[ui.focus].box.w > 0) break;
    }
    Redraw();
}

void ApplyTheme() {
    ui.theme = SystemTheme();
    BOOL dark = ui.theme.dark;
    DwmSetWindowAttribute(ui.wnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
    if (ui.editBrush) DeleteObject(ui.editBrush);
    UINT32 f = ui.theme.field;
    ui.editBrush = CreateSolidBrush(RGB(f >> 16, (f >> 8) & 255, f & 255));
    Redraw();
}

void ApplyFont() {
    if (ui.editFont) DeleteObject(ui.editFont);
    ui.editFont = CreateFontW(-MulDiv(14, GetDpiForWindow(ui.wnd), 96), 0, 0, 0, FW_NORMAL, 0, 0, 0,
                              DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    SendMessageW(ui.editKey, WM_SETFONT, (WPARAM)ui.editFont, TRUE);
    SendMessageW(ui.editText, WM_SETFONT, (WPARAM)ui.editFont, TRUE);
}

LRESULT CALLBACK Proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT:
            Paint();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            ui.canvas.Resize(wnd);
            return 0;
        case WM_MOUSEMOVE: {
            int i = HitAt(lp);
            if (i != ui.hover) {
                ui.hover = i;
                Redraw();
            }
            TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, wnd, 0};
            TrackMouseEvent(&t);
            return 0;
        }
        case WM_MOUSELEAVE:
            ui.hover = -1;
            Redraw();
            return 0;
        case WM_LBUTTONDOWN:
            SetFocus(wnd);
            ui.focus = -1;
            Redraw();
            return 0;
        case WM_LBUTTONUP:
            Activate(HitAt(lp));
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT && (HWND)wp == wnd) {
                SetCursor(LoadCursorW(nullptr, ui.hover >= 0 ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_MOUSEWHEEL:
            if (ui.maxScroll > 0) {
                ui.scroll = std::clamp(ui.scroll - GET_WHEEL_DELTA_WPARAM(wp) / 3.0f, 0.0f, ui.maxScroll);
                Redraw();
            }
            return 0;
        case WM_COMMAND:
            if (HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == EN_KILLFOCUS) Redraw();
            return 0;
        case WM_CTLCOLOREDIT: {
            UINT32 f = ui.theme.field, t = ui.theme.text;
            SetBkColor((HDC)wp, RGB(f >> 16, (f >> 8) & 255, f & 255));
            SetTextColor((HDC)wp, RGB(t >> 16, (t >> 8) & 255, t & 255));
            return (LRESULT)ui.editBrush;
        }
        case WM_SETTINGCHANGE:
            ApplyTheme();
            return 0;
        case WM_DPICHANGED: {
            auto* r = (const RECT*)lp;
            ui.canvas.Discard();
            SetWindowPos(wnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER);
            ApplyFont();
            Redraw();
            return 0;
        }
        case WM_DESTROY:
            ui.canvas.Discard();
            ui.wnd = ui.editKey = ui.editText = nullptr;
            ui.hits.clear();
            return 0;
    }
    return DefWindowProcW(wnd, msg, wp, lp);
}

}  // namespace

void ShowSettingsWindow() {
    if (ui.wnd) {
        ShowWindow(ui.wnd, IsIconic(ui.wnd) ? SW_RESTORE : SW_SHOW);
        SetForegroundWindow(ui.wnd);
        Redraw();
        return;
    }
    HINSTANCE instance = GetModuleHandleW(nullptr);
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = Proc;
        wc.hInstance = instance;
        wc.lpszClassName = kClass;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
        wc.hIconSm = wc.hIcon;
        registered = RegisterClassExW(&wc) != 0;
    }
    POINT cursor;
    GetCursorPos(&cursor);
    HMONITOR monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(monitor, &mi);

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    ui.wnd = CreateWindowExW(0, kClass, kAppName, style, mi.rcWork.left, mi.rcWork.top, 100, 100, nullptr, nullptr,
                             instance, nullptr);
    UINT dpi = GetDpiForWindow(ui.wnd);
    RECT r{0, 0, MulDiv((int)kWidth, dpi, 96), MulDiv((int)kHeight, dpi, 96)};
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, dpi);
    int w = r.right - r.left, h = r.bottom - r.top;
    SetWindowPos(ui.wnd, nullptr, (mi.rcWork.left + mi.rcWork.right - w) / 2,
                 (mi.rcWork.top + mi.rcWork.bottom - h) / 2, w, h, SWP_NOZORDER);

    auto edit = [&](int id, int limit, const wchar_t* cue) {
        HWND e = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, ui.wnd,
                                 (HMENU)(INT_PTR)id, instance, nullptr);
        SendMessageW(e, EM_SETLIMITTEXT, limit, 0);
        SendMessageW(e, 0x1501 /*EM_SETCUEBANNER*/, TRUE, (LPARAM)cue);
        return e;
    };
    ui.editKey = edit(kEditKey, (int)kMaxMacroKey, L"Viết tắt");
    ui.editText = edit(kEditText, (int)kMaxMacroText, L"Nội dung đầy đủ");
    ui.page = kGeneral;
    ui.focus = ui.hover = -1;
    ApplyFont();
    ApplyTheme();
    ShowWindow(ui.wnd, SW_SHOW);
    SetForegroundWindow(ui.wnd);
}

void RefreshSettingsWindow() { Redraw(); }

// Keyboard navigation: Tab moves, Space/Enter activates, Esc hides.
bool TranslateSettingsMessage(MSG& msg) {
    if (!ui.wnd || msg.message != WM_KEYDOWN || (msg.hwnd != ui.wnd && !IsChild(ui.wnd, msg.hwnd))) return false;
    bool inEdit = msg.hwnd != ui.wnd;
    bool back = GetKeyState(VK_SHIFT) < 0;
    switch (msg.wParam) {
        case VK_ESCAPE:
            DestroyWindow(ui.wnd);
            return true;
        case VK_TAB:
            if (msg.hwnd == ui.editKey && !back) SetFocus(ui.editText);
            else if (msg.hwnd == ui.editText && back) SetFocus(ui.editKey);
            else {
                SetFocus(ui.wnd);
                MoveFocus(back ? -1 : 1);
            }
            return true;
        case VK_RETURN:
            if (inEdit) SaveMacroEntry();
            else Activate(ui.focus);
            return true;
        case VK_SPACE:
            if (inEdit) return false;
            Activate(ui.focus);
            return true;
    }
    return false;
}

}  // namespace pk
