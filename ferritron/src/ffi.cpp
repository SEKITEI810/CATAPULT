// C ABI over the C++ DSP core (src/endless_grin.h) for the Rust plugin shell.
#include "endless_grin.h"

#include <cstdint>

extern "C" {

void* eg_create() {
    try {
        return new egrin::EndlessGrin();
    } catch (...) {
        return nullptr;
    }
}

void eg_destroy(void* p) { delete static_cast<egrin::EndlessGrin*>(p); }

void eg_prepare(void* p, double sample_rate) {
    if (p) static_cast<egrin::EndlessGrin*>(p)->prepare(static_cast<float>(sample_rate));
}

void eg_reset(void* p) {
    if (p) static_cast<egrin::EndlessGrin*>(p)->reset();
}

void eg_set_params(void* p, double intensity, int32_t preset, double output_db, double bpm,
                   double mix, double space, double riser, double filter_amt, double low_keep,
                   int32_t level_match, int32_t curve, int32_t delay_sync, int32_t direction,
                   int32_t freeze) {
    if (!p) return;
    auto* e = static_cast<egrin::EndlessGrin*>(p);
    e->setIntensity(static_cast<float>(intensity));
    e->setPreset(preset);
    e->setOutputDb(static_cast<float>(output_db));
    e->setBpm(static_cast<float>(bpm));
    e->setMix(static_cast<float>(mix));
    e->setSpace(static_cast<float>(space));
    e->setRiser(static_cast<float>(riser));
    e->setFilterAmt(static_cast<float>(filter_amt));
    e->setLowKeep(static_cast<float>(low_keep));
    e->setLevelMatch(level_match != 0);
    e->setCurve(curve);
    e->setDelaySync(delay_sync);
    e->setDirection(direction);
    e->setFreeze(freeze != 0);
}

// In-place stereo processing (the engine reads each sample before writing it).
void eg_process(void* p, float* left, float* right, int32_t frames) {
    if (!p || !left || !right || frames <= 0) return;
    static_cast<egrin::EndlessGrin*>(p)->process(left, right, left, right, frames);
}

} // extern "C"
