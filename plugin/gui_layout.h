// CATAPULT GUI: platform-independent layout, drawing and interaction.
// Backends (X11/Cairo, Win32/GDI) implement Canvas and forward mouse events.
#pragma once
#include "../src/endless_grin.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace egrin_gui {

constexpr int kW = 560;
constexpr int kH = 560;

// parameter ids shared by all wrappers
enum : uint32_t {
    PID_BYPASS = 0, PID_INTENSITY = 1, PID_PRESET = 2, PID_OUTPUT = 3,
    PID_MIX = 4, PID_SPACE = 5, PID_RISER = 6, PID_FILTER = 7, PID_LOWKEEP = 8,
    PID_LEVELMATCH = 9, PID_CURVE = 10, PID_DELAYSYNC = 11, PID_DIRECTION = 12, PID_FREEZE = 13
};

struct Canvas {
    virtual ~Canvas() = default;
    virtual void setColor(float r, float g, float b, float a = 1.0f) = 0;
    virtual void fillRect(float x, float y, float w, float h) = 0;
    virtual void strokeRect(float x, float y, float w, float h, float lw) = 0;
    virtual void fillCircle(float cx, float cy, float r) = 0;
    virtual void strokeCircle(float cx, float cy, float r, float lw) = 0;
    virtual void fillEllipse(float cx, float cy, float rx, float ry) = 0;
    // arc stroke; angles in degrees, 0 = up, clockwise positive
    virtual void arcStroke(float cx, float cy, float r, float startDeg, float endDeg, float lw) = 0;
    virtual void line(float x1, float y1, float x2, float y2, float lw) = 0;
    // quadratic-bezier smile: from (cx-w, cy) via (cx, cy+depth) to (cx+w, cy)
    virtual void smile(float cx, float cy, float w, float depth, float lw) = 0;
    // y is the vertical centre of the text; align: 0 left, 1 centre, 2 right
    // font: 0 = UI sans, 1 = display (Rajdhani), 2 = mono readout (Share Tech Mono)
    virtual void text(float x, float y, const char* s, float size, bool bold, int align, int font = 0) = 0;
    // advance width of the string at this size (for tracked/silkscreen text)
    virtual float textWidth(const char* s, float size, bool bold, int font = 0) = 0;
};

