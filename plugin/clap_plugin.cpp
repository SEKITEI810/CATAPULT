// CATAPULT — CLAP wrapper (direct CLAP API, no JUCE).
// Stereo audio effect: Intensity (0–110%), Preset (7), Output trim, Bypass.
#include <clap/all.h>
#include "../src/endless_grin.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

// ------------------------------------------------------------- parameters
enum ParamId : clap_id {
    PID_BYPASS = 0,
    PID_INTENSITY = 1,
    PID_PRESET = 2,
    PID_OUTPUT = 3,
    PID_MIX = 4,
    PID_SPACE = 5,
    PID_RISER = 6,
    PID_FILTER = 7,
    PID_LOWKEEP = 8,
    PID_LEVELMATCH = 9,
    PID_CURVE = 10,
    PID_DELAYSYNC = 11,
    PID_DIRECTION = 12,
    PID_FREEZE = 13,
    PID_COUNT = 14,
};

struct ParamDef {
    clap_id id;
    const char* name;
    double min, max, def;
    uint32_t flags;
};
const ParamDef kParamDefs[PID_COUNT] = {
    {PID_BYPASS, "Bypass", 0.0, 1.0, 0.0,
     CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_BYPASS | CLAP_PARAM_IS_AUTOMATABLE},
    {PID_INTENSITY, "Intensity", 0.0, 110.0, 0.0, CLAP_PARAM_IS_AUTOMATABLE},
    {PID_PRESET, "Preset", 0.0, 6.0, 3.0, CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_AUTOMATABLE},
    {PID_OUTPUT, "Output", -24.0, 12.0, 0.0, CLAP_PARAM_IS_AUTOMATABLE},
    {PID_MIX, "Mix", 0.0, 100.0, 100.0, CLAP_PARAM_IS_AUTOMATABLE},
    {PID_SPACE, "Space", 0.0, 100.0, 100.0, CLAP_PARAM_IS_AUTOMATABLE},
    {PID_RISER, "Riser", 0.0, 100.0, 100.0, CLAP_PARAM_IS_AUTOMATABLE},
    {PID_FILTER, "Filter", 0.0, 100.0, 100.0, CLAP_PARAM_IS_AUTOMATABLE},
    {PID_LOWKEEP, "Low Keep", 0.0, 100.0, 0.0, CLAP_PARAM_IS_AUTOMATABLE},
    {PID_LEVELMATCH, "Level Match", 0.0, 1.0, 1.0, CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_AUTOMATABLE},
    {PID_CURVE, "Curve", 0.0, 2.0, 0.0, CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_AUTOMATABLE},
    {PID_DELAYSYNC, "Delay Sync", 0.0, 5.0, 0.0, CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_AUTOMATABLE},
    {PID_DIRECTION, "Direction", 0.0, 1.0, 0.0, CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_AUTOMATABLE},
    {PID_FREEZE, "Freeze", 0.0, 1.0, 0.0, CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_AUTOMATABLE},
};
const char* kCurveNames[3] = {"Natural", "Linear", "Late"};
const char* kSyncNames[6] = {"Dotted 8th", "8th", "Quarter", "Dotted Quarter", "16th", "8th Triplet"};

