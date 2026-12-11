// CATAPULT memory-leak / allocation tests.
//
// Build A (leak check):  g++ -g -O1 -fsanitize=address,leak -std=c++17 \
//     -o /tmp/egrin_leak tools/leak_test.cpp && /tmp/egrin_leak
// Build B (alloc check): g++ -O2 -DALLOC_COUNT -std=c++17 \
//     -o /tmp/egrin_alloc tools/leak_test.cpp && /tmp/egrin_alloc
//
// Phase A: create/prepare/process/destroy the engine 300 times.
// Phase B: one engine, 10 minutes of audio with constant parameter
//          churn, sample-rate changes and resets; RSS must stay flat.
// Phase C (ALLOC_COUNT only): process() must allocate zero times.
#include "../src/endless_grin.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <vector>

#ifdef ALLOC_COUNT
#include <new>
#include <atomic>
static std::atomic<long> g_allocs{0};
void* operator new(std::size_t n) {
    g_allocs.fetch_add(1, std::memory_order_relaxed);
    void* p = std::malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
#endif

using namespace egrin;
static int failures = 0;
static void check(const char* name, bool ok, const char* detail) {
    std::printf("[%s] %-44s %s\n", ok ? "PASS" : "FAIL", name, detail);
    if (!ok) ++failures;
}
static long rssKb() {
    FILE* f = std::fopen("/proc/self/status", "r");
    if (!f) return -1;
    char line[256];
    long kb = -1;
    while (std::fgets(line, sizeof line, f)) {
        if (std::strncmp(line, "VmRSS:", 6) == 0) { kb = std::atol(line + 6); break; }
    }
    std::fclose(f);
    return kb;
}
static uint32_t g_rng = 0x1234567u;
static uint32_t rnd() { g_rng ^= g_rng << 13; g_rng ^= g_rng >> 17; g_rng ^= g_rng << 5; return g_rng; }

static void fillNoise(std::vector<float>& l, std::vector<float>& r, int64_t t0) {
    for (size_t i = 0; i < l.size(); ++i) {
        float v = 0.4f * std::sin(2.0f * kPi * 110.0f * (t0 + (int64_t)i) / 48000.0f)
                + 0.2f * std::sin(2.0f * kPi * 440.0f * (t0 + (int64_t)i) / 48000.0f);
        l[i] = v; r[i] = v * 0.9f;
    }
}
static void churnParams(EndlessGrin& e, int step) {
    e.setIntensity(static_cast<float>(rnd() % 111));
    e.setPreset(static_cast<int>(rnd() % kPresetCount));
    e.setMix(static_cast<float>(rnd() % 101));
    e.setSpace(static_cast<float>(rnd() % 101));
    e.setRiser(static_cast<float>(rnd() % 101));
    e.setFilterAmt(static_cast<float>(rnd() % 101));
    e.setLowKeep(static_cast<float>(rnd() % 101));
    e.setLevelMatch(rnd() % 2);
    e.setCurve(static_cast<int>(rnd() % 3));
    e.setDelaySync(static_cast<int>(rnd() % 6));
    e.setDirection(static_cast<int>(rnd() % 2));
    e.setFreeze(rnd() % 4 == 0);
    e.setOutputDb(static_cast<float>(static_cast<int>(rnd() % 37) - 24));
    e.setBpm(90.0f + static_cast<float>(rnd() % 90));
    if (step % 17 == 0) e.reset();
}

int main() {
    char buf[160];
    std::vector<float> inL(4096), inR(4096), outL(4096), outR(4096);

    // ---- Phase A: lifecycle churn ----
    long rss0 = rssKb();
    for (int iter = 0; iter < 300; ++iter) {
        auto* e = new EndlessGrin();
        e->prepare(48000.0f);
        churnParams(*e, iter);
        for (int b = 0; b < 6; ++b) {
            fillNoise(inL, inR, iter * 4096 + b * 4096);
            e->process(outL.data(), outR.data(), inL.data(), inR.data(), 4096);
        }
        delete e;
        if (iter == 20) rss0 = rssKb(); // after warmup (allocator arenas)
    }
    long rssA = rssKb();
    std::snprintf(buf, sizeof buf, "RSS after warmup %ld kB -> after 280 cycles %ld kB (delta %+ld kB)",
                  rss0, rssA, rssA - rss0);
    check("300x create/destroy: RSS flat", rssA - rss0 < 2048, buf);

    // ---- Phase B: 10 minutes with churn + sample-rate changes ----
    {
        EndlessGrin e;
        e.prepare(48000.0f);
        const float rates[3] = {44100.0f, 48000.0f, 96000.0f};
        long rssMin1 = -1, rssMax = 0;
        int64_t totalSamples = 0;
        const int64_t tenMin = 48000LL * 600;
        int minute = 0;
        int step = 0;
        while (totalSamples < tenMin) {
            // one minute of audio (at 48k-equivalent sample count)
            for (int b = 0; b < 703; ++b) { // ~60 s in 4096-sample blocks
                if (b % 12 == 0) churnParams(e, step++);
                fillNoise(inL, inR, totalSamples);
                e.process(outL.data(), outR.data(), inL.data(), inR.data(), 4096);
                totalSamples += 4096;
            }
            ++minute;
            long rss = rssKb();
            if (minute == 1) rssMin1 = rss;
            if (rss > rssMax) rssMax = rss;
            std::printf("  minute %d: RSS %ld kB\n", minute, rss);
            // sample-rate change + re-prepare each minute
            e.prepare(rates[minute % 3]);
        }
        long rssEnd = rssKb();
        std::snprintf(buf, sizeof buf, "minute1 %ld kB, peak %ld kB, end %ld kB (growth %+ld kB)",
                      rssMin1, rssMax, rssEnd, rssEnd - rssMin1);
        check("10 min churn: RSS flat", rssEnd - rssMin1 < 2048 && rssMax - rssMin1 < 4096, buf);
    }

#ifdef ALLOC_COUNT
    // ---- Phase C: process() must not allocate ----
    {
        EndlessGrin e;
        e.prepare(48000.0f);
        churnParams(e, 1);
        // warm up (first calls may touch lazy state)
        for (int b = 0; b < 24; ++b) {
            fillNoise(inL, inR, b * 4096);
            e.process(outL.data(), outR.data(), inL.data(), inR.data(), 4096);
        }
        long before = g_allocs.load();
        for (int b = 0; b < 703; ++b) { // 60 s
            if (b % 12 == 0) churnParams(e, b);
            fillNoise(inL, inR, b * 4096);
            e.process(outL.data(), outR.data(), inL.data(), inR.data(), 4096);
        }
        long delta = g_allocs.load() - before;
        std::snprintf(buf, sizeof buf, "allocations during 60 s of process+churn: %ld", delta);
        check("process() allocates zero times", delta == 0, buf);
    }
#endif

    std::printf(failures ? "\nLEAK TESTS FAILED (%d)\n" : "\nALL LEAK TESTS PASSED\n", failures);
    return failures ? 1 : 0;
}