inline float clampf(float x, float lo, float hi) { return std::min(hi, std::max(lo, x)); }
inline float sstep(float a, float b, float x) {
    float t = clampf((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// geometry: minimal layout — big ring knob, tension bar, preset text,
// a row of macro mini-knobs and a row of text cyclers along the bottom.
constexpr float kKnobX = 248.0f, kKnobY = 212.0f, kKnobR = 98.0f, kArcR = 116.0f;
constexpr float kMeterX = 496.0f, kMeterW = 4.0f, kMeterTop = 118.0f, kMeterBot = 306.0f;
constexpr float kPrevX = 98.0f, kNextX = 354.0f, kBtnY = 354.0f, kBtnW = 44.0f, kBtnH = 36.0f;
constexpr float kBypassX = 428.0f, kBypassY = 54.0f, kBypassW = 86.0f, kBypassH = 24.0f;
constexpr float kDotX = 248.0f, kDotY = 412.0f, kDotGap = 18.0f;
// macro mini-knobs: MIX SPACE RISER FILTER LOW OUTPUT
constexpr float kMiniY = 462.0f, kMiniR = 12.0f;
constexpr float kMiniX[6] = {76.0f, 156.0f, 236.0f, 316.0f, 396.0f, 476.0f};
constexpr uint32_t kMiniPid[6] = {PID_MIX, PID_SPACE, PID_RISER, PID_FILTER, PID_LOWKEEP, PID_OUTPUT};
constexpr const char* kMiniLabel[6] = {"MIX", "SPACE", "RISER", "FILTER", "LOW", "OUTPUT"};
constexpr double kMiniDef[6] = {100.0, 100.0, 100.0, 100.0, 0.0, 0.0};
// text cyclers / buttons along the bottom
constexpr float kCycY = 514.0f, kCycW = 70.0f, kCycH = 34.0f;
constexpr float kCycX[7] = {58.0f, 132.0f, 206.0f, 280.0f, 354.0f, 428.0f, 502.0f};
constexpr const char* kCurveNames[3] = {"Natural", "Linear", "Late"};
constexpr const char* kSyncNames[6] = {"D.8th", "8th", "1/4", "D.1/4", "16th", "8th T"};

inline float knobAngle(float intensityPct) { return -135.0f + 270.0f * (intensityPct / 110.0f); }

struct Controller {
    void* plug = nullptr;
    double (*readParam)(void*, uint32_t) = nullptr;
    void (*writeParam)(void*, uint32_t, double) = nullptr;

    enum Drag { DragNone, DragKnob, DragMini } drag = DragNone;
    float dragStartY = 0;
    double dragStartVal = 0;
    int dragMini = -1;
    uint32_t rngState = 0x2545F491u;

    double intensity() const { return readParam(plug, PID_INTENSITY); }
    int preset() const { return static_cast<int>(std::lround(readParam(plug, PID_PRESET))); }
    double outputDb() const { return readParam(plug, PID_OUTPUT); }
    bool bypassed() const { return readParam(plug, PID_BYPASS) > 0.5; }
    double param(uint32_t pid) const { return readParam(plug, pid); }
    int paramInt(uint32_t pid) const { return static_cast<int>(std::lround(readParam(plug, pid))); }

    static void miniRange(int idx, double& lo, double& hi) {
        if (kMiniPid[idx] == PID_OUTPUT) { lo = -24.0; hi = 12.0; }
        else { lo = 0.0; hi = 100.0; }
    }
    uint32_t rnd() {
        rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5;
        return rngState;
    }
    void randomize() {
        writeParam(plug, PID_PRESET, static_cast<double>(rnd() % egrin::kPresetCount));
        writeParam(plug, PID_MIX, 75.0 + (rnd() % 26));
        writeParam(plug, PID_SPACE, 30.0 + (rnd() % 71));
        writeParam(plug, PID_RISER, 20.0 + (rnd() % 81));
        writeParam(plug, PID_FILTER, 40.0 + (rnd() % 61));
        writeParam(plug, PID_LOWKEEP, static_cast<double>(rnd() % 51));
        writeParam(plug, PID_CURVE, static_cast<double>(rnd() % 3));
        writeParam(plug, PID_DELAYSYNC, static_cast<double>(rnd() % 6));
        writeParam(plug, PID_DIRECTION, (rnd() % 5 == 0) ? 1.0 : 0.0);
        writeParam(plug, PID_FREEZE, 0.0);
    }

    static bool inRect(float x, float y, float rx, float ry, float w, float h) {
        return x >= rx && x <= rx + w && y >= ry && y <= ry + h;
    }
    static bool inCircle(float x, float y, float cx, float cy, float r) {
        float dx = x - cx, dy = y - cy;
        return dx * dx + dy * dy <= r * r;
    }

    bool onMouseDown(float x, float y) {
        if (inCircle(x, y, kKnobX, kKnobY, kArcR + 8)) {
            drag = DragKnob; dragStartY = y; dragStartVal = intensity();
            return true;
        }
        for (int i = 0; i < 6; ++i) {
            if (inCircle(x, y, kMiniX[i], kMiniY, kMiniR + 12)) {
                drag = DragMini; dragMini = i; dragStartY = y;
                dragStartVal = param(kMiniPid[i]);
                return true;
            }
        }
        if (inRect(x, y, kPrevX, kBtnY, kBtnW, kBtnH)) {
            writeParam(plug, PID_PRESET, std::max(0, preset() - 1));
            return true;
        }
        if (inRect(x, y, kNextX, kBtnY, kBtnW, kBtnH)) {
            writeParam(plug, PID_PRESET, std::min(egrin::kPresetCount - 1, preset() + 1));
            return true;
        }
        if (inRect(x, y, kBypassX, kBypassY, kBypassW, kBypassH)) {
            writeParam(plug, PID_BYPASS, bypassed() ? 0.0 : 1.0);
            return true;
        }
        // preset dots
        for (int i = 0; i < egrin::kPresetCount; ++i) {
            float dx = kDotX + (i - 3) * kDotGap;
            if (inCircle(x, y, dx, kDotY, 9.0f)) {
                writeParam(plug, PID_PRESET, i);
                return true;
            }
        }
        // bottom text blocks: DROP RANDOM CURVE SYNC DIR MATCH FREEZE
        for (int i = 0; i < 7; ++i) {
            if (inRect(x, y, kCycX[i] - kCycW / 2, kCycY, kCycW, kCycH)) {
                switch (i) {
                    case 0: writeParam(plug, PID_INTENSITY, 0.0); break;
                    case 1: randomize(); break;
                    case 2: writeParam(plug, PID_CURVE, (paramInt(PID_CURVE) + 1) % 3); break;
                    case 3: writeParam(plug, PID_DELAYSYNC, (paramInt(PID_DELAYSYNC) + 1) % 6); break;
                    case 4: writeParam(plug, PID_DIRECTION, paramInt(PID_DIRECTION) ? 0.0 : 1.0); break;
                    case 5: writeParam(plug, PID_LEVELMATCH, paramInt(PID_LEVELMATCH) ? 0.0 : 1.0); break;
                    case 6: writeParam(plug, PID_FREEZE, paramInt(PID_FREEZE) ? 0.0 : 1.0); break;
                }
                return true;
            }
        }
        return false;
    }
    bool onMouseDrag(float /*x*/, float y, bool fine) {
        if (drag == DragNone) return false;
        float dy = dragStartY - y;
        if (drag == DragKnob) {
            double range = 110.0 * (fine ? 0.1 : 1.0);
            writeParam(plug, PID_INTENSITY, clampf(static_cast<float>(dragStartVal + dy / 160.0 * range), 0.0f, 110.0f));
        } else if (drag == DragMini && dragMini >= 0) {
            double lo, hi;
            miniRange(dragMini, lo, hi);
            double range = (hi - lo) * (fine ? 0.1 : 1.0);
            writeParam(plug, kMiniPid[dragMini],
                       clampf(static_cast<float>(dragStartVal + dy / 120.0 * range),
                              static_cast<float>(lo), static_cast<float>(hi)));
        }
        return true;
    }
    void onMouseUp() { drag = DragNone; }
    bool onWheel(float x, float y, float delta, bool fine) {
        if (inCircle(x, y, kKnobX, kKnobY, kArcR + 8)) {
            double step = (fine ? 0.2 : 2.0) * (delta > 0 ? 1 : -1);
            writeParam(plug, PID_INTENSITY, clampf(static_cast<float>(intensity() + step), 0.0f, 110.0f));
            return true;
        }
        for (int i = 0; i < 6; ++i) {
            if (inCircle(x, y, kMiniX[i], kMiniY, kMiniR + 12)) {
                double lo, hi;
                miniRange(i, lo, hi);
                double step = ((hi - lo) / 50.0) * (fine ? 0.2 : 1.0) * (delta > 0 ? 1 : -1);
                writeParam(plug, kMiniPid[i],
                           clampf(static_cast<float>(param(kMiniPid[i]) + step),
                                  static_cast<float>(lo), static_cast<float>(hi)));
                return true;
            }
        }
        return false;
    }
    bool onDoubleClick(float x, float y) {
        if (inCircle(x, y, kKnobX, kKnobY, kArcR + 8)) {
            writeParam(plug, PID_INTENSITY, 0.0);
            drag = DragNone;
            return true;
        }
        for (int i = 0; i < 6; ++i) {
            if (inCircle(x, y, kMiniX[i], kMiniY, kMiniR + 12)) {
                writeParam(plug, kMiniPid[i], kMiniDef[i]);
                drag = DragNone;
                return true;
            }
        }
        return false;
    }

    // tracked (letter-spaced) text, drawn glyph by glyph; returns width
    float textTracked(Canvas& c, float x, float y, const char* s, float size, bool bold,
                      int align, float tracking, int font = 1) const {
        // split into UTF-8 glyphs
        struct G { char buf[5]; float w; };
        G glyphs[64];
        int n = 0;
        float total = 0;
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); *p && n < 64;) {
            int len = (*p < 0x80) ? 1 : (*p < 0xE0) ? 2 : (*p < 0xF0) ? 3 : 4;
            std::memcpy(glyphs[n].buf, p, len);
            glyphs[n].buf[len] = 0;
            glyphs[n].w = c.textWidth(glyphs[n].buf, size, bold, font);
            total += glyphs[n].w + tracking;
            ++n;
            p += len;
        }
        if (n > 0) total -= tracking;
        float tx = (align == 1) ? x - total / 2 : (align == 2) ? x - total : x;
        for (int i = 0; i < n; ++i) {
            c.text(tx, y, glyphs[i].buf, size, bold, 0, font);
            tx += glyphs[i].w + tracking;
        }
        return total;
    }

    void draw(Canvas& c) const {
        float inten = static_cast<float>(intensity());
        bool byp = bypassed();

        // flat charcoal ground, no panel, no decoration
        c.setColor(0.063f, 0.065f, 0.075f);
        c.fillRect(0, 0, kW, kH);

        // header
        c.setColor(0.93f, 0.94f, 0.96f);
        textTracked(c, 48, 44, "CATAPULT", 12, true, 0, 3.0f);
        c.setColor(0.45f, 0.47f, 0.52f);
        textTracked(c, 512, 44, "CP-110", 11, true, 2, 2.4f);
        // bypass as plain text with state dot, top right
        float by = kBypassY + kBypassH / 2;
        if (byp) {
            c.setColor(0.95f, 0.32f, 0.30f);
            c.fillCircle(452, by, 2.5f);
            c.setColor(0.95f, 0.96f, 0.98f);
        } else {
            c.setColor(0.45f, 0.47f, 0.52f);
        }
        textTracked(c, 512, by, "BYPASS", 10, true, 2, 2.2f);

        drawKnob(c, inten);
        drawMeter(c, inten, byp);
        drawBottom(c, byp);
    }

    void drawKnob(Canvas& c, float inten) const {
        // thin track, red tail past 100
        c.setColor(0.16f, 0.17f, 0.20f);
        c.arcStroke(kKnobX, kKnobY, kArcR, -135, 135, 2.5f);
        c.setColor(0.35f, 0.17f, 0.17f);
        c.arcStroke(kKnobX, kKnobY, kArcR, knobAngle(100.0f), 135, 2.5f);
        if (inten > 0.05f) {
            c.setColor(0.25f, 0.85f, 0.77f);
            c.arcStroke(kKnobX, kKnobY, kArcR, -135, knobAngle(std::min(inten, 100.0f)), 2.5f);
            if (inten > 100.0f) {
                c.setColor(0.95f, 0.32f, 0.30f);
                c.arcStroke(kKnobX, kKnobY, kArcR, knobAngle(100.0f), knobAngle(inten), 2.5f);
            }
        }
        // end labels only
        c.setColor(0.45f, 0.47f, 0.52f);
        float a0 = knobAngle(0.0f) * 3.14159265f / 180.0f;
        float a1 = knobAngle(110.0f) * 3.14159265f / 180.0f;
        c.text(kKnobX + std::sin(a0) * (kArcR + 18), kKnobY - std::cos(a0) * (kArcR + 18), "0", 11, true, 1, 1);
        c.text(kKnobX + std::sin(a1) * (kArcR + 18), kKnobY - std::cos(a1) * (kArcR + 18), "110", 11, true, 1, 1);
        // flat disc, hairline outline, pointer line + dot
        c.setColor(0.085f, 0.09f, 0.105f);
        c.fillCircle(kKnobX, kKnobY, kKnobR);
        c.setColor(0.20f, 0.21f, 0.25f);
        c.strokeCircle(kKnobX, kKnobY, kKnobR, 1.0f);
        float ang = knobAngle(inten) * 3.14159265f / 180.0f;
        c.setColor(0.93f, 0.94f, 0.96f);
        c.line(kKnobX + std::sin(ang) * 62, kKnobY - std::cos(ang) * 62,
               kKnobX + std::sin(ang) * (kKnobR - 14), kKnobY - std::cos(ang) * (kKnobR - 14), 2.0f);
        c.fillCircle(kKnobX + std::sin(ang) * (kKnobR - 8), kKnobY - std::cos(ang) * (kKnobR - 8), 2.5f);
        // value in the centre, light numerals
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.1f", inten);
        c.setColor(0.95f, 0.96f, 0.98f);
        float numW = textTracked(c, kKnobX - 8, kKnobY - 4, buf, 46, false, 1, 0.5f, 2);
        c.setColor(0.45f, 0.47f, 0.52f);
        c.text(kKnobX - 8 + numW / 2 + 7, kKnobY - 4, "%", 15, false, 0, 2);
        c.setColor(0.45f, 0.47f, 0.52f);
        textTracked(c, kKnobX, kKnobY + 26, "INTENSITY", 9.5f, true, 1, 3.0f);
    }

    void drawMeter(Canvas& c, float inten, bool byp) const {
        float h = kMeterBot - kMeterTop;
        float fill = clampf(inten / 110.0f, 0.0f, 1.0f) * h;
        c.setColor(0.45f, 0.47f, 0.52f);
        c.text(kMeterX + 2, kMeterTop - 14, "110", 10, true, 1, 1);
        c.text(kMeterX + 2, kMeterBot + 14, "0", 10, true, 1, 1);
        // track + fill
        c.setColor(0.16f, 0.17f, 0.20f);
        c.fillRect(kMeterX, kMeterTop, kMeterW, h);
        if (!byp && fill > 0.5f) {
            float redH = clampf((inten - 100.0f) / 110.0f, 0.0f, 1.0f) * h;
            c.setColor(0.25f, 0.85f, 0.77f);
            c.fillRect(kMeterX, kMeterBot - (fill - redH), kMeterW, fill - redH);
            if (redH > 0.5f) {
                c.setColor(0.95f, 0.32f, 0.30f);
                c.fillRect(kMeterX, kMeterBot - fill, kMeterW, redH);
            }
        }
        // 100% tick
        float y100 = kMeterBot - (100.0f / 110.0f) * h;
        c.setColor(0.45f, 0.47f, 0.52f, 0.7f);
        c.line(kMeterX - 5, y100, kMeterX - 1, y100, 1.0f);
        c.setColor(0.45f, 0.47f, 0.52f);
        textTracked(c, kMeterX + 2, kMeterBot + 34, "TENSION", 8.5f, true, 1, 2.0f);
    }

    void drawBottom(Canvas& c, bool byp) const {
        (void)byp;
        int p = preset();
        // preset: plain text, arrows as text
        c.setColor(0.60f, 0.62f, 0.68f);
        c.text(kPrevX + kBtnW / 2, kBtnY + kBtnH / 2, "<", 20, false, 1, 2);
        c.text(kNextX + kBtnW / 2, kBtnY + kBtnH / 2, ">", 20, false, 1, 2);
        c.setColor(0.95f, 0.96f, 0.98f);
        c.text(kKnobX, 372, egrin::kPresets[p].name, 19, true, 1, 1);
        char tier[40];
        std::snprintf(tier, sizeof tier, "%s  %d / %d", egrin::kPresets[p].tier, p + 1, egrin::kPresetCount);
        c.setColor(0.45f, 0.47f, 0.52f);
        textTracked(c, kKnobX, 392, tier, 10, true, 1, 2.0f);
        for (int i = 0; i < egrin::kPresetCount; ++i) {
            float dx = kDotX + (i - 3) * kDotGap;
            if (i == p) c.setColor(0.25f, 0.85f, 0.77f);
            else c.setColor(0.22f, 0.23f, 0.27f);
            c.fillCircle(dx, kDotY, i == p ? 3.0f : 2.2f);
        }
        // hairline
        c.setColor(0.16f, 0.17f, 0.20f);
        c.fillRect(48, 430, kW - 96, 1.0f);
        drawMinis(c);
        drawCyclers(c);
    }

    void drawMinis(Canvas& c) const {
        for (int i = 0; i < 6; ++i) {
            double lo, hi;
            miniRange(i, lo, hi);
            double v = param(kMiniPid[i]);
            float frac = static_cast<float>((v - lo) / (hi - lo));
            float angDeg = -135.0f + 270.0f * frac;
            float cx = kMiniX[i];
            c.setColor(0.16f, 0.17f, 0.20f);
            c.arcStroke(cx, kMiniY, kMiniR + 5, -135, 135, 2.0f);
            if (kMiniPid[i] == PID_OUTPUT) c.setColor(0.45f, 0.75f, 1.0f);
            else c.setColor(0.25f, 0.85f, 0.77f);
            c.arcStroke(cx, kMiniY, kMiniR + 5, -135, angDeg, 2.0f);
            c.setColor(0.085f, 0.09f, 0.105f);
            c.fillCircle(cx, kMiniY, kMiniR);
            c.setColor(0.20f, 0.21f, 0.25f);
            c.strokeCircle(cx, kMiniY, kMiniR, 1.0f);
            float ang = angDeg * 3.14159265f / 180.0f;
            c.setColor(0.93f, 0.94f, 0.96f);
            c.fillCircle(cx + std::sin(ang) * 7.5f, kMiniY - std::cos(ang) * 7.5f, 1.6f);
            c.setColor(0.45f, 0.47f, 0.52f);
            textTracked(c, cx, kMiniY + 28, kMiniLabel[i], 8.5f, true, 1, 1.8f);
            char buf[24];
            if (kMiniPid[i] == PID_OUTPUT) std::snprintf(buf, sizeof buf, "%+.1f", v);
            else std::snprintf(buf, sizeof buf, "%.0f", v);
            c.setColor(0.85f, 0.87f, 0.91f);
            c.text(cx, kMiniY + 42, buf, 10.5f, false, 1, 2);
        }
    }

    void drawCyclers(Canvas& c) const {
        const char* labels[7] = {"DROP", "RANDOM", "CURVE", "SYNC", "DIR", "MATCH", "FREEZE"};
        char values[7][24];
        std::snprintf(values[0], 24, " ");
        std::snprintf(values[1], 24, " ");
        std::snprintf(values[2], 24, "%s", kCurveNames[paramInt(PID_CURVE) % 3]);
        std::snprintf(values[3], 24, "%s", kSyncNames[paramInt(PID_DELAYSYNC) % 6]);
        std::snprintf(values[4], 24, "%s", paramInt(PID_DIRECTION) ? "Fall" : "Rise");
        std::snprintf(values[5], 24, "%s", paramInt(PID_LEVELMATCH) ? "On" : "Off");
        std::snprintf(values[6], 24, "%s", paramInt(PID_FREEZE) ? "On" : "Off");
        for (int i = 0; i < 7; ++i) {
            float cx = kCycX[i];
            bool active = (i == 6 && paramInt(PID_FREEZE)) || (i == 4 && paramInt(PID_DIRECTION));
            c.setColor(0.45f, 0.47f, 0.52f);
            textTracked(c, cx, kCycY + 10, labels[i], 8.5f, true, 1, 1.8f);
            if (i >= 2) {
                if (active) c.setColor(0.95f, 0.45f, 0.35f);
                else c.setColor(0.88f, 0.90f, 0.94f);
                c.text(cx, kCycY + 26, values[i], 11, true, 1, 1);
            }
        }
    }
};

} // namespace egrin_gui