struct Plugin {
    clap_plugin_t header{};
    const clap_host_t* host = nullptr;
    egrin::EndlessGrin engine;
    float sr = 48000.0f;
    bool active = false;
    // Parameter values live in atomics: the GUI thread writes them, the
    // audio thread applies them and echoes GUI-originated changes to the
    // host as param events so automation recording works.
    std::atomic<double> values[PID_COUNT];
    std::atomic<bool> guiDirty[PID_COUNT];
    Plugin() {
        for (int i = 0; i < static_cast<int>(PID_COUNT); ++i) {
            values[i].store(kParamDefs[i].def);
            guiDirty[i].store(false);
        }
    }
    double readParam(clap_id id) const {
        return id < PID_COUNT ? values[id].load() : 0.0;
    }
    void applyToEngine(clap_id id, double v) {
        switch (id) {
            case PID_INTENSITY: engine.setIntensity(static_cast<float>(v)); break;
            case PID_PRESET: engine.setPreset(static_cast<int>(std::lround(v))); break;
            case PID_OUTPUT: engine.setOutputDb(static_cast<float>(v)); break;
            case PID_MIX: engine.setMix(static_cast<float>(v)); break;
            case PID_SPACE: engine.setSpace(static_cast<float>(v)); break;
            case PID_RISER: engine.setRiser(static_cast<float>(v)); break;
            case PID_FILTER: engine.setFilterAmt(static_cast<float>(v)); break;
            case PID_LOWKEEP: engine.setLowKeep(static_cast<float>(v)); break;
            case PID_LEVELMATCH: engine.setLevelMatch(v > 0.5); break;
            case PID_CURVE: engine.setCurve(static_cast<int>(std::lround(v))); break;
            case PID_DELAYSYNC: engine.setDelaySync(static_cast<int>(std::lround(v))); break;
            case PID_DIRECTION: engine.setDirection(static_cast<int>(std::lround(v))); break;
            case PID_FREEZE: engine.setFreeze(v > 0.5); break;
            default: break;
        }
    }
    // from host event (audio thread)
    void hostSetParam(clap_id id, double v) {
        if (id >= PID_COUNT) return;
        const ParamDef& d = kParamDefs[id];
        v = std::max(d.min, std::min(d.max, v));
        if (d.flags & CLAP_PARAM_IS_STEPPED) v = std::lround(v);
        values[id].store(v);
        applyToEngine(id, v);
    }
    // from GUI thread
    void guiSetParam(clap_id id, double v) {
        if (id >= PID_COUNT) return;
        const ParamDef& d = kParamDefs[id];
        v = std::max(d.min, std::min(d.max, v));
        if (d.flags & CLAP_PARAM_IS_STEPPED) v = std::lround(v);
        values[id].store(v);
        guiDirty[id].store(true);
    }
    void handleEvent(const clap_event_header_t* ev) {
        if (ev->space_id != CLAP_CORE_EVENT_SPACE_ID) return;
        switch (ev->type) {
            case CLAP_EVENT_PARAM_VALUE: {
                auto* e = reinterpret_cast<const clap_event_param_value_t*>(ev);
                hostSetParam(e->param_id, e->value);
                break;
            }
            case CLAP_EVENT_TRANSPORT: {
                auto* e = reinterpret_cast<const clap_event_transport_t*>(ev);
                if (e->flags & CLAP_TRANSPORT_HAS_TEMPO)
                    engine.setBpm(static_cast<float>(e->tempo));
                break;
            }
            default: break;
        }
    }
};

Plugin* fromHeader(const clap_plugin_t* p) {
    return reinterpret_cast<Plugin*>(p->plugin_data);
}

// ------------------------------------------------------------- lifecycle
bool pluginInit(const clap_plugin_t* plugin) {
    auto* pl = fromHeader(plugin);
    for (int i = 0; i < static_cast<int>(PID_COUNT); ++i) pl->applyToEngine(i, pl->readParam(i));
    return true;
}
void pluginDestroy(const clap_plugin_t* plugin) { delete fromHeader(plugin); }
bool pluginActivate(const clap_plugin_t* plugin, double sampleRate, uint32_t, uint32_t) {
    auto* pl = fromHeader(plugin);
    pl->sr = static_cast<float>(sampleRate);
    pl->engine.prepare(pl->sr);
    for (int i = 0; i < static_cast<int>(PID_COUNT); ++i) pl->applyToEngine(i, pl->readParam(i));
    pl->active = true;
    return true;
}
void pluginDeactivate(const clap_plugin_t* plugin) { fromHeader(plugin)->active = false; }
bool pluginStartProcessing(const clap_plugin_t*) { return true; }
void pluginStopProcessing(const clap_plugin_t*) {}
void pluginReset(const clap_plugin_t* plugin) {
    auto* pl = fromHeader(plugin);
    pl->engine.prepare(pl->sr);
    for (int i = 0; i < static_cast<int>(PID_COUNT); ++i) pl->applyToEngine(i, pl->readParam(i));
}
void pluginOnMainThread(const clap_plugin_t*) {}

