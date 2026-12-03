// Blue Battery - Copyright (C) 2026 LordFaisal
// SPDX-License-Identifier: GPL-3.0-only
// Additional attribution term (GPL section 7(b)): see NOTICE.
// Canvas on GDI+: part of Windows, no GPU context, very small memory footprint.
#pragma once
#include <windows.h>
#include <objidl.h>

#include <algorithm>
using std::max;
using std::min;
#include <gdiplus.h>

#include "../core/canvas.h"
#include "util_win.h"

namespace bb {

class GdipCanvas : public Canvas {
public:
    explicit GdipCanvas(Gdiplus::Graphics& graphics) : g(graphics) {
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
        Gdiplus::FontFamily probe(L"Segoe UI Variable Text");
        face = probe.IsAvailable() ? L"Segoe UI Variable Text" : L"Segoe UI";
        semi = probe.IsAvailable() ? L"Segoe UI Variable Text Semibold" : L"Segoe UI Semibold";
    }

    void fillRoundRect(Rect r, float radius, Color c) override {
        Gdiplus::SolidBrush brush(conv(c));
        if (radius <= 0.1f) {
            g.FillRectangle(&brush, r.x, r.y, r.w, r.h);
            return;
        }
        Gdiplus::GraphicsPath path;
        roundPath(path, r, radius);
        g.FillPath(&brush, &path);
    }

    void strokeRoundRect(Rect r, float radius, float width, Color c) override {
        Gdiplus::Pen pen(conv(c), width);
        Gdiplus::GraphicsPath path;
        roundPath(path, r, radius);
        g.DrawPath(&pen, &path);
    }

    void fillCircle(float cx, float cy, float radius, Color c) override {
        Gdiplus::SolidBrush brush(conv(c));
        g.FillEllipse(&brush, cx - radius, cy - radius, radius * 2, radius * 2);
    }

    void arc(float cx, float cy, float radius, float start, float sweep, float width, Color c) override {
        Gdiplus::Pen pen(conv(c), width);
        if (sweep < 359.9f) pen.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
        g.DrawArc(&pen, cx - radius, cy - radius, radius * 2, radius * 2, start, sweep);
    }

    void polyline(const Point* p, int count, float width, Color c) override {
        Gdiplus::Pen pen(conv(c), width);
        pen.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        g.DrawLines(&pen, reinterpret_cast<const Gdiplus::PointF*>(p), count);
    }

    void fillPolygon(const Point* p, int count, Color c) override {
        Gdiplus::SolidBrush brush(conv(c));
        g.FillPolygon(&brush, reinterpret_cast<const Gdiplus::PointF*>(p), count);
    }

    void text(const std::string& s, Rect r, float size, bool bold, Color c, Align align) override {
        std::wstring w = widen(s);
        Gdiplus::Font font(bold ? semi : face, size, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
        fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        fmt.SetAlignment(align == Align::Left     ? Gdiplus::StringAlignmentNear
                         : align == Align::Center ? Gdiplus::StringAlignmentCenter
                                                  : Gdiplus::StringAlignmentFar);
        Gdiplus::SolidBrush brush(conv(c));
        g.DrawString(w.c_str(), -1, &font, Gdiplus::RectF(r.x, r.y, r.w, r.h), &fmt, &brush);
    }

    float textWidth(const std::string& s, float size, bool bold) override {
        std::wstring w = widen(s);
        Gdiplus::Font font(bold ? semi : face, size, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::RectF box;
        g.MeasureString(w.c_str(), -1, &font, Gdiplus::PointF(0, 0), Gdiplus::StringFormat::GenericTypographic(),
                        &box);
        return box.Width + 1.5f;
    }

private:
    Gdiplus::Graphics& g;
    const wchar_t* face;
    const wchar_t* semi;

    static Gdiplus::Color conv(Color c) { return Gdiplus::Color(c.a, c.r, c.g, c.b); }

    static void roundPath(Gdiplus::GraphicsPath& path, Rect r, float radius) {
        float d = std::min(radius * 2, std::min(r.w, r.h));
        if (d <= 0.1f) {
            path.AddRectangle(Gdiplus::RectF(r.x, r.y, r.w, r.h));
            return;
        }
        path.AddArc(r.x, r.y, d, d, 180, 90);
        path.AddArc(r.x + r.w - d, r.y, d, d, 270, 90);
        path.AddArc(r.x + r.w - d, r.y + r.h - d, d, d, 0, 90);
        path.AddArc(r.x, r.y + r.h - d, d, d, 90, 90);
        path.CloseFigure();
    }
};

} // namespace bb
