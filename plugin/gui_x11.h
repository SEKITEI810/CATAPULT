// CATAPULT GUI — X11 + Cairo window backend (shared by CLAP and VST3).
#pragma once
#include "gui_layout.h"

#include <X11/Xlib.h>
#include <cairo/cairo.h>
#include <cairo/cairo-ft.h>
#include <cairo/cairo-xlib.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#include "fonts_embedded.h"

#include <chrono>
#include <cmath>
#include <thread>

namespace egrin_gui {

struct CairoCanvas : Canvas {
    cairo_t* cr;
    explicit CairoCanvas(cairo_t* c) : cr(c) { cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND); }
    void setColor(float r, float g, float b, float a = 1.0f) override {
        cairo_set_source_rgba(cr, r, g, b, a);
    }
    void fillRect(float x, float y, float w, float h) override {
        cairo_rectangle(cr, x, y, w, h);
        cairo_fill(cr);
    }
    void strokeRect(float x, float y, float w, float h, float lw) override {
        cairo_set_line_width(cr, lw);
        cairo_rectangle(cr, x + lw / 2, y + lw / 2, w - lw, h - lw);
        cairo_stroke(cr);
    }
    void fillCircle(float cx, float cy, float r) override {
        cairo_new_path(cr);
        cairo_arc(cr, cx, cy, r, 0, 2 * M_PI);
        cairo_fill(cr);
    }
    void strokeCircle(float cx, float cy, float r, float lw) override {
        cairo_set_line_width(cr, lw);
        cairo_new_path(cr);
        cairo_arc(cr, cx, cy, r, 0, 2 * M_PI);
        cairo_stroke(cr);
    }
    void fillEllipse(float cx, float cy, float rx, float ry) override {
        cairo_new_path(cr);
        cairo_save(cr);
        cairo_translate(cr, cx, cy);
        cairo_scale(cr, rx, ry);
        cairo_arc(cr, 0, 0, 1.0, 0, 2 * M_PI);
        cairo_restore(cr);
        cairo_fill(cr);
    }
    void arcStroke(float cx, float cy, float r, float startDeg, float endDeg, float lw) override {
        cairo_set_line_width(cr, lw);
        cairo_new_path(cr);
        double a1 = (startDeg - 90.0) * M_PI / 180.0;
        double a2 = (endDeg - 90.0) * M_PI / 180.0;
        cairo_arc(cr, cx, cy, r, a1, a2);
        cairo_stroke(cr);
    }
    void line(float x1, float y1, float x2, float y2, float lw) override {
        cairo_set_line_width(cr, lw);
        cairo_new_path(cr);
        cairo_move_to(cr, x1, y1);
        cairo_line_to(cr, x2, y2);
        cairo_stroke(cr);
    }
    void smile(float cx, float cy, float w, float depth, float lw) override {
        cairo_set_line_width(cr, lw);
        cairo_new_path(cr);
        cairo_move_to(cr, cx - w, cy);
        cairo_curve_to(cr, cx - w * 0.4f, cy + depth, cx + w * 0.4f, cy + depth, cx + w, cy);
        cairo_stroke(cr);
    }
    void selectFont(int font, bool bold) {
        // embedded faces, loaded once from memory
        static cairo_font_face_t* faces[3] = {nullptr, nullptr, nullptr};
        static bool tried = false;
        if (!tried) {
            tried = true;
            static FT_Library lib = nullptr;
            if (FT_Init_FreeType(&lib) == 0) {
                auto load = [&](const unsigned char* data, unsigned int len) -> cairo_font_face_t* {
                    FT_Face face = nullptr;
                    if (FT_New_Memory_Face(lib, data, static_cast<FT_Long>(len), 0, &face) != 0)
                        return nullptr;
                    return cairo_ft_font_face_create_for_ft_face(face, 0);
                };
                faces[0] = load(kFontInterMedium, kFontInterMedium_len);
                faces[1] = load(kFontInterMedium, kFontInterMedium_len);
                faces[2] = load(kFontInterLight, kFontInterLight_len);
            }
        }
        cairo_font_face_t* face = nullptr;
        if (font == 1) face = bold ? faces[1] : faces[0];
        else if (font == 2) face = faces[2];
        if (face) {
            cairo_set_font_face(cr, face);
        } else {
            cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL,
                                   bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
        }
    }
    void text(float x, float y, const char* s, float size, bool bold, int align, int font = 0) override {
        selectFont(font, bold);
        cairo_set_font_size(cr, size);
        cairo_text_extents_t ext;
        cairo_text_extents(cr, s, &ext);
        double tx = x;
        if (align == 1) tx = x - ext.width / 2 - ext.x_bearing;
        else if (align == 2) tx = x - ext.width - ext.x_bearing;
        // vertical placement from a reference glyph so every string shares
        // one baseline (a lone "." must sit on the baseline, not float)
        cairo_text_extents_t ref;
        cairo_text_extents(cr, "0", &ref);
        double ty = y - ref.height / 2 - ref.y_bearing;
        cairo_move_to(cr, tx, ty);
        cairo_show_text(cr, s);
    }
    float textWidth(const char* s, float size, bool bold, int font = 0) override {
        selectFont(font, bold);
        cairo_set_font_size(cr, size);
        cairo_text_extents_t ext;
        cairo_text_extents(cr, s, &ext);
        return static_cast<float>(ext.x_advance);
    }
};