clap_process_status pluginProcess(const clap_plugin_t* plugin, const clap_process_t* proc) {
    auto* pl = fromHeader(plugin);
    if (proc->audio_inputs_count < 1 || proc->audio_outputs_count < 1 ||
        !proc->audio_inputs[0].data32[0] || !proc->audio_outputs[0].data32[0])
        return CLAP_PROCESS_ERROR;
    const float* inL = proc->audio_inputs[0].data32[0];
    const float* inR = proc->audio_inputs[0].data32[1];
    float* outL = proc->audio_outputs[0].data32[0];
    float* outR = proc->audio_outputs[0].data32[1];
    const uint32_t frames = proc->frames_count;

    // echo GUI-originated changes to the host (automation recording)
    for (int i = 0; i < static_cast<int>(PID_COUNT); ++i) {
        if (pl->guiDirty[i].exchange(false)) {
            double v = pl->readParam(i);
            pl->applyToEngine(i, v);
            clap_event_param_value_t ev{};
            ev.header.size = sizeof(ev);
            ev.header.time = 0;
            ev.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
            ev.header.type = CLAP_EVENT_PARAM_VALUE;
            ev.header.flags = CLAP_EVENT_IS_LIVE;
            ev.param_id = static_cast<clap_id>(i);
            ev.cookie = nullptr;
            ev.note_id = -1;
            ev.port_index = -1;
            ev.channel = -1;
            ev.key = -1;
            ev.value = v;
            proc->out_events->try_push(proc->out_events, &ev.header);
        }
    }

    const uint32_t evCount = proc->in_events->size(proc->in_events);
    uint32_t evIdx = 0;
    uint32_t frame = 0;
    while (frame < frames) {
        while (evIdx < evCount) {
            const clap_event_header_t* ev = proc->in_events->get(proc->in_events, evIdx);
            if (!ev || ev->time > frame) break;
            pl->handleEvent(ev);
            ++evIdx;
        }
        uint32_t next = frames;
        if (evIdx < evCount) {
            const clap_event_header_t* ev = proc->in_events->get(proc->in_events, evIdx);
            if (ev) next = ev->time;
        }
        uint32_t segEnd = std::min(next, frames);
        if (segEnd <= frame) segEnd = std::min(frame + 1, frames);
        if (pl->readParam(PID_BYPASS) > 0.5) {
            if (outL != inL) std::memcpy(outL + frame, inL + frame, (segEnd - frame) * sizeof(float));
            if (outR != inR) std::memcpy(outR + frame, inR + frame, (segEnd - frame) * sizeof(float));
        } else {
            pl->engine.process(outL + frame, outR + frame, inL + frame, inR + frame,
                               static_cast<int>(segEnd - frame));
        }
        frame = segEnd;
    }
    return CLAP_PROCESS_CONTINUE;
}

// ------------------------------------------------------------- extensions
uint32_t audioPortsCount(const clap_plugin_t*, bool) { return 1; }
bool audioPortsInfo(const clap_plugin_t*, uint32_t index, bool isInput, clap_audio_port_info_t* info) {
    if (index > 0) return false;
    info->id = 0;
    std::snprintf(info->name, sizeof(info->name), isInput ? "Main In" : "Main Out");
    info->channel_count = 2;
    info->flags = CLAP_AUDIO_PORT_IS_MAIN;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = 0; // in-place processing supported
    return true;
}
const clap_plugin_audio_ports_t kAudioPorts = {audioPortsCount, audioPortsInfo};

