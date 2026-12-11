// CATAPULT — a clean-room, one-knob build-up effect: a single "Intensity"
// control (0-110%) and seven presets from Soft to Extreme. The behaviour
// (build tension, snap to 0% for the drop) follows the well-known one-knob
// build-up format; all DSP here is original.
//
// Behind the knob sits a hidden, preset-shaped chain that is cross-faded by
// Intensity:
//   - 24 dB/oct high-pass sweep (soft presets stop near 200 Hz, hard ones
//     sweep the whole spectrum away)
//   - presence lift + air shelf + tanh saturation that grow with Intensity
//   - barber-pole (endlessly rising) phaser
//   - barber-pole frequency shifter: the signal itself rises endlessly,
//     feeding the reverb/delay sends so the echoes rise with it
//   - Freeverb-style reverb send
//   - tempo-synced ping-pong delay send (dotted 8th)
//   - filtered noise riser with envelope + LFO modulation
//   - Shepard-tone generator (endlessly rising pitch illusion)
//   - stereo widening, gentle bus compression and a soft ceiling
//   - above 100% the hard presets duck the master toward silence, so
//     snapping Intensity back to 0% lands the drop.
//
// On top of the one knob sit macro controls the community kept asking
// for: Mix, Space (reverb/delay amount), Riser (noise/Shepard/shifter
// amount), Filter (sweep depth), Low Keep (parallel low end so the kick
// survives), Level Match (loudness compensation for the sweep), knob
// Curve, Delay Sync division, Rise/Fall direction (Fall sweeps a
// low-pass down with falling risers, for downlifters) and Freeze (holds
// the reverb/delay tails for live transitions).
//
// At Intensity = 0% the processor is bit-transparent (dry nulls exactly).
//
// Header-only C++17, no dependencies. Real-time safe: no allocation, locks
// or blocking calls in process().
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace egrin {

constexpr float kPi = 3.14159265358979323846f;

inline float clampf(float x, float lo, float hi) { return std::min(hi, std::max(lo, x)); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float smoothstep(float a, float b, float x) {
    float t = clampf((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
inline float dbToGain(float db) { return std::pow(10.0f, db / 20.0f); }
inline float expMap(float lo, float hi, float t) {
    return std::exp(lerpf(std::log(lo), std::log(hi), t));
}

// ---------------------------------------------------------------- smoothers
struct OnePole {
    float z = 0.0f;
    float a = 0.0f; // pole coefficient
    void setTime(float ms, float sr) {
        a = std::exp(-1.0f / (std::max(0.1f, ms) * 0.001f * sr));
    }
    void reset(float v = 0.0f) { z = v; }
    float process(float x) {
        z = x + a * (z - x);
        return z;
    }
};

// ---------------------------------------------------------------- TPT SVF
// Zavalishin topology-preserving-transform state variable filter.
struct Svf {
    float ic1 = 0.0f, ic2 = 0.0f;
    void reset() { ic1 = ic2 = 0.0f; }
    // g = tan(pi*fc/sr), k = 1/Q
    void process(float in, float g, float k, float& lp, float& bp, float& hp) {
        float a1 = 1.0f / (1.0f + g * (g + k));
        float a2 = g * a1;
        float a3 = g * a2;
        float v3 = in - ic2;
        float v1 = a1 * ic1 + a2 * v3;
        float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1 + 1e-24f;
        ic2 = 2.0f * v2 - ic2 + 1e-24f;
        lp = v2;
        bp = v1;
        hp = in - k * v1 - v2;
    }
    float hpOnly(float in, float g, float k) {
        float lp, bp, hp;
        process(in, g, k, lp, bp, hp);
        return hp;
    }
    float lpOnly(float in, float g, float k) {
        float lp, bp, hp;
        process(in, g, k, lp, bp, hp);
        return lp;
    }
    float bpOnly(float in, float g, float k) {
        float lp, bp, hp;
        process(in, g, k, lp, bp, hp);
        return bp;
    }
};

// ---------------------------------------------------------------- Freeverb
struct Comb {
    std::vector<float> buf;
    size_t idx = 0;
    float lpState = 0.0f;
    void init(size_t n) { buf.assign(n, 0.0f); idx = 0; lpState = 0.0f; }
    void clear() { std::fill(buf.begin(), buf.end(), 0.0f); lpState = 0.0f; }
    float process(float in, float feedback, float damp) {
        float out = buf[idx];
        lpState = out * (1.0f - damp) + lpState * damp + 1e-24f;
        buf[idx] = in + lpState * feedback;
        idx = (idx + 1) % buf.size();
        return out;
    }
};
struct Allpass {
    std::vector<float> buf;
    size_t idx = 0;
    void init(size_t n) { buf.assign(n, 0.0f); idx = 0; }
    void clear() { std::fill(buf.begin(), buf.end(), 0.0f); }
    float process(float in, float feedback) {
        float bufOut = buf[idx];
        float out = -in + bufOut;
        buf[idx] = in + bufOut * feedback;
        idx = (idx + 1) % buf.size();
        return out;
    }
};

struct Reverb {
    static constexpr int kCombs = 8;
    static constexpr int kAllpasses = 4;
    Comb combs[2][kCombs];
    Allpass allpasses[2][kAllpasses];
    void prepare(float sr) {
        static const int combTune[kCombs] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
        static const int apTune[kAllpasses] = {556, 441, 341, 225};
        float scale = sr / 44100.0f;
        for (int ch = 0; ch < 2; ++ch) {
            int spread = (ch == 1) ? 23 : 0;
            for (int i = 0; i < kCombs; ++i)
                combs[ch][i].init(static_cast<size_t>((combTune[i] + spread) * scale) + 1);
            for (int i = 0; i < kAllpasses; ++i)
                allpasses[ch][i].init(static_cast<size_t>((apTune[i] + spread) * scale) + 1);
        }
    }
    void clear() {
        for (int ch = 0; ch < 2; ++ch) {
            for (auto& c : combs[ch]) c.clear();
            for (auto& a : allpasses[ch]) a.clear();
        }
    }
    // size 0..1 -> feedback 0.78..0.92 (long build-up tails), bigger =
    // darker; freeze 0..1 pushes feedback toward an endless hold and
    // mutes the input so the tail sustains without new energy
    void process(float& l, float& r, float size, float freeze = 0.0f) {
        float feedback = lerpf(lerpf(0.78f, 0.92f, size), 0.995f, freeze);
        float damp = lerpf(lerpf(0.20f, 0.45f, size), 0.06f, freeze);
        float inGain = 0.02f * (1.0f - freeze);
        float in[2] = {l * inGain, r * inGain};
        float out[2];
        for (int ch = 0; ch < 2; ++ch) {
            float acc = 0.0f;
            for (int i = 0; i < kCombs; ++i) acc += combs[ch][i].process(in[ch], feedback, damp);
            for (int i = 0; i < kAllpasses; ++i) acc = allpasses[ch][i].process(acc, 0.5f);
            out[ch] = acc * 4.0f; // make-up so mix levels are musically useful
        }
        l = out[0];
        r = out[1];
    }
};

// ---------------------------------------------------------------- delay
struct PingPongDelay {
    std::vector<float> bufL, bufR;
    size_t writePos = 0;
    float sr = 48000.0f;
    float delaySamples = 10000.0f;      // smoothed
    float lpL = 0.0f, lpR = 0.0f;       // loop lowpass states
    Svf hpL, hpR;                       // loop highpass (thins repeats)
    void prepare(float sampleRate) {
        sr = sampleRate;
        size_t n = static_cast<size_t>(sr * 2.0f) + 16;
        bufL.assign(n, 0.0f);
        bufR.assign(n, 0.0f);
        writePos = 0;
        lpL = lpR = 0.0f;
        hpL.reset();
        hpR.reset();
    }
    void clear() {
        std::fill(bufL.begin(), bufL.end(), 0.0f);
        std::fill(bufR.begin(), bufR.end(), 0.0f);
        lpL = lpR = 0.0f;
        hpL.reset();
        hpR.reset();
    }
    float readInterp(const std::vector<float>& buf, float delay) const {
        float size = static_cast<float>(buf.size());
        float pos = static_cast<float>(writePos) - delay;
        while (pos < 0.0f) pos += size;
        size_t i0 = static_cast<size_t>(pos) % buf.size();
        size_t i1 = (i0 + 1) % buf.size();
        float frac = pos - std::floor(pos);
        return buf[i0] * (1.0f - frac) + buf[i1] * frac;
    }
    // targetDelaySec, feedback 0..0.85, loopHpHz rises with Intensity
    void process(float inL, float inR, float targetDelaySec, float feedback, float loopHpHz,
                 float& outL, float& outR) {
        float target = clampf(targetDelaySec * sr, 64.0f, static_cast<float>(bufL.size()) - 64.0f);
        delaySamples += 0.0005f * (target - delaySamples); // ~40 ms glide
        float dL = readInterp(bufL, delaySamples);
        float dR = readInterp(bufR, delaySamples);
        // loop filters: LP 3.8 kHz one-pole + rising HP
        float lpCoeff = 1.0f - std::exp(-2.0f * kPi * 3800.0f / sr);
        lpL += lpCoeff * (dR - lpL); // cross-feed = ping-pong
        lpR += lpCoeff * (dL - lpR);
        float g = std::tan(kPi * clampf(loopHpHz, 20.0f, sr * 0.45f) / sr);
        float fbL = hpL.hpOnly(lpL, g, 1.414f) * feedback;
        float fbR = hpR.hpOnly(lpR, g, 1.414f) * feedback;
        bufL[writePos] = inL + fbL;
        bufR[writePos] = inR + fbR;
        writePos = (writePos + 1) % bufL.size();
        outL = dL;
        outR = dR;
    }
};

// ---------------------------------------------------------------- noise
struct NoiseRiser {
    uint32_t rngL = 0x12345678u, rngR = 0x9abcdef1u;
    Svf bpL, bpR, hpL, hpR;
    float env = 0.0f;
    float sr = 48000.0f;
    void prepare(float sampleRate) { sr = sampleRate; reset(); }
    void reset() { bpL.reset(); bpR.reset(); hpL.reset(); hpR.reset(); env = 0.0f; lfoPhase = 0.0f; }
    float white(uint32_t& s) {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return static_cast<float>(static_cast<int32_t>(s)) * (1.0f / 2147483648.0f);
    }
    float lfoPhase = 0.0f;
    // fcHz: bandpass centre sweeping up; modDepth: how strongly the input
    // envelope gates the noise; lfoRate/lfoDepth: cyclic filter + level
    // movement ("noise modulation")
    void process(float inMono, float fcHz, float modDepth, float lfoRate, float lfoDepth,
                 float& outL, float& outR) {
        float aEnv = (std::fabs(inMono) > env) ? 0.004f : 0.0004f; // ~5ms / 50ms at 48k-ish
        env += aEnv * (std::fabs(inMono) - env);
        lfoPhase += lfoRate / sr;
        if (lfoPhase >= 1.0f) lfoPhase -= 1.0f;
        float lfo = std::sin(2.0f * kPi * lfoPhase);
        float fcEff = fcHz * std::exp2(lfoDepth * 0.9f * lfo);
        float mod = (1.0f - modDepth) + modDepth * clampf(env * 2.4f, 0.0f, 1.0f);
        mod *= 1.0f - lfoDepth * 0.35f * (0.5f - 0.5f * lfo);
        float gBp = std::tan(kPi * clampf(fcEff, 40.0f, sr * 0.45f) / sr);
        float gHp = std::tan(kPi * clampf(fcEff * 0.45f, 30.0f, sr * 0.45f) / sr);
        float nL = white(rngL), nR = white(rngR);
        // bandpass (Q~1.1 -> k=0.9) gives the whistle body; HP keeps it airy
        float bL = bpL.bpOnly(nL, gBp, 0.9f);
        float bR = bpR.bpOnly(nR, gBp, 0.9f);
        outL = (hpL.hpOnly(bL, gHp, 1.414f) * 1.6f + bL * 0.4f) * mod;
        outR = (hpR.hpOnly(bR, gHp, 1.414f) * 1.6f + bR * 0.4f) * mod;
    }
};

// ---------------------------------------------------------------- Shepard
// Endlessly rising tone: N sine partials spaced one octave apart, all
// gliding up together; a raised-cosine window over log-frequency fades
// partials in at the bottom and out at the top, so the rise never resets.
struct ShepardTone {
    static constexpr int kPartials = 9;
    float phase[2][kPartials] = {};
    float glide = 0.0f; // 0..1 octave phase
    float sr = 48000.0f;
    void prepare(float sampleRate) {
        sr = sampleRate;
        glide = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < kPartials; ++i)
                phase[ch][i] = static_cast<float>(i * 37 % 100) * 0.01f; // decorrelate
    }
    void process(float periodSec, float& outL, float& outR, float dirSign = 1.0f) {
        glide += dirSign / (std::max(0.25f, periodSec) * sr);
        if (glide >= 1.0f) glide -= 1.0f;
        if (glide < 0.0f) glide += 1.0f;
        float acc[2] = {0.0f, 0.0f};
        float wSum = 0.0f;
        float mult = std::exp2(glide); // one exp2 per sample, partials are powers of two
        for (int i = 0; i < kPartials; ++i) {
            float oct = static_cast<float>(i) + glide;
            float w = std::sin(kPi * oct / static_cast<float>(kPartials));
            w *= w; // raised cosine window, peak in the middle octaves
            wSum += w;
            float freq = 40.0f * mult * static_cast<float>(1 << i);
            if (freq > sr * 0.45f) continue;
            for (int ch = 0; ch < 2; ++ch) {
                float detune = (ch == 1) ? 1.0025f : 1.0f;
                phase[ch][i] += freq * detune / sr;
                if (phase[ch][i] >= 1.0f) phase[ch][i] -= 1.0f;
                acc[ch] += w * std::sin(2.0f * kPi * phase[ch][i]);
            }
        }
        float norm = (wSum > 0.01f) ? (0.55f / wSum) : 0.0f;
        outL = acc[0] * norm;
        outR = acc[1] * norm;
    }
};

// ---------------------------------------------------------------- barber-pole phaser
// Two 6-stage allpass voices whose notch frequency sweeps upward
// exponentially; the voices are offset by half a cycle and cross-faded with
// sin^2 windows so the sweep wraps seamlessly — the phaser equivalent of a
// barber pole.
struct BarberPolePhaser {
    static constexpr int kStages = 6;
    float state[2][2][kStages] = {}; // [voice][channel][stage]
    float fb[2][2] = {};
    float phase = 0.0f;
    float sr = 48000.0f;
    void prepare(float sampleRate) {
        sr = sampleRate;
        phase = 0.0f;
        std::memset(state, 0, sizeof(state));
        std::memset(fb, 0, sizeof(fb));
    }
    void reset() { prepare(sr); }
    float voice(float in, int v, int ch, float coeff) {
        float x = in + 0.35f * fb[v][ch];
        for (int s = 0; s < kStages; ++s) {
            float y = -coeff * x + state[v][ch][s] + 1e-24f;
            state[v][ch][s] = x + coeff * y;
            x = y;
        }
        fb[v][ch] = x;
        return x;
    }
    void process(float& l, float& r, float rateHz, float dirBlend = 0.0f) {
        phase += rateHz / sr;
        if (phase >= 1.0f) phase -= 1.0f;
        float phB = phase + 0.5f;
        if (phB >= 1.0f) phB -= 1.0f;
        // 120 Hz -> 6 kHz exponential sweep (log2(50) = 5.6439);
        // dirBlend 1 sweeps downward instead (Fall mode)
        float posA = phase * (1.0f - dirBlend) + (1.0f - phase) * dirBlend;
        float posB = phB * (1.0f - dirBlend) + (1.0f - phB) * dirBlend;
        float fA = 120.0f * std::exp2(posA * 5.6439f);
        float fB = 120.0f * std::exp2(posB * 5.6439f);
        float tA = std::tan(kPi * fA / sr), tB = std::tan(kPi * fB / sr);
        float cA = (1.0f - tA) / (1.0f + tA);
        float cB = (1.0f - tB) / (1.0f + tB);
        float wA = std::sin(kPi * phase); wA *= wA;
        float wB = std::sin(kPi * phB);   wB *= wB;
        float inL = l, inR = r;
        l = wA * voice(inL, 0, 0, cA) + wB * voice(inL, 1, 0, cB);
        r = wA * voice(inR, 0, 1, cA) + wB * voice(inR, 1, 1, cB);
    }
};

// ---------------------------------------------------------------- barber-pole frequency shifter
// The "continual riser" of the reference is a barber-pole frequency
// shifter: the signal itself is single-sideband shifted upward, and two
// shifters whose shift amount ramps 0 -> max are cross-faded (sin^2
// windows, half a cycle apart) so the rise wraps seamlessly and never
// resets. Analytic signal from a Hilbert allpass network (Niemitalo
// coefficients); one network per channel feeds both modulators.
struct Hilbert {
    static constexpr float kA[4] = {0.6923878f, 0.9360654322959f, 0.9882295226860f, 0.9987488452737f};
    static constexpr float kB[4] = {0.4021921162426f, 0.8561710882420f, 0.9722909545651f, 0.9952884791278f};
    float xA[4] = {}, yA[4] = {}, xB[4] = {}, yB[4] = {};
    float xPrev = 0.0f;
    void reset() { std::memset(this, 0, sizeof(*this)); }
    static float ap(float x, float a, float& x1, float& y1) {
        float y = a * x + x1 - a * y1;
        x1 = x; y1 = y;
        return y;
    }
    void process(float in, float& iOut, float& qOut) {
        float a = in;
        for (int s = 0; s < 4; ++s) a = ap(a, kA[s], xA[s], yA[s]);
        float b = xPrev; // one-sample input delay on the Q chain
        xPrev = in;
        for (int s = 0; s < 4; ++s) b = ap(b, kB[s], xB[s], yB[s]);
        iOut = a;
        qOut = b;
    }
};

struct BarberPoleShifter {
    Hilbert hilb[2];
    float cycle = 0.0f;      // 0..1 barber-pole cycle
    float oscA = 0.0f, oscB = 0.0f; // modulator phases (cycles)
    float sr = 48000.0f;
    void prepare(float sampleRate) { sr = sampleRate; reset(); }
    void reset() {
        hilb[0].reset(); hilb[1].reset();
        cycle = 0.0f; oscA = 0.0f; oscB = 0.25f;
    }
    // maxShiftHz: shift at the top of each ramp; periodSec: cycle length
    void process(float& l, float& r, float maxShiftHz, float periodSec) {
        cycle += 1.0f / (std::max(0.5f, periodSec) * sr);
        if (cycle >= 1.0f) cycle -= 1.0f;
        float pB = cycle + 0.5f;
        if (pB >= 1.0f) pB -= 1.0f;
        oscA += (maxShiftHz * cycle) / sr;
        oscB += (maxShiftHz * pB) / sr;
        // negative maxShiftHz (Fall mode) shifts downward
        if (oscA >= 1.0f || oscA < 0.0f) oscA -= std::floor(oscA);
        if (oscB >= 1.0f || oscB < 0.0f) oscB -= std::floor(oscB);
        float wA = std::sin(kPi * cycle); wA *= wA;
        float wB = std::sin(kPi * pB);    wB *= wB;
        float cA = std::cos(2.0f * kPi * oscA), sA = std::sin(2.0f * kPi * oscA);
        float cB = std::cos(2.0f * kPi * oscB), sB = std::sin(2.0f * kPi * oscB);
        float iL, qL, iR, qR;
        hilb[0].process(l, iL, qL);
        hilb[1].process(r, iR, qR);
        l = wA * (iL * cA - qL * sA) + wB * (iL * cB - qL * sB);
        r = wA * (iR * cA - qR * sA) + wB * (iR * cB - qR * sB);
    }
};

// ---------------------------------------------------------------- presets
struct Preset {
    const char* name;
    const char* tier;
    float hpMaxHz;     // high-pass cutoff at 100%
    float hpQMax;      // high-pass resonance at 100%
    float verbMix;     // max reverb send level
    float verbSize;    // 0..1
    float delayMix;    // max delay level (0 = no delay)
    float delayFb;     // max feedback
    float noiseGain;   // max noise riser level (0 = off)
    float noiseMod;    // envelope modulation depth 0..1
    float shepardGain; // max Shepard tone level (0 = off)
    float shepardRate; // glide speed multiplier
    float phaserMix;   // max barber-pole phaser blend
    float satDb;       // max saturation drive
    float presenceDb;  // max presence lift
    float widthMax;    // max stereo width (1 = unchanged)
    float compAmt;     // bus compression amount 0..1
    float duckAt110;   // master duck depth between 100% and 110%
    float shiftMix;    // max barber-pole frequency-shifter blend
    float shiftHz;     // max upward shift at the top of each ramp
    float noiseLfo;    // noise LFO modulation depth 0..1
    float airDb;       // max high-shelf air lift
};

// Chain shapes follow the publicly documented behaviour of the reference:
// soft = reverb + HP to ~200 Hz (+delay), medium = full HP sweep,
// hard/extreme add noise modulation + continual riser (+delay).
inline const Preset kPresets[7] = {
    // name           tier       hpMax   hpQ  verb verbSz dlyMix dlyFb noise nMod  shep  shepR phas  satDb pres  width comp duck shiftMix shiftHz nLfo airDb
    {"Warm Up",       "Soft",     220.f, 0.9f, 0.50f, 0.55f, 0.00f, 0.00f, 0.00f, 0.0f,  0.00f, 0.7f, 0.15f,  4.f,  2.f, 1.15f, 0.3f, 0.35f, 0.00f,   0.f, 0.00f, 1.5f},
    {"Echo Drift",    "Soft",     220.f, 0.9f, 0.50f, 0.55f, 0.40f, 0.45f, 0.00f, 0.0f,  0.10f, 1.0f, 0.20f,  4.f,  2.f, 1.20f, 0.3f, 0.35f, 0.00f,   0.f, 0.00f, 1.5f},
    {"Halfway Up",    "Medium", 10000.f, 1.4f, 0.60f, 0.65f, 0.00f, 0.00f, 0.00f, 0.0f,  0.16f, 1.0f, 0.30f,  8.f,  3.f, 1.30f, 0.5f, 0.95f, 0.10f,  70.f, 0.00f, 2.5f},
    {"Spiral",        "Medium", 10000.f, 1.4f, 0.60f, 0.65f, 0.45f, 0.55f, 0.08f, 0.4f,  0.20f, 1.1f, 0.35f,  9.f,  3.f, 1.35f, 0.5f, 0.95f, 0.16f,  90.f, 0.30f, 2.5f},
    {"Tightrope",     "Hard",   15000.f, 2.0f, 0.65f, 0.72f, 0.00f, 0.00f, 0.22f, 0.6f,  0.20f, 1.3f, 0.45f, 11.f,  4.f, 1.45f, 0.7f, 1.00f, 0.50f, 120.f, 0.60f, 3.5f},
    {"Freefall",      "Hard",   15000.f, 2.0f, 0.65f, 0.72f, 0.50f, 0.62f, 0.28f, 0.6f,  0.24f, 1.4f, 0.50f, 12.f,  4.f, 1.50f, 0.7f, 1.00f, 0.55f, 140.f, 0.65f, 3.5f},
    {"Breaking Point","Extreme",17500.f, 2.6f, 0.75f, 0.82f, 0.55f, 0.70f, 0.42f, 0.85f, 0.30f, 1.8f, 0.60f, 14.f,  5.f, 1.60f, 0.9f, 1.00f, 0.70f, 180.f, 0.85f, 4.5f},
};
constexpr int kPresetCount = 7;
// Delay time in beats: Dotted 8th, 8th, Quarter, Dotted Quarter, 16th,
// 8th Triplet
inline const float kDelayFactors[6] = {0.75f, 0.5f, 1.0f, 1.5f, 0.25f, 1.0f / 3.0f};

// ---------------------------------------------------------------- engine
struct Derived {
    float hpG = 0.0f, hpK = 1.414f;
    float presence = 0.0f;   // 0..1 blend amount (scaled internally)
    float satDrive = 1.0f, satBlend = 0.0f, satMakeup = 1.0f;
    float phaserMix = 0.0f, phaserRate = 0.05f;
    float verbMix = 0.0f, verbSize = 0.5f;
    float delayMix = 0.0f, delayFb = 0.0f, delayHpHz = 100.0f;
    float noiseGain = 0.0f, noiseFc = 400.0f, noiseMod = 0.0f;
    float noiseLfoRate = 0.6f, noiseLfoDepth = 0.0f;
    float shiftMix = 0.0f, shiftHz = 0.0f, shiftPeriod = 8.0f;
    float riserHpHz = 50.0f;
    float lpG = 0.0f;          // Fall-mode low-pass coefficient
    float dirBlend = 0.0f;     // 0 = Rise, 1 = Fall
    float freezeAmt = 0.0f;
    float lowKeepAmt = 0.0f;
    float delayFactor = 0.75f; // delay time in beats
    float airAmt = 0.0f;
    float shepGain = 0.0f, shepPeriod = 12.0f;
    float width = 1.0f;
    float compAmt = 0.0f;
    float limiterAmt = 0.0f;
    float makeupGain = 1.0f; // applied before the ceiling
    float masterGain = 1.0f; // duck only, applied after the ceiling
};

class EndlessGrin {
public:
    void prepare(float sampleRate) {
        sr = sampleRate;
        hp1L.reset(); hp1R.reset(); hp2L.reset(); hp2R.reset();
        lp1L.reset(); lp1R.reset(); lp2L.reset(); lp2R.reset();
        presLpL = presLpR = 0.0f;
        satLpL = satLpR = 0.0f;
        reverb.prepare(sr);
        delay.prepare(sr);
        noise.prepare(sr);
        shepard.prepare(sr);
        phaser.prepare(sr);
        shifter.prepare(sr);
        riserHpL.reset(); riserHpR.reset();
        riserLpL.reset(); riserLpR.reset();
        lkLpL = lkLpR = 0.0f;
        airLpL = airLpR = 0.0f;
        compEnv = 0.0f;
        compGainDb = 0.0f;
        intensitySm.setTime(12.0f, sr);
        intensitySm.reset(intensityTarget);
        ctrlCounter = 0;
        wetFlushed = false;
        updateDerived(true);
    }
    void reset() { prepare(sr); }

    void setIntensity(float percent) { intensityTarget = clampf(percent, 0.0f, 110.0f); }
    float intensity() const { return intensityTarget; }
    void setPreset(int idx) { presetIdx = std::min(kPresetCount - 1, std::max(0, idx)); }
    int preset() const { return presetIdx; }
    void setOutputDb(float db) { outputDb = clampf(db, -24.0f, 12.0f); }
    float outputDbValue() const { return outputDb; }
    void setBpm(float bpmIn) { if (bpmIn > 20.0f && bpmIn < 400.0f) bpm = bpmIn; }
    float bpmValue() const { return bpm; }
    // Macro controls (community-requested fine-tuning on top of the knob)
    void setMix(float pct) { mixAmt = clampf(pct, 0.0f, 100.0f) * 0.01f; }
    float mix() const { return mixAmt * 100.0f; }
    void setSpace(float pct) { spaceAmt = clampf(pct, 0.0f, 100.0f) * 0.01f; }
    float space() const { return spaceAmt * 100.0f; }
    void setRiser(float pct) { riserAmt = clampf(pct, 0.0f, 100.0f) * 0.01f; }
    float riser() const { return riserAmt * 100.0f; }
    void setFilterAmt(float pct) { filterAmt = clampf(pct, 0.0f, 100.0f) * 0.01f; }
    float filterAmtValue() const { return filterAmt * 100.0f; }
    void setLowKeep(float pct) { lowKeepAmt = clampf(pct, 0.0f, 100.0f) * 0.01f; }
    float lowKeep() const { return lowKeepAmt * 100.0f; }
    void setLevelMatch(bool on) { levelMatch = on; }
    bool levelMatchValue() const { return levelMatch; }
    void setCurve(int idx) { curveIdx = std::min(2, std::max(0, idx)); }
    int curve() const { return curveIdx; }
    void setDelaySync(int idx) { delaySyncIdx = std::min(5, std::max(0, idx)); }
    int delaySync() const { return delaySyncIdx; }
    void setDirection(int idx) { directionIdx = (idx == 1) ? 1 : 0; }
    int direction() const { return directionIdx; }
    void setFreeze(bool on) { freeze = on; }
    bool freezeValue() const { return freeze; }

    void process(float* outL, float* outR, const float* inL, const float* inR, int frames) {
        for (int i = 0; i < frames; ++i) {
            float x = intensitySm.process(intensityTarget) / 100.0f; // 0..1.1
            if (++ctrlCounter >= 32) {
                ctrlCounter = 0;
                updateDerived(false);
                // when fully back at 0%, flush wet tails once so the next
                // build-up starts clean and the drop stays tight
                if (intensityTarget <= 0.0f && x < 0.001f && !wetFlushed) {
                    reverb.clear();
                    delay.clear();
                    phaser.reset();
                    shifter.reset();
                    wetFlushed = true;
                } else if (x >= 0.001f) {
                    wetFlushed = false;
                }
            }
            float pL, pR;
            processSample(inL[i], inR[i], pL, pR);
            // At 0% the effect must be bit-transparent: cross-fade the whole
            // chain in over the first 1.5% so the dry signal nulls exactly.
            // Mix scales the same blend (Mix 0 = dry at any Intensity).
            float wet = smoothstep(0.0f, 0.015f, x) * mixAmt;
            float og = dbToGain(outputDb);
            outL[i] = lerpf(inL[i], pL, wet) * og;
            outR[i] = lerpf(inR[i], pR, wet) * og;
        }
    }

private:
    float sr = 48000.0f;
    float intensityTarget = 0.0f;
    int presetIdx = 3; // Spiral
    float outputDb = 0.0f;
    float bpm = 150.0f;
    float mixAmt = 1.0f, spaceAmt = 1.0f, riserAmt = 1.0f, filterAmt = 1.0f;
    float lowKeepAmt = 0.0f;
    bool levelMatch = true;
    int curveIdx = 0;      // 0 Natural, 1 Linear, 2 Late
    int delaySyncIdx = 0;  // see kDelayFactors
    int directionIdx = 0;  // 0 Rise, 1 Fall
    bool freeze = false;
    float lkLpL = 0.0f, lkLpR = 0.0f; // Low Keep low-pass states

    OnePole intensitySm;
    int ctrlCounter = 0;
    bool wetFlushed = false;
    Derived d;      // current (smoothed at control rate)
    Derived dPrev;  // previous control block, for per-sample interpolation
    int interpPos = 0;
    float smHpLog = 0.0f, smDelayHpLog = 0.0f, smNoiseFcLog = 0.0f;

    Svf hp1L, hp1R, hp2L, hp2R;
    Svf lp1L, lp1R, lp2L, lp2R; // Fall-mode low-pass pair (own state)
    float presLpL = 0.0f, presLpR = 0.0f;
    float satLpL = 0.0f, satLpR = 0.0f;
    Reverb reverb;
    PingPongDelay delay;
    NoiseRiser noise;
    ShepardTone shepard;
    BarberPolePhaser phaser;
    BarberPoleShifter shifter;
    Svf riserHpL, riserHpR;
    Svf riserLpL, riserLpR;
    float airLpL = 0.0f, airLpR = 0.0f;
    float compEnv = 0.0f;
    float compGainDb = 0.0f;

    void updateDerived(bool snap) {
        dPrev = d;
        interpPos = 0;
        float x = clampf(intensitySm.z / 100.0f, 0.0f, 1.1f);
        float u = clampf(x, 0.0f, 1.0f);
        float over = clampf((x - 1.0f) / 0.1f, 0.0f, 1.0f);
        const Preset& p = kPresets[presetIdx];

        Derived t;
        // knob response curve: Natural front-loads (30-40% already thins
        // audibly, like the reference in breakdowns), Linear is 1:1,
        // Late keeps the first half gentle
        float us = (curveIdx == 1) ? u : (curveIdx == 2) ? std::pow(u, 1.5f) : std::pow(u, 0.72f);
        t.dirBlend = (directionIdx == 1) ? 1.0f : 0.0f;
        t.freezeAmt = freeze ? 1.0f : 0.0f;
        t.lowKeepAmt = lowKeepAmt * us;
        t.delayFactor = kDelayFactors[delaySyncIdx];
        // filter sweep depth is scaled by the Filter macro; Fall mode
        // sweeps a low-pass down instead (lpMin mirrors hpMax so soft
        // presets stay gentle)
        float hpT = us * filterAmt;
        float hpHz = expMap(15.0f, p.hpMaxHz, hpT);
        float lpMinHz = clampf(2.2e6f / p.hpMaxHz, 120.0f, 6000.0f);
        float lpHz = expMap(18000.0f, lpMinHz, hpT);
        float q = lerpf(0.707f, p.hpQMax, smoothstep(0.45f, 1.0f, us));
        t.hpG = std::tan(kPi * clampf(hpHz, 10.0f, sr * 0.45f) / sr);
        t.lpG = std::tan(kPi * clampf(lpHz, 10.0f, sr * 0.45f) / sr);
        t.hpK = 1.0f / q;
        // presence lift + air shelf (EQ moves that ride the knob; muted
        // in Fall mode, where the top end is closing instead)
        float riseAmt = 1.0f - t.dirBlend;
        t.presence = (dbToGain(p.presenceDb * smoothstep(0.12f, 1.0f, us)) - 1.0f) * riseAmt;
        t.airAmt = (dbToGain(p.airDb * smoothstep(0.2f, 1.0f, us)) - 1.0f) * riseAmt;
        // saturation
        float satT = smoothstep(0.06f, 1.0f, us);
        t.satDrive = dbToGain(p.satDb * satT);
        t.satBlend = smoothstep(0.0f, 0.25f, satT);
        t.satMakeup = 1.0f + 0.35f * satT;
        // barber-pole phaser
        t.phaserMix = p.phaserMix * smoothstep(0.08f, 0.9f, us);
        t.phaserRate = lerpf(0.05f, 0.55f, us);
        // barber-pole frequency shifter (the continual riser)
        t.shiftMix = clampf(p.shiftMix * smoothstep(0.2f, 0.95f, us) * (1.0f + 0.2f * over) * riserAmt, 0.0f, 0.85f);
        t.shiftHz = p.shiftHz * (0.35f + 0.65f * us) * (1.0f - 2.0f * t.dirBlend);
        t.shiftPeriod = lerpf(11.0f, 4.5f, us);
        // reverb
        t.verbMix = clampf(p.verbMix * smoothstep(0.0f, 0.55f, us) * spaceAmt * 1.3f, 0.0f, 1.0f);
        t.verbSize = p.verbSize * (0.65f + 0.35f * us);
        // delay (dotted 8th, ping-pong)
        float dlyT = smoothstep(0.1f, 0.8f, us);
        t.delayMix = clampf(p.delayMix * dlyT * spaceAmt * 1.3f, 0.0f, 1.0f);
        t.delayFb = clampf(p.delayFb * dlyT * (0.7f + 0.3f * spaceAmt), 0.0f, 0.85f);
        t.delayHpHz = expMap(120.0f, 2500.0f, us);
        // noise riser + LFO noise modulation
        float nzT = smoothstep(0.18f, 1.0f, us);
        t.noiseGain = p.noiseGain * std::pow(nzT, 1.25f) * (1.0f + 0.35f * over) * riserAmt;
        // Fall mode sweeps the noise band downward instead
        t.noiseFc = std::exp(lerpf(std::log(expMap(350.0f, 8500.0f, nzT)),
                                   std::log(expMap(8500.0f, 350.0f, nzT)), t.dirBlend));
        t.noiseMod = p.noiseMod;
        t.noiseLfoRate = 0.6f + 2.4f * us;
        t.noiseLfoDepth = p.noiseLfo * smoothstep(0.3f, 1.0f, us);
        // the generated riser thins as the knob rises, like everything else
        t.riserHpHz = expMap(50.0f, 900.0f, us);
        // Shepard tone
        float shT = smoothstep(0.22f, 1.0f, us);
        t.shepGain = p.shepardGain * shT * (1.0f + 0.3f * over) * riserAmt;
        t.shepPeriod = lerpf(14.0f, 3.0f, shT) / p.shepardRate;
        // width / compression / limiter
        t.width = lerpf(1.0f, p.widthMax, smoothstep(0.0f, 1.0f, us));
        t.compAmt = p.compAmt * smoothstep(0.1f, 0.9f, us);
        t.limiterAmt = smoothstep(0.0f, 0.2f, us);
        // master: Level Match compensates the loudness the filter sweep
        // removes (deeper sweep = more makeup), then the 100-110% duck
        float hpDepth = clampf(std::log(std::max(15.0f, hpHz) / 100.0f) / std::log(40.0f), 0.0f, 1.0f);
        float lpDepth = clampf(std::log(18000.0f / std::max(120.0f, lpHz)) / std::log(40.0f), 0.0f, 1.0f);
        float sweepDepth = lerpf(hpDepth, lpDepth, t.dirBlend) * filterAmt;
        t.makeupGain = levelMatch ? dbToGain(3.4f * sweepDepth * us)
                                  : dbToGain(3.0f * u);
        float duck = 1.0f - p.duckAt110 * smoothstep(0.0f, 1.0f, over);
        t.masterGain = duck; // output trim is applied after the dry blend

        if (snap) {
            d = t;
            dPrev = t;
            smHpLog = std::log(hpHz);
            smDelayHpLog = std::log(t.delayHpHz);
            smNoiseFcLog = std::log(t.noiseFc);
            return;
        }
        // Control-rate smoothing (~25 ms) so preset switches morph instead
        // of clicking; frequencies are smoothed in the log domain.
        float a = 1.0f - std::exp(-32.0f / (0.025f * sr));
        auto sm = [a](float cur, float target) { return cur + a * (target - cur); };
        smHpLog = sm(smHpLog, std::log(hpHz));
        smDelayHpLog = sm(smDelayHpLog, std::log(t.delayHpHz));
        smNoiseFcLog = sm(smNoiseFcLog, std::log(t.noiseFc));
        d.hpG = std::tan(kPi * clampf(std::exp(smHpLog), 10.0f, sr * 0.45f) / sr);
        d.hpK = sm(d.hpK, t.hpK);
        d.presence = sm(d.presence, t.presence);
        d.satDrive = sm(d.satDrive, t.satDrive);
        d.satBlend = sm(d.satBlend, t.satBlend);
        d.satMakeup = sm(d.satMakeup, t.satMakeup);
        d.phaserMix = sm(d.phaserMix, t.phaserMix);
        d.phaserRate = sm(d.phaserRate, t.phaserRate);
        d.verbMix = sm(d.verbMix, t.verbMix);
        d.verbSize = sm(d.verbSize, t.verbSize);
        d.delayMix = sm(d.delayMix, t.delayMix);
        d.delayFb = sm(d.delayFb, t.delayFb);
        d.delayHpHz = std::exp(smDelayHpLog);
        d.noiseGain = sm(d.noiseGain, t.noiseGain);
        d.noiseFc = std::exp(smNoiseFcLog);
        d.noiseMod = sm(d.noiseMod, t.noiseMod);
        d.noiseLfoRate = sm(d.noiseLfoRate, t.noiseLfoRate);
        d.noiseLfoDepth = sm(d.noiseLfoDepth, t.noiseLfoDepth);
        d.shiftMix = sm(d.shiftMix, t.shiftMix);
        d.shiftHz = sm(d.shiftHz, t.shiftHz);
        d.shiftPeriod = sm(d.shiftPeriod, t.shiftPeriod);
        d.riserHpHz = sm(d.riserHpHz, t.riserHpHz);
        d.airAmt = sm(d.airAmt, t.airAmt);
        d.lpG = sm(d.lpG, t.lpG);
        d.dirBlend = sm(d.dirBlend, t.dirBlend);
        d.freezeAmt = sm(d.freezeAmt, t.freezeAmt);
        d.lowKeepAmt = sm(d.lowKeepAmt, t.lowKeepAmt);
        d.delayFactor = sm(d.delayFactor, t.delayFactor);
        d.shepGain = sm(d.shepGain, t.shepGain);
        d.shepPeriod = sm(d.shepPeriod, t.shepPeriod);
        d.width = sm(d.width, t.width);
        d.compAmt = sm(d.compAmt, t.compAmt);
        d.limiterAmt = sm(d.limiterAmt, t.limiterAmt);
        d.makeupGain = sm(d.makeupGain, t.makeupGain);
        d.masterGain = sm(d.masterGain, t.masterGain);
    }

    float interp(float a, float b) const {
        float f = static_cast<float>(interpPos) / 32.0f;
        return a + (b - a) * f;
    }

    float saturate(float x, float& lpState, float drive, float blend, float makeup) {
        if (blend <= 0.0001f) return x;
        // 2x oversampled tanh: midpoint upsample, one-pole downsample
        float mid = 0.5f * (x + lpState);
        float y1 = std::tanh(mid * drive);
        float y2 = std::tanh(x * drive);
        float y = (y1 + y2) * 0.5f / std::max(1.0f, drive * 0.55f);
        lpState = x;
        float wet = y * makeup;
        return lerpf(x, wet, blend);
    }

    float softCeiling(float x) const {
        float ax = std::fabs(x);
        if (ax <= 0.85f) return x;
        float s = (x > 0.0f) ? 1.0f : -1.0f;
        return s * (0.85f + 0.14f * std::tanh((ax - 0.85f) / 0.14f));
    }

    void processSample(float inL, float inR, float& outL, float& outR) {
        ++interpPos;
        float hpG = interp(dPrev.hpG, d.hpG);
        float hpK = interp(dPrev.hpK, d.hpK);

        // 24 dB/oct sweep filter (two cascaded SVFs): high-pass in Rise
        // mode, low-pass in Fall mode, cross-faded for click-free switching
        float dirB = interp(dPrev.dirBlend, d.dirBlend);
        float lpG = interp(dPrev.lpG, d.lpG);
        float l = hp2L.hpOnly(hp1L.hpOnly(inL, hpG, hpK), hpG, hpK);
        float r = hp2R.hpOnly(hp1R.hpOnly(inR, hpG, hpK), hpG, hpK);
        if (dirB > 0.0001f) {
            float ll = lp2L.lpOnly(lp1L.lpOnly(inL, lpG, hpK), lpG, hpK);
            float lr = lp2R.lpOnly(lp1R.lpOnly(inR, lpG, hpK), lpG, hpK);
            l = lerpf(l, ll, dirB);
            r = lerpf(r, lr, dirB);
        }
        // Low Keep: a parallel low-passed slice of the dry input so the
        // kick thump survives while the top thins out
        float lkAmt = interp(dPrev.lowKeepAmt, d.lowKeepAmt);
        float lkL = 0.0f, lkR = 0.0f;
        if (lkAmt > 0.0001f) {
            float c = 1.0f - std::exp(-2.0f * kPi * 110.0f / sr);
            lkLpL += c * (inL - lkLpL);
            lkLpR += c * (inR - lkLpR);
            lkL = lkLpL * lkAmt * 0.9f;
            lkR = lkLpR * lkAmt * 0.9f;
        } else {
            lkLpL = inL; lkLpR = inR;
        }

        // presence lift: blend in the high-frequency residue
        float pres = interp(dPrev.presence, d.presence);
        if (pres > 0.0001f) {
            float c = 1.0f - std::exp(-2.0f * kPi * 3200.0f / sr);
            presLpL += c * (l - presLpL);
            presLpR += c * (r - presLpR);
            l += pres * (l - presLpL);
            r += pres * (r - presLpR);
        } else {
            presLpL = l; presLpR = r;
        }
        // air shelf: gentle top-end lift that grows with Intensity
        float air = interp(dPrev.airAmt, d.airAmt);
        if (air > 0.0001f) {
            float c = 1.0f - std::exp(-2.0f * kPi * 7000.0f / sr);
            airLpL += c * (l - airLpL);
            airLpR += c * (r - airLpR);
            l += air * (l - airLpL);
            r += air * (r - airLpR);
        } else {
            airLpL = l; airLpR = r;
        }

        // saturation
        float satDrive = interp(dPrev.satDrive, d.satDrive);
        float satBlend = interp(dPrev.satBlend, d.satBlend);
        float satMakeup = interp(dPrev.satMakeup, d.satMakeup);
        l = saturate(l, satLpL, satDrive, satBlend, satMakeup);
        r = saturate(r, satLpR, satDrive, satBlend, satMakeup);

        // barber-pole phaser blend
        float phMix = interp(dPrev.phaserMix, d.phaserMix);
        if (phMix > 0.0001f) {
            float pl = l, pr = r;
            phaser.process(pl, pr, interp(dPrev.phaserRate, d.phaserRate), dirB);
            l = lerpf(l, pl, phMix);
            r = lerpf(r, pr, phMix);
        }

        // barber-pole frequency shifter: the signal itself keeps rising;
        // placed before the sends so echoes and reverb rise with it
        float shMix = interp(dPrev.shiftMix, d.shiftMix);
        if (shMix > 0.0001f) {
            float sl = l, srr = r;
            shifter.process(sl, srr, interp(dPrev.shiftHz, d.shiftHz),
                            interp(dPrev.shiftPeriod, d.shiftPeriod));
            l = lerpf(l, sl, shMix);
            r = lerpf(r, srr, shMix);
        }

        // sends: the Intensity curve gates the SEND, not the return, so at
        // 0% the reverb/delay stay empty (no stale low-end tail swells out
        // when the knob starts moving) and tails ring out naturally when
        // the knob comes back down.
        float freezeAmt = interp(dPrev.freezeAmt, d.freezeAmt);
        float verbMix = interp(dPrev.verbMix, d.verbMix);
        float verbSend = std::pow(verbMix, 0.7f);
        float vL = l * verbSend, vR = r * verbSend;
        reverb.process(vL, vR, interp(dPrev.verbSize, d.verbSize), freezeAmt);
        float delayMix = interp(dPrev.delayMix, d.delayMix) * (1.0f - freezeAmt);
        float delaySec = interp(dPrev.delayFactor, d.delayFactor) * 60.0f / bpm;
        float delayFb = lerpf(interp(dPrev.delayFb, d.delayFb), 0.97f, freezeAmt);
        float dL, dR;
        delay.process(l * delayMix, r * delayMix, delaySec, delayFb,
                      interp(dPrev.delayHpHz, d.delayHpHz), dL, dR);

        float nL, nR;
        noise.process(0.5f * (inL + inR), interp(dPrev.noiseFc, d.noiseFc),
                      interp(dPrev.noiseMod, d.noiseMod),
                      interp(dPrev.noiseLfoRate, d.noiseLfoRate),
                      interp(dPrev.noiseLfoDepth, d.noiseLfoDepth), nL, nR);
        float noiseGain = interp(dPrev.noiseGain, d.noiseGain);

        float sL, sR;
        shepard.process(interp(dPrev.shepPeriod, d.shepPeriod), sL, sR, (dirB > 0.5f) ? -1.0f : 1.0f);
        float shepGain = interp(dPrev.shepGain, d.shepGain);

        float riserG = std::tan(kPi * clampf(interp(dPrev.riserHpHz, d.riserHpHz), 20.0f, sr * 0.45f) / sr);
        float riserInL = nL * noiseGain + sL * shepGain;
        float riserInR = nR * noiseGain + sR * shepGain;
        float riserL = riserHpL.hpOnly(riserInL, riserG, 1.414f);
        float riserR = riserHpR.hpOnly(riserInR, riserG, 1.414f);
        if (dirB > 0.0001f) {
            float rlpG = std::tan(kPi * clampf(expMap(9000.0f, 700.0f, dirB), 20.0f, sr * 0.45f) / sr);
            riserL = lerpf(riserL, riserLpL.lpOnly(riserInL, rlpG, 1.414f), dirB);
            riserR = lerpf(riserR, riserLpR.lpOnly(riserInR, rlpG, 1.414f), dirB);
        }
        float mL = l + lkL + vL * 0.85f + dL + riserL;
        float mR = r + lkR + vR * 0.85f + dR + riserR;

        // stereo width (M/S)
        float width = interp(dPrev.width, d.width);
        if (width != 1.0f) {
            float mid = 0.5f * (mL + mR);
            float side = 0.5f * (mL - mR) * width;
            float comp = 1.0f / std::sqrt(0.5f * (1.0f + width * width) * 0.5f + 0.5f);
            mL = (mid + side) * comp;
            mR = (mid - side) * comp;
        }

        // bus compression (feed-forward, linked)
        float compAmt = interp(dPrev.compAmt, d.compAmt);
        if (compAmt > 0.0001f) {
            float peak = std::max(std::fabs(mL), std::fabs(mR));
            float coeff = (peak > compEnv) ? std::exp(-1.0f / (0.003f * sr))
                                           : std::exp(-1.0f / (0.120f * sr));
            compEnv = peak + coeff * (compEnv - peak);
            float envDb = 20.0f * std::log10(std::max(1e-6f, compEnv));
            float threshDb = -14.0f;
            float ratio = 1.0f + 3.0f * compAmt;
            float targetDb = 0.0f;
            if (envDb > threshDb) targetDb = (threshDb - envDb) * (1.0f - 1.0f / ratio);
            float gCoeff = (targetDb < compGainDb) ? std::exp(-1.0f / (0.005f * sr))
                                                    : std::exp(-1.0f / (0.150f * sr));
            compGainDb = targetDb + gCoeff * (compGainDb - targetDb);
            float g = dbToGain(compGainDb + 2.0f * compAmt);
            mL *= g;
            mR *= g;
        }

        // makeup, then soft ceiling, then the 100-110% duck
        float mk = interp(dPrev.makeupGain, d.makeupGain);
        mL *= mk;
        mR *= mk;
        float limAmt = interp(dPrev.limiterAmt, d.limiterAmt);
        if (limAmt > 0.0001f) {
            mL = lerpf(mL, softCeiling(mL), limAmt);
            mR = lerpf(mR, softCeiling(mR), limAmt);
        }
        float master = interp(dPrev.masterGain, d.masterGain);
        outL = mL * master;
        outR = mR * master;
    }
};

} // namespace egrin
