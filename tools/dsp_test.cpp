// CATAPULT DSP verification tests.
// Every claim is measured from rendered audio, not asserted from code shape.
#include "../src/endless_grin.h"
#include <chrono>
#include <cstdio>
#include <cmath>
#include <vector>

using namespace egrin;
static const float SR = 48000.0f;
static int failures = 0;

static void check(const char* name, bool ok, const char* detail) {
    std::printf("[%s] %-42s %s\n", ok ? "PASS" : "FAIL", name, detail);
    if (!ok) ++failures;
}

struct Render {
    std::vector<float> L, R;
};

// Render `seconds` of a generator function through the engine with a
// constant Intensity (settled for 0.5 s first so smoothers reach target).
template <typename Gen>
static Render renderConst(int preset, float intensityPct, double seconds, Gen gen,
                          float settleSec = 0.5f, float bpm = 150.0f) {
    EndlessGrin e;
    e.prepare(SR);
    e.setPreset(preset);
    e.setBpm(bpm);
    e.setIntensity(intensityPct);
    int settle = static_cast<int>(settleSec * SR);
    int n = static_cast<int>(seconds * SR);
    Render out;
    out.L.resize(n);
    out.R.resize(n);
    std::vector<float> inL(4096), inR(4096), oL(4096), oR(4096);
    int64_t t = 0;
    auto run = [&](int count, bool keep) {
        int done = 0;
        while (done < count) {
            int chunk = std::min(4096, count - done);
            for (int i = 0; i < chunk; ++i) gen(t + i, inL[i], inR[i]);
            e.process(oL.data(), oR.data(), inL.data(), inR.data(), chunk);
            if (keep) {
                for (int i = 0; i < chunk; ++i) {
                    out.L[done + i] = oL[i];
                    out.R[done + i] = oR[i];
                }
            }
            t += chunk;
            done += chunk;
        }
    };
    run(settle, false);
    run(n, true);
    return out;
}

static float rms(const std::vector<float>& v, int begin = 0, int end = -1) {
    if (end < 0) end = static_cast<int>(v.size());
    double acc = 0;
    for (int i = begin; i < end; ++i) acc += double(v[i]) * v[i];
    return static_cast<float>(std::sqrt(acc / std::max(1, end - begin)));
}
static float peak(const std::vector<float>& v) {
    float p = 0;
    for (float s : v) p = std::max(p, std::fabs(s));
    return p;
}
// Goertzel magnitude at freq, normalised so a full-scale sine reads ~1.
static float goertzel(const std::vector<float>& v, float freq, int begin, int end) {
    float w = 2.0f * kPi * freq / SR;
    float coeff = 2.0f * std::cos(w);
    float s1 = 0, s2 = 0;
    for (int i = begin; i < end; ++i) {
        float s0 = v[i] + coeff * s1 - s2;
        s2 = s1; s1 = s0;
    }
    float power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
    return 2.0f * std::sqrt(std::max(0.0f, power)) / (end - begin);
}
static float db(float ratio) { return 20.0f * std::log10(std::max(1e-9f, ratio)); }

static auto sineGen(float freq, float amp) {
    return [freq, amp](int64_t t, float& l, float& r) {
        float s = amp * std::sin(2.0f * kPi * freq * t / SR);
        l = s; r = s;
    };
}
static auto silenceGen() {
    return [](int64_t, float& l, float& r) { l = 0; r = 0; };
}