uint32_t paramsCount(const clap_plugin_t*) { return PID_COUNT; }
bool paramsInfo(const clap_plugin_t*, uint32_t index, clap_param_info_t* info) {
    if (index >= PID_COUNT) return false;
    const ParamDef& d = kParamDefs[index];
    info->id = d.id;
    std::snprintf(info->name, sizeof(info->name), "%s", d.name);
    std::snprintf(info->module, sizeof(info->module), "CATAPULT");
    info->min_value = d.min;
    info->max_value = d.max;
    info->default_value = d.def;
    info->flags = d.flags;
    info->cookie = nullptr;
    return true;
}
bool paramsGetValue(const clap_plugin_t* plugin, clap_id id, double* out) {
    if (id >= PID_COUNT) return false;
    *out = fromHeader(plugin)->readParam(id);
    return true;
}
bool paramsValueToText(const clap_plugin_t*, clap_id id, double value, char* out, uint32_t size) {
    if (id == PID_PRESET) {
        int iv = static_cast<int>(std::lround(value));
        if (iv >= 0 && iv < egrin::kPresetCount) {
            std::snprintf(out, size, "%s", egrin::kPresets[iv].name);
            return true;
        }
    } else if (id == PID_INTENSITY) {
        std::snprintf(out, size, "%.1f%%", value);
        return true;
    } else if (id == PID_OUTPUT) {
        std::snprintf(out, size, "%.1f dB", value);
        return true;
    } else if (id == PID_BYPASS || id == PID_LEVELMATCH || id == PID_FREEZE) {
        std::snprintf(out, size, "%s", value > 0.5 ? "On" : "Off");
        return true;
    } else if (id == PID_CURVE) {
        int iv = static_cast<int>(std::lround(value));
        std::snprintf(out, size, "%s", (iv >= 0 && iv < 3) ? kCurveNames[iv] : "?");
        return true;
    } else if (id == PID_DELAYSYNC) {
        int iv = static_cast<int>(std::lround(value));
        std::snprintf(out, size, "%s", (iv >= 0 && iv < 6) ? kSyncNames[iv] : "?");
        return true;
    } else if (id == PID_DIRECTION) {
        std::snprintf(out, size, "%s", value > 0.5 ? "Fall" : "Rise");
        return true;
    } else if (id >= PID_MIX && id <= PID_LOWKEEP) {
        std::snprintf(out, size, "%.0f%%", value);
        return true;
    }
    std::snprintf(out, size, "%.3f", value);
    return true;
}
bool paramsTextToValue(const clap_plugin_t*, clap_id id, const char* txt, double* out) {
    if (id == PID_PRESET) {
        for (int i = 0; i < egrin::kPresetCount; ++i) {
            if (std::strcmp(txt, egrin::kPresets[i].name) == 0) { *out = i; return true; }
        }
    }
    if (id == PID_CURVE) {
        for (int i = 0; i < 3; ++i)
            if (std::strcmp(txt, kCurveNames[i]) == 0) { *out = i; return true; }
    }
    if (id == PID_DELAYSYNC) {
        for (int i = 0; i < 6; ++i)
            if (std::strcmp(txt, kSyncNames[i]) == 0) { *out = i; return true; }
    }
    if (id == PID_DIRECTION) {
        if (std::strcmp(txt, "Rise") == 0) { *out = 0; return true; }
        if (std::strcmp(txt, "Fall") == 0) { *out = 1; return true; }
    }
    if (id == PID_LEVELMATCH || id == PID_FREEZE || id == PID_BYPASS) {
        if (std::strcmp(txt, "On") == 0) { *out = 1; return true; }
        if (std::strcmp(txt, "Off") == 0) { *out = 0; return true; }
    }
    char* end = nullptr;
    double v = std::strtod(txt, &end);
    if (end == txt) return false;
    *out = v;
    return true;
}
void paramsFlush(const clap_plugin_t* plugin, const clap_input_events_t* in,
                 const clap_output_events_t* out) {
    auto* pl = fromHeader(plugin);
    uint32_t n = in->size(in);
    for (uint32_t i = 0; i < n; ++i) pl->handleEvent(in->get(in, i));
    for (int i = 0; i < static_cast<int>(PID_COUNT); ++i) {
        if (pl->guiDirty[i].exchange(false)) {
            double v = pl->readParam(i);
            pl->applyToEngine(i, v);
            clap_event_param_value_t ev{};
            ev.header.size = sizeof(ev);
            ev.header.time = 0;
            ev.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
            ev.header.type = CLAP_EVENT_PARAM_VALUE;
            ev.header.flags = CLAP_EVENT_IS_LIVE;
            ev.param_id = static_cast<clap_id>(i);
            ev.note_id = -1; ev.port_index = -1; ev.channel = -1; ev.key = -1;
            ev.value = v;
            out->try_push(out, &ev.header);
        }
    }
}
const clap_plugin_params_t kParams = {paramsCount, paramsInfo, paramsGetValue,
                                      paramsValueToText, paramsTextToValue, paramsFlush};

