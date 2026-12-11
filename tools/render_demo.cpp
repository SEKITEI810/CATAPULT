// Demo renderer: synthesises a 150 BPM hardstyle loop, then renders the
// classic Endless Smile move through every preset —
//   2 bars dry -> 4 bars Intensity ramp 0..110% -> snap to 0% (the drop)
//   -> 2 bars dry.
// Writes out/demo_dry.wav and out/demo_<preset>.wav.
#include "../src/endless_grin.h"
#include "wav.h"
#include <cstdio>
#include <cmath>
#include <vector>
#include <string>

using namespace egrin;
static const float SR = 48000.0f;
static const float BPM = 150.0f;
static const float SPB = 60.0f / BPM;          // seconds per beat
static const int BARS = 8;
static const int TOTAL = static_cast<int>(BARS * 4 * SPB * SR);

static float noteHz(int midi) { return 440.0f * std::exp2((midi - 69) / 12.0f); }

struct Voice {
    float phase = 0;
    float t = 1e9f; // seconds since trigger
    int midi = 0;
    float vel = 0;
    void trigger(int m, float v) { midi = m; vel = v; t = 0; phase = 0; }
};

static uint32_t rngState = 12345;
static float whiteNoise() {
    rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5;
    return static_cast<float>(static_cast<int32_t>(rngState)) / 2147483648.0f;
}

static void synthLoop(std::vector<float>& L, std::vector<float>& R) {
    L.assign(TOTAL, 0.0f);
    R.assign(TOTAL, 0.0f);
    Voice kick, bass;
    Voice lead[3];
    float kickPhase = 0, hatEnv = 0, hatHp = 0, snareEnv = 0;
    float bassLp = 0, leadLpL = 0, leadLpR = 0;
    // F# minor riff (8th notes), chord roots per bar: F#m F#m D E
    const int riff[8] = {66, 69, 73, 69, 66, 64, 66, 69}; // F#4 A4 C#5 A4 F#4 E4 F#4 A4
    const int roots[4] = {42, 42, 38, 40};                // F#2 F#2 D2 E2
    int lastStep = -1;
    for (int i = 0; i < TOTAL; ++i) {
        float tSec = i / SR;
        float beat = tSec / SPB;
        int bar = static_cast<int>(beat) / 4;
        int step16 = static_cast<int>(beat * 4.0f);
        if (step16 != lastStep) {
            lastStep = step16;
            int s16 = step16 % 16;
            int root = roots[bar % 4];
            if (s16 % 4 == 0) { kick.t = 0; kickPhase = 0; }        // four on the floor
            if (s16 % 4 == 2) bass.trigger(root + 12, 0.9f);          // offbeat bass
            if (s16 % 2 == 0) {                                       // 8th-note lead riff
                int idx = (s16 / 2) % 8;
                int transpose = (bar % 4 == 2) ? -4 : (bar % 4 == 3 ? -2 : 0);
                lead[0].trigger(riff[idx] + transpose, 0.55f);
                lead[1].trigger(riff[idx] + transpose + 12, 0.30f);
                lead[2].trigger(riff[idx] + transpose - 12, 0.35f);
            }
            if (s16 % 2 == 1) hatEnv = 0.5f;                          // offbeat hats
            if (s16 == 4 || s16 == 12) snareEnv = 0.6f;               // clap-ish snare
        }
        float dt = 1.0f / SR;
        // kick: pitch drop + driven tail (hardstyle tok)
        float kickOut = 0;
        if (kick.t < 0.45f) {
            float f = 46.0f + 130.0f * std::exp(-kick.t * 28.0f);
            kickPhase += f * dt;
            float env = std::exp(-kick.t * 9.0f);
            float click = (kick.t < 0.004f) ? (1.0f - kick.t / 0.004f) * 0.6f : 0.0f;
            kickOut = std::tanh(2.2f * std::sin(2 * kPi * kickPhase) * env) * 0.95f + click;
            kick.t += dt;
        }
        // offbeat bass: detuned saws through a lowpass
        float bassOut = 0;
        if (bass.t < 0.3f) {
            float f = noteHz(bass.midi);
            bass.phase += f * dt;
            float saw = 2.0f * (bass.phase - std::floor(bass.phase + 0.5f));
            float saw2 = 2.0f * (bass.phase * 1.004f - std::floor(bass.phase * 1.004f + 0.5f));
            float env = std::exp(-bass.t * 14.0f);
            bassLp += 0.12f * ((saw + saw2) * 0.5f - bassLp);
            bassOut = bassLp * env * bass.vel * 0.8f;
            bass.t += dt;
        }
        // lead: small supersaw stack per voice
        float leadL = 0, leadR = 0;
        for (int v = 0; v < 3; ++v) {
            if (lead[v].t >= 0.28f) continue;
            float f = noteHz(lead[v].midi);
            lead[v].phase += f * dt;
            float acc = 0;
            for (int dIdx = -2; dIdx <= 2; ++dIdx) {
                float ph = lead[v].phase * (1.0f + dIdx * 0.0018f);
                acc += 2.0f * (ph - std::floor(ph + 0.5f));
            }
            acc *= 0.2f;
            float env = std::exp(-lead[v].t * 10.0f) * std::min(1.0f, lead[v].t * 400.0f);
            float pan = (v == 1) ? 0.35f : (v == 2 ? -0.2f : 0.0f);
            leadL += acc * env * lead[v].vel * (1.0f - pan) * 0.5f;
            leadR += acc * env * lead[v].vel * (1.0f + pan) * 0.5f;
            lead[v].t += dt;
        }
        leadLpL += 0.35f * (leadL - leadLpL);
        leadLpR += 0.35f * (leadR - leadLpR);
        // hats + snare noise
        float n = whiteNoise();
        float hp = n - hatHp; hatHp = n;
        float hatOut = hp * hatEnv * 0.35f;
        hatEnv *= std::exp(-dt * 60.0f);
        float snareOut = (n * 0.7f + std::sin(2 * kPi * 190 * tSec) * 0.3f) * snareEnv * 0.5f;
        snareEnv *= std::exp(-dt * 25.0f);

        float mixL = kickOut + bassOut + leadLpL + hatOut + snareOut;
        float mixR = kickOut + bassOut + leadLpR + hatOut * 0.9f + snareOut;
        L[i] = std::tanh(mixL * 1.1f) * 0.85f;
        R[i] = std::tanh(mixR * 1.1f) * 0.85f;
    }
}

