// CATAPULT CLAP host test: loads the .clap with dlopen and exercises
// the real plugin ABI (factory, params, process, state, GUI snapshot).
#include <clap/all.h>
#include <dlfcn.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

static int failures = 0;
static void check(const char* name, bool ok, const char* detail = "") {
    std::printf("[%s] %-44s %s\n", ok ? "PASS" : "FAIL", name, detail);
    if (!ok) ++failures;
}

// ---- minimal host ----
static const void* hostGetExtension(const clap_host_t*, const char*) { return nullptr; }
static void hostRequestRestart(const clap_host_t*) {}
static void hostRequestProcess(const clap_host_t*) {}
static void hostRequestCallback(const clap_host_t*) {}
static clap_host_t kHost = {CLAP_VERSION_INIT, nullptr, "egrin-host-test", "test", "", "1.0",
                            hostGetExtension, hostRequestRestart, hostRequestProcess,
                            hostRequestCallback};

// ---- event lists ----
struct InEvents {
    std::vector<const clap_event_header_t*> evs;
};
static uint32_t inSize(const clap_input_events_t* l) {
    return static_cast<uint32_t>(reinterpret_cast<InEvents*>(l->ctx)->evs.size());
}
static const clap_event_header_t* inGet(const clap_input_events_t* l, uint32_t i) {
    return reinterpret_cast<InEvents*>(l->ctx)->evs[i];
}
struct OutEvents {
    std::vector<clap_event_param_value_t> params;
};
static bool outPush(const clap_output_events_t* l, const clap_event_header_t* ev) {
    if (ev->type == CLAP_EVENT_PARAM_VALUE)
        reinterpret_cast<OutEvents*>(l->ctx)->params.push_back(
            *reinterpret_cast<const clap_event_param_value_t*>(ev));
    return true;
}

static clap_event_param_value_t paramEvent(clap_id id, double v, uint32_t time = 0) {
    clap_event_param_value_t e{};
    e.header.size = sizeof(e);
    e.header.time = time;
    e.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    e.header.type = CLAP_EVENT_PARAM_VALUE;
    e.param_id = id;
    e.note_id = -1; e.port_index = -1; e.channel = -1; e.key = -1;
    e.value = v;
    return e;
}