bool stateSave(const clap_plugin_t* plugin, const clap_ostream_t* stream) {
    auto* pl = fromHeader(plugin);
    auto writeAll = [&](const void* data, size_t len) {
        const uint8_t* bytes = static_cast<const uint8_t*>(data);
        while (len > 0) {
            int64_t w = stream->write(stream, bytes, len);
            if (w <= 0) return false;
            bytes += w;
            len -= static_cast<size_t>(w);
        }
        return true;
    };
    uint32_t magic = 0x31474E45u; // "ENG1"
    uint32_t version = 2;
    uint32_t count = PID_COUNT;
    if (!writeAll(&magic, 4) || !writeAll(&version, 4) || !writeAll(&count, 4)) return false;
    for (int i = 0; i < static_cast<int>(PID_COUNT); ++i) {
        uint32_t id = static_cast<uint32_t>(i);
        double v = pl->readParam(i);
        if (!writeAll(&id, 4) || !writeAll(&v, 8)) return false;
    }
    return true;
}
bool stateLoad(const clap_plugin_t* plugin, const clap_istream_t* stream) {
    auto* pl = fromHeader(plugin);
    uint8_t buf[4096];
    size_t total = 0;
    while (total < sizeof(buf)) {
        int64_t r = stream->read(stream, buf + total, sizeof(buf) - total);
        if (r < 0) return false;
        if (r == 0) break;
        total += static_cast<size_t>(r);
    }
    if (total < 12) return false;
    const uint8_t* cur = buf;
    auto rd32 = [&]() { uint32_t v; std::memcpy(&v, cur, 4); cur += 4; return v; };
    if (rd32() != 0x31474E45u) return false;
    rd32(); // version
    uint32_t count = rd32();
    for (uint32_t i = 0; i < count; ++i) {
        if (static_cast<size_t>(cur - buf) + 12 > total) return false;
        uint32_t id = rd32();
        double v;
        std::memcpy(&v, cur, 8);
        cur += 8;
        if (id < PID_COUNT) {
            pl->values[id].store(v);
            pl->applyToEngine(id, v);
        }
    }
    return true;
}
const clap_plugin_state_t kState = {stateSave, stateLoad};

uint32_t pluginTail(const clap_plugin_t* plugin) {
    auto* pl = fromHeader(plugin);
    // reverb/delay tails: report ~4 s while the effect is engaged
    return pl->readParam(PID_INTENSITY) > 0.01
               ? static_cast<uint32_t>(pl->sr * 4.0f)
               : 0;
}
const clap_plugin_tail_t kTail = {pluginTail};

uint32_t latencyGet(const clap_plugin_t*) { return 0; }
const clap_plugin_latency_t kLatency = {latencyGet};

