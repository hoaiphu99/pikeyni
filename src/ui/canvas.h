// Small immediate mode drawing layer on Direct2D / DirectWrite.
// All coordinates are device independent pixels.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>

#include <map>
#include <string>

namespace pk {

struct Theme {
    bool dark;
    UINT32 bg, sidebar, text, muted, line, border, field, hover, accent, onAccent, danger;
};
Theme SystemTheme();

enum class Font { Body, Strong, Small, Title };
enum class Align { Left, Center, Right };

struct Box {
    float x, y, w, h;
    bool Contains(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

class Canvas {
public:
    bool Begin(HWND wnd, UINT32 background);
    void End();
    void Discard();
    void Resize(HWND wnd);

    void Fill(const Box& b, UINT32 color, float radius = 0);
    void Stroke(const Box& b, UINT32 color, float radius = 0, float width = 1);
    void Line(float x1, float y1, float x2, float y2, UINT32 color, float width = 1);
    void Circle(float cx, float cy, float r, UINT32 color);
    void Text(const std::wstring& s, const Box& b, Font font, UINT32 color, Align align = Align::Left,
              bool wrap = false);
    float Measure(const std::wstring& s, Font font);
    void PushClip(const Box& b);
    void PopClip();
    ~Canvas();

private:
    IDWriteTextFormat* Format(Font f);
    void SetColor(UINT32 rgb);
    ID2D1Factory* factory_ = nullptr;
    IDWriteFactory* write_ = nullptr;
    ID2D1HwndRenderTarget* target_ = nullptr;
    ID2D1SolidColorBrush* brush_ = nullptr;
    std::map<Font, IDWriteTextFormat*> formats_;
};

}  // namespace pk