// ---- memory streams for state ----
struct MemStream {
    std::vector<uint8_t> data;
    size_t pos = 0;
};
static int64_t memWrite(const clap_ostream_t* s, const void* buf, uint64_t n) {
    auto* m = reinterpret_cast<MemStream*>(s->ctx);
    const uint8_t* b = static_cast<const uint8_t*>(buf);
    m->data.insert(m->data.end(), b, b + n);
    return static_cast<int64_t>(n);
}
static int64_t memRead(const clap_istream_t* s, void* buf, uint64_t n) {
    auto* m = reinterpret_cast<MemStream*>(s->ctx);
    size_t avail = m->data.size() - m->pos;
    size_t take = std::min(avail, static_cast<size_t>(n));
    std::memcpy(buf, m->data.data() + m->pos, take);
    m->pos += take;
    return static_cast<int64_t>(take);
}

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : "plugin/catapult.clap";
    void* lib = dlopen(path, RTLD_NOW);
    if (!lib) { std::printf("dlopen failed: %s\n", dlerror()); return 1; }
    auto* entry = reinterpret_cast<const clap_plugin_entry_t*>(dlsym(lib, "clap_entry"));
    check("clap_entry exported", entry != nullptr);
    if (!entry) return 1;
    check("entry init", entry->init(path));
    auto* factory = reinterpret_cast<const clap_plugin_factory_t*>(
        entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
    check("factory present", factory != nullptr);
    check("one plugin in factory", factory->get_plugin_count(factory) == 1);
    const clap_plugin_descriptor_t* desc = factory->get_plugin_descriptor(factory, 0);
    std::printf("       plugin: %s (%s) v%s\n", desc->name, desc->id, desc->version);

    const clap_plugin_t* plug = factory->create_plugin(factory, &kHost, desc->id);
    check("create_plugin", plug != nullptr);
    check("init", plug->init(plug));

    auto* params = reinterpret_cast<const clap_plugin_params_t*>(
        plug->get_extension(plug, CLAP_EXT_PARAMS));
    auto* audioPorts = reinterpret_cast<const clap_plugin_audio_ports_t*>(
        plug->get_extension(plug, CLAP_EXT_AUDIO_PORTS));
    auto* state = reinterpret_cast<const clap_plugin_state_t*>(
        plug->get_extension(plug, CLAP_EXT_STATE));
    auto* gui = reinterpret_cast<const clap_plugin_gui_t*>(
        plug->get_extension(plug, CLAP_EXT_GUI));
    auto* latency = reinterpret_cast<const clap_plugin_latency_t*>(
        plug->get_extension(plug, CLAP_EXT_LATENCY));
    check("params/audio-ports/state/gui/latency exts",
          params && audioPorts && state && gui && latency);
    check("zero latency", latency && latency->get(plug) == 0);
    check("14 params", params->count(plug) == 14);
    check("stereo in+out", audioPorts->count(plug, true) == 1 && audioPorts->count(plug, false) == 1);
    {
        clap_param_info_t info{};
        params->get_info(plug, 1, &info);
        char buf[128];
        std::snprintf(buf, sizeof buf, "%s [%.0f..%.0f] default %.0f", info.name, info.min_value, info.max_value, info.default_value);
        check("Intensity param 0..110", std::strcmp(info.name, "Intensity") == 0 && info.max_value == 110.0, buf);
        char txt[64];
        params->value_to_text(plug, 2, 6.0, txt, sizeof txt);
        check("preset 6 text", std::strcmp(txt, "Breaking Point") == 0, txt);
    }
    {
        uint32_t w = 0, h = 0;
        check("gui size 560x560", gui->get_size(plug, &w, &h) && w == 560 && h == 560);
        check("gui x11 supported", gui->is_api_supported(plug, CLAP_WINDOW_API_X11, false));
    }

    check("activate 48k", plug->activate(plug, 48000.0, 32, 4096));
    check("start_processing set + ok", plug->start_processing && plug->start_processing(plug));

    // audio buffers
    const int N = 48000;
    std::vector<float> inL(N), inR(N), outL(N), outR(N);
    float* inCh[2] = {inL.data(), inR.data()};
    float* outCh[2] = {outL.data(), outR.data()};
    clap_audio_buffer_t inBuf{}, outBuf{};
    inBuf.data32 = inCh; inBuf.channel_count = 2;
    outBuf.data32 = outCh; outBuf.channel_count = 2;

    auto runProcess = [&](std::vector<clap_event_param_value_t>& evs) {
        InEvents inEv; OutEvents outEv;
        for (auto& e : evs) inEv.evs.push_back(&e.header);
        clap_input_events_t inList{&inEv, inSize, inGet};
        clap_output_events_t outList{&outEv, outPush};
        clap_process_t proc{};
        proc.frames_count = N;
        proc.audio_inputs = &inBuf; proc.audio_inputs_count = 1;
        proc.audio_outputs = &outBuf; proc.audio_outputs_count = 1;
        proc.in_events = &inList; proc.out_events = &outList;
        return plug->process(plug, &proc);
    };
    auto fillSine = [&](float freq, float amp) {
        for (int i = 0; i < N; ++i) {
            float s = amp * std::sin(2.0f * 3.14159265f * freq * i / 48000.0f);
            inL[i] = s; inR[i] = s;
        }
    };
    auto rmsOf = [&](const std::vector<float>& v, int a, int b) {
        double acc = 0;
        for (int i = a; i < b; ++i) acc += double(v[i]) * v[i];
        return std::sqrt(acc / (b - a));
    };
    auto goertzel = [&](const std::vector<float>& v, float freq, int a, int b) {
        float w = 2.0f * 3.14159265f * freq / 48000.0f;
        float coeff = 2.0f * std::cos(w);
        float s1 = 0, s2 = 0;
        for (int i = a; i < b; ++i) {
            float s0 = v[i] + coeff * s1 - s2;
            s2 = s1; s1 = s0;
        }
        float power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
        return 2.0f * std::sqrt(std::max(0.0f, power)) / (b - a);
    };

    // 0% -> bit-transparent through the plugin ABI
    {
        fillSine(220.0f, 0.5f);
        std::vector<clap_event_param_value_t> evs = {paramEvent(1, 0.0), paramEvent(2, 6.0)};
        check("process @0%", runProcess(evs) == CLAP_PROCESS_CONTINUE);
        float maxDiff = 0;
        for (int i = 0; i < N; ++i) maxDiff = std::max(maxDiff, std::fabs(outL[i] - inL[i]));
        char buf[64]; std::snprintf(buf, sizeof buf, "max|diff|=%.3g", maxDiff);
        check("plugin 0% nulls", maxDiff == 0.0f, buf);
    }
    // 100% Extreme: the 60 Hz fundamental is gone (riser noise/shepard
    // remain, so measure the 60 Hz bin specifically, not broadband RMS)
    {
        fillSine(60.0f, 0.5f);
        std::vector<clap_event_param_value_t> evs = {paramEvent(1, 100.0)};
        runProcess(evs); // settle
        runProcess(evs);
        float g = goertzel(outL, 60.0f, 24000, 48000);
        char buf[80]; std::snprintf(buf, sizeof buf, "60Hz gain=%.1f dB", 20 * std::log10(g / 0.5f));
        check("plugin @100% kills 60Hz", g < 0.02f, buf);
    }
    // automation event mid-block is honoured (ramp at frame 24000)
    {
        fillSine(60.0f, 0.5f);
        std::vector<clap_event_param_value_t> evs = {paramEvent(1, 0.0), paramEvent(1, 100.0, 24000)};
        runProcess(evs);
        float first = goertzel(outL, 60.0f, 4000, 20000);
        float second = goertzel(outL, 60.0f, 40000, 48000);
        char buf[96]; std::snprintf(buf, sizeof buf, "60Hz first=%.3f second=%.4f", first, second);
        check("mid-block automation works", first > 0.4f && second < first * 0.15f, buf);
    }
    // bypass copies input even at 100%
    {
        fillSine(60.0f, 0.5f);
        std::vector<clap_event_param_value_t> evs = {paramEvent(0, 1.0), paramEvent(1, 100.0)};
        runProcess(evs);
        float maxDiff = 0;
        for (int i = 0; i < N; ++i) maxDiff = std::max(maxDiff, std::fabs(outL[i] - inL[i]));
        check("bypass copies input", maxDiff == 0.0f);
        std::vector<clap_event_param_value_t> evs2 = {paramEvent(0, 0.0), paramEvent(1, 0.0)};
        runProcess(evs2);
    }
    // state roundtrip
    {
        std::vector<clap_event_param_value_t> evs = {paramEvent(1, 73.5), paramEvent(2, 5.0), paramEvent(3, -3.0)};
        runProcess(evs);
        MemStream ms;
        clap_ostream_t os{&ms, memWrite};
        check("state save", state->save(plug, &os) && ms.data.size() == 12 + 14 * 12);
        std::vector<clap_event_param_value_t> evs2 = {paramEvent(1, 0.0), paramEvent(2, 0.0), paramEvent(3, 0.0)};
        runProcess(evs2);
        MemStream ms2; ms2.data = ms.data;
        clap_istream_t is{&ms2, memRead};
        check("state load", state->load(plug, &is));
        double v = 0;
        params->get_value(plug, 1, &v);
        char buf[64]; std::snprintf(buf, sizeof buf, "Intensity restored=%.1f", v);
        check("state restores Intensity 73.5", std::fabs(v - 73.5) < 1e-9, buf);
        params->get_value(plug, 2, &v);
        check("state restores preset 5", v == 5.0);
    }
    // GUI snapshots at three intensities
    {
        auto* snapshot = reinterpret_cast<bool (*)(void*, const char*)>(
            dlsym(lib, "egrin_snapshot_png"));
        check("snapshot symbol", snapshot != nullptr);
        if (snapshot) {
            struct Case { double inten; const char* file; };
            for (auto c : {Case{0, "out/gui_000.png"}, Case{55, "out/gui_055.png"}, Case{110, "out/gui_110.png"}}) {
                std::vector<clap_event_param_value_t> evs = {paramEvent(1, c.inten), paramEvent(2, 3.0)};
                runProcess(evs);
                bool ok = snapshot(plug->plugin_data, c.file);
                check(c.file, ok);
            }
        }
    }

    plug->stop_processing(plug);
    plug->deactivate(plug);
    plug->destroy(plug);
    entry->deinit();
    std::printf("\n%s (%d failures)\n", failures == 0 ? "ALL HOST TESTS PASSED" : "HOST TESTS FAILED", failures);
    return failures == 0 ? 0 : 1;
}