const void* pluginGetExtension(const clap_plugin_t*, const char* id);

const char* const kFeatures[] = {
    CLAP_PLUGIN_FEATURE_AUDIO_EFFECT,
    CLAP_PLUGIN_FEATURE_STEREO,
    "build-up", "riser", "reverb", "delay", "saturation",
    nullptr,
};

const clap_plugin_descriptor_t kDescriptor = {
    CLAP_VERSION_INIT,
    "dev.sekitei.catapult",
    "CATAPULT",
    "SEKITEI810",
    "",
    "",
    "",
    "1.0.0",
    "One-knob build-up effect: Intensity 0-110%, seven presets (Soft to Extreme)",
    kFeatures,
};

const clap_plugin_t* factoryCreatePlugin(const clap_plugin_factory_t*, const clap_host_t* host,
                                         const char* pluginId) {
    if (!clap_version_is_compatible(host->clap_version)) return nullptr;
    if (std::strcmp(pluginId, kDescriptor.id) != 0) return nullptr;
    auto* pl = new Plugin();
    pl->header.desc = &kDescriptor;
    pl->header.plugin_data = pl;
    pl->header.init = pluginInit;
    pl->header.destroy = pluginDestroy;
    pl->header.activate = pluginActivate;
    pl->header.deactivate = pluginDeactivate;
    pl->header.start_processing = pluginStartProcessing;
    pl->header.stop_processing = pluginStopProcessing;
    pl->header.reset = pluginReset;
    pl->header.process = pluginProcess;
    pl->header.get_extension = pluginGetExtension;
    pl->header.on_main_thread = pluginOnMainThread;
    pl->host = host;
    return &pl->header;
}
uint32_t factoryPluginCount(const clap_plugin_factory_t*) { return 1; }
const clap_plugin_descriptor_t* factoryPluginDescriptor(const clap_plugin_factory_t*, uint32_t index) {
    return index == 0 ? &kDescriptor : nullptr;
}
const clap_plugin_factory_t kFactory = {factoryPluginCount, factoryPluginDescriptor, factoryCreatePlugin};

const void* entryGetFactory(const char* factoryId) {
    if (std::strcmp(factoryId, CLAP_PLUGIN_FACTORY_ID) == 0) return &kFactory;
    return nullptr;
}
bool entryInit(const char*) { return true; }
void entryDeinit() {}

} // namespace

// ------------------------------------------------------------- GUI bridge
// Implemented in clap_gui_x11.cpp / clap_gui_win32.cpp.
extern const clap_plugin_gui_t* egrinGuiExtension();
double egrinGuiReadParam(void* plug, uint32_t id) {
    return reinterpret_cast<Plugin*>(plug)->readParam(id);
}
void egrinGuiSetParam(void* plug, uint32_t id, double v) {
    reinterpret_cast<Plugin*>(plug)->guiSetParam(id, v);
}

namespace {
const void* pluginGetExtension(const clap_plugin_t*, const char* id) {
    if (std::strcmp(id, CLAP_EXT_AUDIO_PORTS) == 0) return &kAudioPorts;
    if (std::strcmp(id, CLAP_EXT_PARAMS) == 0) return &kParams;
    if (std::strcmp(id, CLAP_EXT_STATE) == 0) return &kState;
    if (std::strcmp(id, CLAP_EXT_TAIL) == 0) return &kTail;
    if (std::strcmp(id, CLAP_EXT_LATENCY) == 0) return &kLatency;
    if (std::strcmp(id, CLAP_EXT_GUI) == 0) return egrinGuiExtension();
    return nullptr;
}
} // namespace

extern "C" {
CLAP_EXPORT extern const clap_plugin_entry_t clap_entry = {
    CLAP_VERSION_INIT,
    entryInit,
    entryDeinit,
    entryGetFactory,
};
} // extern "C"
