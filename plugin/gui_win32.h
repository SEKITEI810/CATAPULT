// CATAPULT GUI — Win32 + GDI+ window backend (shared by CLAP and VST3).
#pragma once
#include "gui_layout.h"

// No WIN32_LEAN_AND_MEAN: MinGW's GDI+ headers need PROPID from objidl,
// which the lean windows.h excludes.
#include <windows.h>
#include <windowsx.h>
#include <gdiplus.h>

#include "fonts_embedded.h"

#include <cmath>

namespace egrin_gui {

struct GdiCanvas : Canvas {
    Gdiplus::Graphics* g;
    Gdiplus::Color col{255, 255, 255, 255};
    explicit GdiCanvas(Gdiplus::Graphics* gr) : g(gr) {
        g->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g->SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
    }
    void setColor(float r, float gr, float b, float a = 1.0f) override {
        col = Gdiplus::Color(static_cast<BYTE>(a * 255), static_cast<BYTE>(r * 255),
                             static_cast<BYTE>(gr * 255), static_cast<BYTE>(b * 255));
    }
    void fillRect(float x, float y, float w, float h) override {
        Gdiplus::SolidBrush br(col);
        g->FillRectangle(&br, x, y, w, h);
    }
    void strokeRect(float x, float y, float w, float h, float lw) override {
        Gdiplus::Pen pen(col, lw);
        g->DrawRectangle(&pen, x + lw / 2, y + lw / 2, w - lw, h - lw);
    }
    void fillCircle(float cx, float cy, float r) override {
        Gdiplus::SolidBrush br(col);
        g->FillEllipse(&br, cx - r, cy - r, r * 2, r * 2);
    }
    void strokeCircle(float cx, float cy, float r, float lw) override {
        Gdiplus::Pen pen(col, lw);
        g->DrawEllipse(&pen, cx - r, cy - r, r * 2, r * 2);
    }
    void fillEllipse(float cx, float cy, float rx, float ry) override {
        Gdiplus::SolidBrush br(col);
        g->FillEllipse(&br, cx - rx, cy - ry, rx * 2, ry * 2);
    }
    void arcStroke(float cx, float cy, float r, float startDeg, float endDeg, float lw) override {
        Gdiplus::Pen pen(col, lw);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        // GDI+ angles: 0 = 3 o'clock, clockwise. Ours: 0 = up, clockwise.
        g->DrawArc(&pen, cx - r, cy - r, r * 2, r * 2, startDeg - 90.0f, endDeg - startDeg);
    }
    void line(float x1, float y1, float x2, float y2, float lw) override {
        Gdiplus::Pen pen(col, lw);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        g->DrawLine(&pen, x1, y1, x2, y2);
    }
    void smile(float cx, float cy, float w, float depth, float lw) override {
        Gdiplus::Pen pen(col, lw);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        Gdiplus::PointF p0(cx - w, cy), p1(cx - w * 0.4f, cy + depth),
            p2(cx + w * 0.4f, cy + depth), p3(cx + w, cy);
        g->DrawBezier(&pen, p0, p1, p2, p3);
    }
    // embedded fonts via a private collection (bytes stay in static storage)
    static const Gdiplus::FontFamily* embeddedFamily(int font) {
        static Gdiplus::PrivateFontCollection* coll = nullptr;
        static Gdiplus::FontFamily* rajdhani = nullptr;
        static Gdiplus::FontFamily* mono = nullptr;
        static bool ready = false;
        if (!ready) {
            ready = true;
            coll = new Gdiplus::PrivateFontCollection();
            coll->AddMemoryFont(kFontInterMedium, static_cast<INT>(kFontInterMedium_len));
            coll->AddMemoryFont(kFontInterLight, static_cast<INT>(kFontInterLight_len));
            Gdiplus::FontFamily fams[8];
            INT found = 0;
            coll->GetFamilies(8, fams, &found);
            for (INT i = 0; i < found; ++i) {
                wchar_t name[64];
                fams[i].GetFamilyName(name);
                if (wcscmp(name, L"Inter Medium") == 0) rajdhani = fams[i].Clone();
                else if (wcscmp(name, L"Inter Light") == 0) mono = fams[i].Clone();
            }
        }
        const Gdiplus::FontFamily* fam = (font == 1) ? rajdhani : (font == 2) ? mono : nullptr;
        return (fam && fam->IsAvailable()) ? fam : nullptr;
    }
    void text(float x, float y, const char* s, float size, bool bold, int align, int font = 0) override {
        wchar_t ws[128];
        MultiByteToWideChar(CP_UTF8, 0, s, -1, ws, 128);
        Gdiplus::FontFamily fallback(L"Segoe UI");
        const Gdiplus::FontFamily* fam = embeddedFamily(font);
        if (!fam) fam = &fallback;
        Gdiplus::Font fontObj(fam, size, bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular,
                              Gdiplus::UnitPixel);
        Gdiplus::Font& fontRef = fontObj;
        Gdiplus::SolidBrush br(col);
        Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
        fmt.SetAlignment(align == 1 ? Gdiplus::StringAlignmentCenter
                         : align == 2 ? Gdiplus::StringAlignmentFar
                                      : Gdiplus::StringAlignmentNear);
        fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        float boxW = 400.0f;
        float bx = (align == 1) ? x - boxW / 2 : (align == 2 ? x - boxW : x);
        Gdiplus::RectF rect(bx, y - size, boxW, size * 2);
        g->DrawString(ws, -1, &fontRef, rect, &fmt, &br);
    }
    float textWidth(const char* s, float size, bool bold, int font = 0) override {
        wchar_t ws[128];
        MultiByteToWideChar(CP_UTF8, 0, s, -1, ws, 128);
        Gdiplus::FontFamily fallback(L"Segoe UI");
        const Gdiplus::FontFamily* fam = embeddedFamily(font);
        if (!fam) fam = &fallback;
        Gdiplus::Font fontObj(fam, size, bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular,
                              Gdiplus::UnitPixel);
        Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
        Gdiplus::RectF bounds;
        g->MeasureString(ws, -1, &fontObj, Gdiplus::PointF(0, 0), &fmt, &bounds);
        return bounds.Width;
    }
};

struct Win32GuiWindow {
    Controller ctl;
    HWND hwnd = nullptr;
    ULONG_PTR gdiToken = 0;
    double lastVals[4] = {-1, -1, -1, -1};
    bool dragging = false;

