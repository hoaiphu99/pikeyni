// SPDX-License-Identifier: GPL-2.0-or-later
#include "canvas.h"

namespace pk {

Theme SystemTheme() {
    DWORD light = 1, size = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    if (light)
        return {false, 0xFFFFFF, 0xF6F7F8, 0x1B1D1F, 0x646A71, 0xE6E8EB,
                0xCDD1D6, 0xFFFFFF, 0xEDEFF1, 0x146E5A, 0xFFFFFF, 0xB3352C};
    return {true, 0x1D1E20, 0x242528, 0xECEDEE, 0x9DA3AA, 0x323438,
            0x494C52, 0x26282B, 0x2E3034, 0x45B292, 0x0E1F1A, 0xF07C72};
}

bool Canvas::Begin(HWND wnd, UINT32 background) {
    if (!factory_) D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &factory_);
    if (!write_)
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)&write_);
    if (!factory_ || !write_) return false;
    if (!target_) {
        RECT rc;
        GetClientRect(wnd, &rc);
        float dpi = (float)GetDpiForWindow(wnd);
        auto props = D2D1::RenderTargetProperties();
        props.dpiX = props.dpiY = dpi;
        if (FAILED(factory_->CreateHwndRenderTarget(
                props, D2D1::HwndRenderTargetProperties(wnd, D2D1::SizeU(rc.right, rc.bottom)), &target_)))
            return false;
        target_->CreateSolidColorBrush(D2D1::ColorF(0), &brush_);
    }
    target_->BeginDraw();
    target_->Clear(D2D1::ColorF(background));
    return true;
}

void Canvas::End() {
    if (target_ && target_->EndDraw() == D2DERR_RECREATE_TARGET) Discard();
}

void Canvas::Discard() {
    if (brush_) brush_->Release(), brush_ = nullptr;
    if (target_) target_->Release(), target_ = nullptr;
}

void Canvas::Resize(HWND wnd) {
    if (!target_) return;
    RECT rc;
    GetClientRect(wnd, &rc);
    target_->Resize(D2D1::SizeU(rc.right, rc.bottom));
}

Canvas::~Canvas() {
    Discard();
    for (auto& f : formats_) f.second->Release();
    if (write_) write_->Release();
    if (factory_) factory_->Release();
}

void Canvas::SetColor(UINT32 rgb) { brush_->SetColor(D2D1::ColorF(rgb)); }

static D2D1_RECT_F Rect(const Box& b) { return D2D1::RectF(b.x, b.y, b.x + b.w, b.y + b.h); }

void Canvas::Fill(const Box& b, UINT32 color, float radius) {
    SetColor(color);
    if (radius > 0) target_->FillRoundedRectangle(D2D1::RoundedRect(Rect(b), radius, radius), brush_);
    else target_->FillRectangle(Rect(b), brush_);
}

void Canvas::Stroke(const Box& b, UINT32 color, float radius, float width) {
    SetColor(color);
    float h = width / 2;
    Box in{b.x + h, b.y + h, b.w - width, b.h - width};
    target_->DrawRoundedRectangle(D2D1::RoundedRect(Rect(in), radius, radius), brush_, width);
}

void Canvas::Line(float x1, float y1, float x2, float y2, UINT32 color, float width) {
    SetColor(color);
    target_->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), brush_, width);
}

void Canvas::Circle(float cx, float cy, float r, UINT32 color) {
    SetColor(color);
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), brush_);
}

IDWriteTextFormat* Canvas::Format(Font f) {
    auto it = formats_.find(f);
    if (it != formats_.end()) return it->second;
    float size = 13.5f;
    DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL;
    if (f == Font::Strong) weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
    if (f == Font::Small) size = 12.0f;
    if (f == Font::Title) size = 20.0f, weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
    IDWriteTextFormat* format = nullptr;
    write_->CreateTextFormat(L"Segoe UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                             size, L"vi-VN", &format);
    formats_[f] = format;
    return format;
}

void Canvas::Text(const std::wstring& s, const Box& b, Font font, UINT32 color, Align align, bool wrap) {
    IDWriteTextFormat* format = Format(font);
    if (!format || s.empty()) return;
    format->SetTextAlignment(align == Align::Left     ? DWRITE_TEXT_ALIGNMENT_LEADING
                             : align == Align::Center ? DWRITE_TEXT_ALIGNMENT_CENTER
                                                      : DWRITE_TEXT_ALIGNMENT_TRAILING);
    format->SetParagraphAlignment(wrap ? DWRITE_PARAGRAPH_ALIGNMENT_NEAR : DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    format->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    SetColor(color);
    target_->DrawText(s.c_str(), (UINT32)s.size(), format, Rect(b), brush_, D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

float Canvas::Measure(const std::wstring& s, Font font) {
    IDWriteTextLayout* layout = nullptr;
    if (FAILED(write_->CreateTextLayout(s.c_str(), (UINT32)s.size(), Format(font), 2000, 100, &layout))) return 0;
    layout->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    layout->Release();
    return m.width;
}

void Canvas::PushClip(const Box& b) { target_->PushAxisAlignedClip(Rect(b), D2D1_ANTIALIAS_MODE_ALIASED); }
void Canvas::PopClip() { target_->PopAxisAlignedClip(); }

}  // namespace pk
