// Minimal 16-bit PCM stereo WAV writer (tools/tests only).
#pragma once
#include <cstdint>
#include <cstdio>
#include <vector>
#include <algorithm>
#include <cmath>

inline bool writeWav16(const char* path, const std::vector<float>& L,
                       const std::vector<float>& R, int sampleRate) {
    FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    uint32_t frames = static_cast<uint32_t>(std::min(L.size(), R.size()));
    uint32_t dataBytes = frames * 2 * 2;
    auto w32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto w16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); w32(36 + dataBytes);
    std::fwrite("WAVE", 1, 4, f);
    std::fwrite("fmt ", 1, 4, f); w32(16); w16(1); w16(2);
    w32(static_cast<uint32_t>(sampleRate)); w32(static_cast<uint32_t>(sampleRate * 4));
    w16(4); w16(16);
    std::fwrite("data", 1, 4, f); w32(dataBytes);
    for (uint32_t i = 0; i < frames; ++i) {
        for (int ch = 0; ch < 2; ++ch) {
            float s = (ch == 0 ? L[i] : R[i]);
            s = std::max(-1.0f, std::min(1.0f, s));
            int16_t v = static_cast<int16_t>(std::lround(s * 32767.0f));
            std::fwrite(&v, 2, 1, f);
        }
    }
    std::fclose(f);
    return true;
}