// Child X11 window hosting the panel. attach() creates the window under the
// host-provided parent; show()/hide()/destroy() manage its lifetime.
struct X11GuiWindow {
    Controller ctl;
    Display* dpy = nullptr;
    Window parent = 0;
    Window win = 0;
    bool running = false;
    std::thread loop;
    double lastVals[4] = {-1, -1, -1, -1};
    std::chrono::steady_clock::time_point lastClick{};
    float lastClickX = -100, lastClickY = -100;

    bool attach(unsigned long parentWindow) {
        parent = static_cast<Window>(parentWindow);
        dpy = XOpenDisplay(nullptr);
        if (!dpy) return false;
        int screen = DefaultScreen(dpy);
        win = XCreateSimpleWindow(dpy, parent, 0, 0, kW, kH, 0,
                                  BlackPixel(dpy, screen), WhitePixel(dpy, screen));
        XSelectInput(dpy, win,
                     ExposureMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask);
        return true;
    }
    void show() {
        if (!dpy || !win) return;
        XMapWindow(dpy, win);
        XFlush(dpy);
        if (!running) {
            running = true;
            loop = std::thread([this] { eventLoop(); });
        }
    }
    void hide() {
        if (!dpy || !win) return;
        XUnmapWindow(dpy, win);
        XFlush(dpy);
    }
    void destroy() {
        if (running) {
            running = false;
            if (loop.joinable()) loop.join();
        }
        if (dpy) {
            if (win) XDestroyWindow(dpy, win);
            XCloseDisplay(dpy);
            dpy = nullptr;
            win = 0;
        }
    }
    void redraw() {
        if (!dpy || !win) return;
        Visual* vis = DefaultVisual(dpy, DefaultScreen(dpy));
        cairo_surface_t* surf = cairo_xlib_surface_create(dpy, win, vis, kW, kH);
        cairo_t* cr = cairo_create(surf);
        CairoCanvas canvas(cr);
        ctl.draw(canvas);
        cairo_destroy(cr);
        cairo_surface_destroy(surf);
        XFlush(dpy);
        for (int i = 0; i < 4; ++i) lastVals[i] = ctl.readParam(ctl.plug, i);
    }
    bool paramsChanged() {
        for (int i = 0; i < 4; ++i) {
            double v = ctl.readParam(ctl.plug, i);
            if (std::fabs(v - lastVals[i]) > 1e-9) return true;
        }
        return false;
    }
    void eventLoop() {
        while (running) {
            bool needRedraw = false;
            while (XPending(dpy) > 0) {
                XEvent ev;
                XNextEvent(dpy, &ev);
                if (ev.type == Expose) {
                    needRedraw = true;
                } else if (ev.type == ButtonPress) {
                    float x = static_cast<float>(ev.xbutton.x);
                    float y = static_cast<float>(ev.xbutton.y);
                    bool fine = (ev.xbutton.state & ShiftMask) != 0;
                    if (ev.xbutton.button == 4 || ev.xbutton.button == 5) {
                        if (ctl.onWheel(x, y, ev.xbutton.button == 4 ? 1.0f : -1.0f, fine))
                            needRedraw = true;
                    } else if (ev.xbutton.button == 1) {
                        auto now = std::chrono::steady_clock::now();
                        double ms = std::chrono::duration<double, std::milli>(now - lastClick).count();
                        bool dbl = ms < 350 && std::fabs(x - lastClickX) < 6 && std::fabs(y - lastClickY) < 6;
                        lastClick = now; lastClickX = x; lastClickY = y;
                        if (dbl && ctl.onDoubleClick(x, y)) needRedraw = true;
                        else if (ctl.onMouseDown(x, y)) needRedraw = true;
                    }
                } else if (ev.type == MotionNotify) {
                    bool fine = (ev.xmotion.state & ShiftMask) != 0;
                    if (ctl.onMouseDrag(static_cast<float>(ev.xmotion.x),
                                        static_cast<float>(ev.xmotion.y), fine))
                        needRedraw = true;
                } else if (ev.type == ButtonRelease && ev.xbutton.button == 1) {
                    ctl.onMouseUp();
                }
            }
            if (!needRedraw && paramsChanged()) needRedraw = true;
            if (needRedraw) redraw();
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
    }
};

inline bool snapshotPng(Controller& ctl, const char* path) {
    cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kW, kH);
    cairo_t* cr = cairo_create(surf);
    CairoCanvas canvas(cr);
    ctl.draw(canvas);
    cairo_destroy(cr);
    cairo_status_t st = cairo_surface_write_to_png(surf, path);
    cairo_surface_destroy(surf);
    return st == CAIRO_STATUS_SUCCESS;
}

} // namespace egrin_gui