int main() {
    char buf[256];

    // 1. Bit-transparent at 0%
    {
        uint32_t rng = 42;
        auto gen = [&rng](int64_t t, float& l, float& r) {
            rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
            float n = static_cast<float>(static_cast<int32_t>(rng)) / 2147483648.0f;
            l = 0.4f * std::sin(2 * kPi * 220 * t / SR) + 0.2f * n;
            r = 0.3f * std::sin(2 * kPi * 330 * t / SR) - 0.15f * n;
        };
        EndlessGrin e; e.prepare(SR); e.setIntensity(0.0f); e.setPreset(6);
        int n = 48000;
        std::vector<float> inL(n), inR(n), oL(n), oR(n);
        for (int i = 0; i < n; ++i) gen(i, inL[i], inR[i]);
        e.process(oL.data(), oR.data(), inL.data(), inR.data(), n);
        float maxDiff = 0;
        for (int i = 0; i < n; ++i) {
            maxDiff = std::max(maxDiff, std::fabs(oL[i] - inL[i]));
            maxDiff = std::max(maxDiff, std::fabs(oR[i] - inR[i]));
        }
        std::snprintf(buf, sizeof buf, "max|out-in| = %.3g", maxDiff);
        check("0% is bit-transparent", maxDiff == 0.0f, buf);
    }

    // 2. Hard preset HP sweep removes 60 Hz, keeps 12 kHz
    {
        auto r60 = renderConst(2, 100.0f, 1.0, sineGen(60.0f, 0.5f));
        float g60 = goertzel(r60.L, 60.0f, 24000, 48000);
        std::snprintf(buf, sizeof buf, "60Hz gain = %.1f dB", db(g60 / 0.5f));
        check("Halfway Up @100%: 60Hz removed", db(g60 / 0.5f) < -35.0f, buf);
        auto r12k = renderConst(2, 100.0f, 1.0, sineGen(12000.0f, 0.5f));
        float g12 = goertzel(r12k.L, 12000.0f, 24000, 48000);
        std::snprintf(buf, sizeof buf, "12kHz gain = %.1f dB", db(g12 / 0.5f));
        check("Halfway Up @100%: 12kHz passes", db(g12 / 0.5f) > -6.0f, buf);
    }

    // 3. Soft preset HP stops near 200 Hz (400 Hz survives, 60 Hz thins)
    {
        auto r400 = renderConst(0, 100.0f, 1.0, sineGen(400.0f, 0.5f));
        float g400 = goertzel(r400.L, 400.0f, 24000, 48000);
        std::snprintf(buf, sizeof buf, "400Hz gain = %.1f dB", db(g400 / 0.5f));
        check("Fist @100%: 400Hz survives", db(g400 / 0.5f) > -4.0f, buf);
        auto r60 = renderConst(0, 100.0f, 1.0, sineGen(60.0f, 0.5f));
        float g60 = goertzel(r60.L, 60.0f, 24000, 48000);
        std::snprintf(buf, sizeof buf, "60Hz gain = %.1f dB", db(g60 / 0.5f));
        check("Fist @100%: 60Hz thinned >20dB", db(g60 / 0.5f) < -20.0f, buf);
    }

    // 4. HP cutoff rises monotonically with Intensity (measured at 500 Hz)
    {
        float prev = 1e9f;
        bool mono = true;
        for (float pct : {20.0f, 50.0f, 80.0f, 100.0f}) {
            auto r = renderConst(5, pct, 0.6, sineGen(500.0f, 0.5f));
            float g = goertzel(r.L, 500.0f, 14400, 28800);
            if (g > prev + 0.02f) mono = false;
            prev = g;
        }
        std::snprintf(buf, sizeof buf, "500Hz gain falls as Intensity rises");
        check("HP sweep is monotonic", mono, buf);
    }

    // 5. Noise riser: present from silence at 100%, grows with Intensity
    {
        auto r100 = renderConst(5, 100.0f, 1.5, silenceGen());
        auto r40 = renderConst(5, 40.0f, 1.5, silenceGen());
        float a = rms(r100.L, 24000, 72000), b = rms(r40.L, 24000, 72000);
        std::snprintf(buf, sizeof buf, "RMS @100%%=%.4f @40%%=%.4f", a, b);
        check("Noise riser present & rising", a > 0.01f && a > b * 1.8f, buf);
        // and it is bright: energy above 3 kHz dominates below 200 Hz
        float hi = goertzel(r100.L, 5000.0f, 24000, 72000);
        float lo = goertzel(r100.L, 100.0f, 24000, 72000);
        std::snprintf(buf, sizeof buf, "5kHz=%.4f 100Hz=%.4f", hi, lo);
        check("Noise riser is bright", hi > lo * 2.0f, buf);
    }

    // 6. Shepard tone: partials move (880 Hz band energy oscillates over
    // time; measured above the riser high-pass)
    {
        auto r = renderConst(4, 100.0f, 5.0, silenceGen());
        float vals[10];
        float mn = 1e9f, mx = 0;
        for (int w = 0; w < 10; ++w) {
            vals[w] = goertzel(r.L, 880.0f, w * 24000, w * 24000 + 24000);
            mn = std::min(mn, vals[w]); mx = std::max(mx, vals[w]);
        }
        std::snprintf(buf, sizeof buf, "880Hz band min=%.4f max=%.4f ratio=%.2f", mn, mx, mx / std::max(1e-6f, mn));
        check("Shepard partials glide", mx > 0.002f && mx > mn * 1.8f, buf);
    }

    // 7. 100-110% duck on Extreme
    {
        auto r100 = renderConst(6, 100.0f, 1.0, sineGen(1000.0f, 0.5f));
        auto r110 = renderConst(6, 110.0f, 1.0, sineGen(1000.0f, 0.5f));
        float a = rms(r100.L, 24000, 48000), b = rms(r110.L, 24000, 48000);
        std::snprintf(buf, sizeof buf, "RMS @100%%=%.4f @110%%=%.4f", a, b);
        check("Extreme ducks to silence @110%", b < a * 0.12f, buf);
    }

    // 7b. Hard presets also filter to silence at 110% (reference behaviour)
    {
        auto r100 = renderConst(4, 100.0f, 1.0, sineGen(1000.0f, 0.5f));
        auto r110 = renderConst(4, 110.0f, 1.0, sineGen(1000.0f, 0.5f));
        float a = rms(r100.L, 24000, 48000), b = rms(r110.L, 24000, 48000);
        std::snprintf(buf, sizeof buf, "RMS @100%%=%.4f @110%%=%.4f", a, b);
        check("Hard ducks to silence @110%", b < a * 0.12f, buf);
    }

    // 7c. Front-loaded curve: 40% already thins the low end audibly
    {
        auto r = renderConst(2, 40.0f, 1.0, sineGen(60.0f, 0.5f));
        float g60 = goertzel(r.L, 60.0f, 24000, 48000);
        std::snprintf(buf, sizeof buf, "60Hz gain @40%% = %.1f dB", db(g60 / 0.5f));
        check("40% already thins low end", db(g60 / 0.5f) < -8.0f, buf);
    }

    // 7d. Barber-pole frequency shifter: a 4 kHz tone (above the HP at
    // 65% on Tightrope) grows energy in the 4.06-4.24 kHz band from the
    // upward shift; Soft has no shifter and stays clean
    {
        auto band = [](const Render& r) {
            float e = 0.0f;
            for (float f = 4060.0f; f <= 4240.0f; f += 20.0f)
                e += goertzel(r.L, f, 48000, 240000);
            return e;
        };
        auto rHard = renderConst(4, 65.0f, 5.0, sineGen(4000.0f, 0.5f), 1.0f);
        auto rSoft = renderConst(0, 65.0f, 5.0, sineGen(4000.0f, 0.5f), 1.0f);
        float hard = band(rHard), soft = band(rSoft);
        float fund = goertzel(rHard.L, 4000.0f, 48000, 240000);
        std::snprintf(buf, sizeof buf, "4.06-4.24k band: Hard=%.4f Soft=%.4f fund=%.4f", hard, soft, fund);
        check("Frequency shifter raises partials", hard > soft * 3.0f && hard > fund * 0.05f && hard > 0.01f, buf);
    }

    // 7e. Macros: Mix 0 is dry, Filter 0 keeps the low end, Low Keep
    // brings the kick back, Space 0 kills the tail, Riser 0 silences
    // the generated riser
    {
        auto renderCfg = [](int preset, float inten, double sec, auto gen, auto cfg) {
            EndlessGrin e; e.prepare(SR); e.setPreset(preset); e.setIntensity(inten); cfg(e);
            int n = static_cast<int>(sec * SR);
            Render out; out.L.resize(n); out.R.resize(n);
            std::vector<float> iL(4096), iR(4096), oL(4096), oR(4096);
            int64_t t = 0; int done = 0;
            auto run = [&](int count, bool keep) {
                int d2 = 0;
                while (d2 < count) {
                    int c = std::min(4096, count - d2);
                    for (int i = 0; i < c; ++i) gen(t + i, iL[i], iR[i]);
                    e.process(oL.data(), oR.data(), iL.data(), iR.data(), c);
                    if (keep) for (int i = 0; i < c; ++i) { out.L[done+i]=oL[i]; out.R[done+i]=oR[i]; }
                    t += c; d2 += c; if (keep) done += c;
                }
            };
            run(24000, false); run(n, true);
            return out;
        };
        auto noCfg = [](EndlessGrin&) {};
        // Mix 0 -> dry
        auto rMix = renderCfg(6, 100.0f, 0.5, sineGen(440.0f, 0.5f), [](EndlessGrin& e){ e.setMix(0.0f); });
        float gMix = goertzel(rMix.L, 440.0f, 0, 24000);
        std::snprintf(buf, sizeof buf, "440Hz gain with Mix=0: %.1f dB", db(gMix / 0.5f));
        check("Mix 0 is dry", std::fabs(db(gMix / 0.5f)) < 0.5f, buf);
        // Filter 0 -> 60 Hz survives at 100%
        auto rF = renderCfg(2, 100.0f, 1.0, sineGen(60.0f, 0.5f), [](EndlessGrin& e){ e.setFilterAmt(0.0f); });
        float gF = goertzel(rF.L, 60.0f, 24000, 48000);
        std::snprintf(buf, sizeof buf, "60Hz gain Filter=0: %.1f dB", db(gF / 0.5f));
        check("Filter 0 keeps low end", db(gF / 0.5f) > -8.0f, buf);
        // Low Keep 100 -> kick returns
        auto rLK = renderCfg(2, 100.0f, 1.0, sineGen(60.0f, 0.5f), [](EndlessGrin& e){ e.setLowKeep(100.0f); });
        float gLK = goertzel(rLK.L, 60.0f, 24000, 48000);
        std::snprintf(buf, sizeof buf, "60Hz gain LowKeep=100: %.1f dB", db(gLK / 0.5f));
        check("Low Keep restores kick", db(gLK / 0.5f) > -12.0f, buf);
        // Space 0 -> no reverb tail after input stops
        auto burst = [](int64_t t, float& l, float& r) {
            float v = (t < 4800) ? 0.6f * std::sin(2.0f * kPi * 800.0f * t / SR) : 0.0f;
            l = v; r = v;
        };
        auto rSp = renderCfg(3, 60.0f, 1.5, burst, [](EndlessGrin& e){ e.setSpace(0.0f); e.setRiser(0.0f); });
        auto rSpOn = renderCfg(3, 60.0f, 1.5, burst, [](EndlessGrin& e){ e.setRiser(0.0f); });
        float tailOff = rms(rSp.L, 48000, 72000), tailOn = rms(rSpOn.L, 48000, 72000);
        std::snprintf(buf, sizeof buf, "tail Space=0: %.6f Space=100: %.6f", tailOff, tailOn);
        check("Space 0 kills tail", tailOn > tailOff * 3.0f + 1e-5f, buf);
        // Riser 0 -> silence in, silence out on Freefall
        auto rR = renderCfg(5, 100.0f, 1.0, silenceGen(), [](EndlessGrin& e){ e.setRiser(0.0f); });
        auto rRr = renderCfg(5, 100.0f, 1.0, silenceGen(), noCfg);
        float a = rms(rR.L, 24000, 48000), b = rms(rRr.L, 24000, 48000);
        std::snprintf(buf, sizeof buf, "silence RMS Riser=0: %.6f Riser=100: %.4f", a, b);
        check("Riser 0 silences riser", a < 0.002f && b > 0.05f, buf);
        // Level Match: broadband RMS at 80% stays within +-3.5 dB of 0%
        auto noiseGen = [](int64_t t, float& l, float& r) {
            uint32_t s = static_cast<uint32_t>(t * 2654435761u + 12345u);
            s ^= s << 13; s ^= s >> 17; s ^= s << 5;
            float v = static_cast<float>(static_cast<int32_t>(s)) * (0.4f / 2147483648.0f);
            l = v; r = v;
        };
        auto r0 = renderCfg(2, 0.0f, 1.0, noiseGen, noCfg);
        auto r80 = renderCfg(2, 80.0f, 1.0, noiseGen, noCfg);
        float ratioDb = db(rms(r80.L, 24000, 48000) / std::max(1e-6f, rms(r0.L, 24000, 48000)));
        std::snprintf(buf, sizeof buf, "broadband RMS 80%% vs 0%%: %.1f dB", ratioDb);
        check("Level Match holds loudness", std::fabs(ratioDb) < 3.5f, buf);
        // Delay Sync Quarter @150 BPM -> echo near 400 ms
        auto rQ = renderCfg(1, 80.0f, 1.0, burst, [](EndlessGrin& e){ e.setDelaySync(2); e.setSpace(100.0f); });
        float echoQ = rms(rQ.L, 19200, 28800); // 400-600 ms window
        std::snprintf(buf, sizeof buf, "echo RMS 400-600ms: %.5f", echoQ);
        check("Delay Sync Quarter echoes", echoQ > 0.002f, buf);
        // Freeze: tail sustains instead of decaying
        auto rFz = renderCfg(3, 60.0f, 4.0, burst, [](EndlessGrin& e){ e.setFreeze(true); e.setRiser(0.0f); });
        auto rNF = renderCfg(3, 60.0f, 4.0, burst, [](EndlessGrin& e){ e.setRiser(0.0f); });
        float lateFz = rms(rFz.L, 144000, 192000), lateNF = rms(rNF.L, 144000, 192000);
        std::snprintf(buf, sizeof buf, "tail 3-4s Freeze: %.6f NoFreeze: %.6f", lateFz, lateNF);
        check("Freeze holds tail", lateFz > lateNF * 2.0f + 1e-5f, buf);
        // Fall mode: 12 kHz closes down, 60 Hz passes
        auto rFallHi = renderCfg(2, 100.0f, 1.0, sineGen(12000.0f, 0.5f), [](EndlessGrin& e){ e.setDirection(1); });
        auto rFallLo = renderCfg(2, 100.0f, 1.0, sineGen(60.0f, 0.5f), [](EndlessGrin& e){ e.setDirection(1); });
        float gHi = goertzel(rFallHi.L, 12000.0f, 24000, 48000);
        float gLo = goertzel(rFallLo.L, 60.0f, 24000, 48000);
        std::snprintf(buf, sizeof buf, "Fall: 12kHz %.1f dB, 60Hz %.1f dB", db(gHi / 0.5f), db(gLo / 0.5f));
        check("Fall mode closes top", db(gHi / 0.5f) < -15.0f && db(gLo / 0.5f) > -8.0f, buf);
        // Curve Late: gentler at 40% than Natural
        auto rLate = renderCfg(2, 40.0f, 1.0, sineGen(200.0f, 0.5f), [](EndlessGrin& e){ e.setCurve(2); });
        auto rNat = renderCfg(2, 40.0f, 1.0, sineGen(200.0f, 0.5f), noCfg);
        float gLate = goertzel(rLate.L, 200.0f, 24000, 48000);
        float gNat = goertzel(rNat.L, 200.0f, 24000, 48000);
        std::snprintf(buf, sizeof buf, "200Hz @40%%: Late %.1f dB Natural %.1f dB", db(gLate / 0.5f), db(gNat / 0.5f));
        check("Curve Late is gentler early", db(gLate / 0.5f) > db(gNat / 0.5f) + 3.0f, buf);
    }

    // 8. Soft ceiling holds with hot input
    {
        auto r = renderConst(3, 60.0f, 1.0, sineGen(440.0f, 2.5f));
        float p = std::max(peak(r.L), peak(r.R));
        std::snprintf(buf, sizeof buf, "peak = %.3f (input amp 2.5)", p);
        check("Ceiling holds under hot input", p <= 1.0f, buf);
    }

    // 9. Delay: dotted-8th echo at 150 BPM lands near 300 ms
    {
        auto impulse = [](int64_t t, float& l, float& r) {
            float s = (t == 24000) ? 0.9f : 0.0f; // impulse at 0.5 s (after settle t counts from 0)
            l = s; r = s;
        };
        // settle phase consumes t<24000, so impulse lands at render t=0
        auto r = renderConst(1, 80.0f, 1.2, impulse);
        float echo = rms(r.L, static_cast<int>(0.28 * SR), static_cast<int>(0.36 * SR));
        float pre = rms(r.L, static_cast<int>(0.05 * SR), static_cast<int>(0.20 * SR));
        std::snprintf(buf, sizeof buf, "echo RMS=%.5f pre-echo RMS=%.5f", echo, pre);
        check("Ping-pong echo near 300ms", echo > 0.002f && echo > pre * 0.8f, buf);
    }

    // 10. Reverb tail exists at 60%, absent at 0%
    {
        auto impulse = [](int64_t t, float& l, float& r) {
            float s = (t == 24000) ? 0.9f : 0.0f;
            l = s; r = s;
        };
        auto r60 = renderConst(0, 60.0f, 1.2, impulse);
        auto r0 = renderConst(0, 0.0f, 1.2, impulse);
        float tail60 = rms(r60.L, static_cast<int>(0.4 * SR), static_cast<int>(0.8 * SR));
        float tail0 = rms(r0.L, static_cast<int>(0.4 * SR), static_cast<int>(0.8 * SR));
        std::snprintf(buf, sizeof buf, "tail RMS @60%%=%.6f @0%%=%.6f", tail60, tail0);
        check("Reverb tail present / dry at 0%", tail60 > 1e-4f && tail0 == 0.0f, buf);
    }

    // 11a. Robustness: 10 s loud noise @110% Extreme, preset switches, no NaN
    {
        EndlessGrin e; e.prepare(SR); e.setPreset(6); e.setIntensity(110.0f);
        uint32_t rng = 7;
        bool finite = true;
        std::vector<float> inL(1024), inR(1024), oL(1024), oR(1024);
        for (int block = 0; block < 470; ++block) {
            if (block == 150) e.setPreset(0);
            if (block == 300) e.setPreset(6);
            if (block == 400) e.setIntensity(0.0f);
            for (int i = 0; i < 1024; ++i) {
                rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
                inL[i] = static_cast<float>(static_cast<int32_t>(rng)) / 1073741824.0f;
                rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
                inR[i] = static_cast<float>(static_cast<int32_t>(rng)) / 1073741824.0f;
            }
            e.process(oL.data(), oR.data(), inL.data(), inR.data(), 1024);
            for (int i = 0; i < 1024; ++i)
                if (!std::isfinite(oL[i]) || !std::isfinite(oR[i])) finite = false;
        }
        std::snprintf(buf, sizeof buf, "finite=%d over 10 s of +-2.0 noise", (int)finite);
        check("No NaN under abuse", finite, buf);
    }

    // 11b. Click-free preset / Intensity jumps on a smooth signal
    {
        EndlessGrin e; e.prepare(SR); e.setPreset(0); e.setIntensity(50.0f);
        float maxDelta = 0, prevL = 0;
        std::vector<float> inL(1024), inR(1024), oL(1024), oR(1024);
        int64_t t = 0;
        for (int block = 0; block < 200; ++block) {
            if (block == 50) e.setPreset(2);
            if (block == 100) e.setIntensity(100.0f);
            if (block == 130) e.setPreset(0);
            if (block == 160) e.setIntensity(0.0f);
            for (int i = 0; i < 1024; ++i) {
                float s = 0.5f * std::sin(2.0f * kPi * 440.0f * (t + i) / SR);
                inL[i] = s; inR[i] = s;
            }
            e.process(oL.data(), oR.data(), inL.data(), inR.data(), 1024);
            for (int i = 0; i < 1024; ++i) {
                maxDelta = std::max(maxDelta, std::fabs(oL[i] - prevL));
                prevL = oL[i];
            }
            t += 1024;
        }
        std::snprintf(buf, sizeof buf, "max sample-to-sample delta = %.4f (dry sine: 0.029)", maxDelta);
        check("No clicks on preset/knob jumps", maxDelta < 0.15f, buf);
    }

    // 12. CPU cost (informational, must stay well under realtime)
    {
        EndlessGrin e; e.prepare(SR); e.setPreset(6); e.setIntensity(85.0f);
        std::vector<float> inL(4096, 0.3f), inR(4096, -0.2f), oL(4096), oR(4096);
        auto t0 = std::chrono::steady_clock::now();
        int blocks = static_cast<int>(SR * 10) / 4096;
        for (int b = 0; b < blocks; ++b) e.process(oL.data(), oR.data(), inL.data(), inR.data(), 4096);
        auto t1 = std::chrono::steady_clock::now();
        double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        std::snprintf(buf, sizeof buf, "10 s stereo in %.0f ms (%.2f%% of realtime)", ms, ms / 100.0);
        check("CPU well under realtime", ms < 2000.0, buf);
    }

    std::printf("\n%s (%d failures)\n", failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED", failures);
    return failures == 0 ? 0 : 1;
}