static float intensityAt(float tSec) {
    float bar = tSec / (4.0f * SPB);
    if (bar < 2.0f) return 0.0f;
    if (bar < 6.0f) return 110.0f * (bar - 2.0f) / 4.0f;
    return 0.0f; // the drop
}

static std::string slug(const char* name) {
    std::string s;
    for (const char* p = name; *p; ++p) {
        char c = *p;
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) s += c;
        else if (!s.empty() && s.back() != '_') s += '_';
    }
    while (!s.empty() && s.back() == '_') s.pop_back();
    return s;
}

int main() {
    std::vector<float> dryL, dryR;
    synthLoop(dryL, dryR);
    if (!writeWav16("out/demo_dry.wav", dryL, dryR, 48000)) {
        std::printf("cannot write out/demo_dry.wav (run from project root)\n");
        return 1;
    }
    std::printf("wrote out/demo_dry.wav\n");
    for (int p = 0; p < kPresetCount; ++p) {
        EndlessGrin e;
        e.prepare(SR);
        e.setPreset(p);
        e.setBpm(BPM);
        std::vector<float> oL(TOTAL), oR(TOTAL);
        const int chunk = 512;
        for (int i = 0; i < TOTAL; i += chunk) {
            int n = std::min(chunk, TOTAL - i);
            e.setIntensity(intensityAt(i / SR));
            e.process(oL.data() + i, oR.data() + i, dryL.data() + i, dryR.data() + i, n);
        }
        // safety peak normalise to -1 dBFS
        float pk = 0;
        for (int i = 0; i < TOTAL; ++i) pk = std::max(pk, std::max(std::fabs(oL[i]), std::fabs(oR[i])));
        float g = (pk > 0.0f) ? (0.89f / pk) : 1.0f;
        if (g < 1.0f) for (int i = 0; i < TOTAL; ++i) { oL[i] *= g; oR[i] *= g; }
        std::string path = "out/demo_" + slug(kPresets[p].name) + ".wav";
        if (!writeWav16(path.c_str(), oL, oR, 48000)) {
            std::printf("cannot write %s\n", path.c_str());
            return 1;
        }
        std::printf("wrote %s (peak %.3f, norm %.2f)\n", path.c_str(), pk, g);
    }
    return 0;
}