    static LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<Win32GuiWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (!self) return DefWindowProcW(h, msg, wp, lp);
        switch (msg) {
            case WM_PAINT: {
                PAINTSTRUCT ps;
                HDC hdc = BeginPaint(h, &ps);
                // double-buffer
                HDC mem = CreateCompatibleDC(hdc);
                HBITMAP bmp = CreateCompatibleBitmap(hdc, kW, kH);
                HGDIOBJ old = SelectObject(mem, bmp);
                {
                    Gdiplus::Graphics g(mem);
                    GdiCanvas canvas(&g);
                    self->ctl.draw(canvas);
                }
                BitBlt(hdc, 0, 0, kW, kH, mem, 0, 0, SRCCOPY);
                SelectObject(mem, old);
                DeleteObject(bmp);
                DeleteDC(mem);
                EndPaint(h, &ps);
                for (int i = 0; i < 4; ++i) self->lastVals[i] = self->ctl.readParam(self->ctl.plug, i);
                return 0;
            }
            case WM_ERASEBKGND:
                return 1;
            case WM_LBUTTONDOWN: {
                float x = static_cast<float>(GET_X_LPARAM(lp));
                float y = static_cast<float>(GET_Y_LPARAM(lp));
                SetCapture(h);
                self->dragging = true;
                if (self->ctl.onMouseDown(x, y)) InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            case WM_LBUTTONDBLCLK: {
                float x = static_cast<float>(GET_X_LPARAM(lp));
                float y = static_cast<float>(GET_Y_LPARAM(lp));
                if (self->ctl.onDoubleClick(x, y)) InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            case WM_MOUSEMOVE: {
                if (self->dragging) {
                    float x = static_cast<float>(GET_X_LPARAM(lp));
                    float y = static_cast<float>(GET_Y_LPARAM(lp));
                    bool fine = (wp & MK_SHIFT) != 0;
                    if (self->ctl.onMouseDrag(x, y, fine)) InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            case WM_LBUTTONUP:
                self->dragging = false;
                self->ctl.onMouseUp();
                ReleaseCapture();
                return 0;
            case WM_MOUSEWHEEL: {
                POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                ScreenToClient(h, &pt);
                float delta = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1.0f : -1.0f;
                bool fine = (GET_KEYSTATE_WPARAM(wp) & MK_SHIFT) != 0;
                if (self->ctl.onWheel(static_cast<float>(pt.x), static_cast<float>(pt.y), delta, fine))
                    InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            case WM_TIMER: {
                for (int i = 0; i < 4; ++i) {
                    double v = self->ctl.readParam(self->ctl.plug, i);
                    if (std::fabs(v - self->lastVals[i]) > 1e-9) {
                        InvalidateRect(h, nullptr, FALSE);
                        break;
                    }
                }
                return 0;
            }
            default:
                return DefWindowProcW(h, msg, wp, lp);
        }
    }

    bool attach(HWND parent) {
        Gdiplus::GdiplusStartupInput in;
        if (Gdiplus::GdiplusStartup(&gdiToken, &in, nullptr) != Gdiplus::Ok) return false;
        static bool registered = false;
        if (!registered) {
            WNDCLASSW wc{};
            wc.style = CS_DBLCLKS;
            wc.lpfnWndProc = wndProc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.lpszClassName = L"EndlessGrinGui";
            if (!RegisterClassW(&wc)) return false;
            registered = true;
        }
        hwnd = CreateWindowExW(0, L"EndlessGrinGui", L"", WS_CHILD | WS_CLIPSIBLINGS,
                               0, 0, kW, kH, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!hwnd) return false;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        SetTimer(hwnd, 1, 33, nullptr);
        return true;
    }
    void show() {
        if (hwnd) {
            ShowWindow(hwnd, SW_SHOW);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }
    void hide() {
        if (hwnd) ShowWindow(hwnd, SW_HIDE);
    }
    void destroy() {
        if (hwnd) {
            KillTimer(hwnd, 1);
            DestroyWindow(hwnd);
            hwnd = nullptr;
        }
        if (gdiToken) {
            Gdiplus::GdiplusShutdown(gdiToken);
            gdiToken = 0;
        }
    }
};

} // namespace egrin_gui
