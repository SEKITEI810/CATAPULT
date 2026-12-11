// CATAPULT CLAP lifecycle leak test: create/destroy, activate cycles,
// state save/load and GUI snapshots under ASan+LSan.
//
// Build: g++ -g -O1 -fsanitize=address,leak -std=c++17 \
//   -I deps/clap-1.2.2/include -o /tmp/egrin_clap_leak \
//   tools/leak_clap_test.cpp -ldl
// Plugin must also be ASan-built (see build commands in README notes):
//   g++ -g -O1 -fsanitize=address,leak -fPIC -shared ... -o /tmp/catapult_asan.clap
#include <clap/clap.h>
#include <dlfcn.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <vector>

static long rssKb() {
    FILE* f = std::fopen("/proc/self/status", "r");
    if (!f) return -1;
    char line[256]; long kb = -1;
    while (std::fgets(line, sizeof line, f))
        if (std::strncmp(line, "VmRSS:", 6) == 0) { kb = std::atol(line + 6); break; }
    std::fclose(f);
    return kb;
}

// minimal host
static const void* hostGetExtension(const clap_host_t*, const char*) { return nullptr; }
static void hostNoop(const clap_host_t*) {}
static clap_host_t host = {CLAP_VERSION, nullptr, "leak-test", "test", "", "0",
                           hostGetExtension, hostNoop, hostNoop, hostNoop};

// event lists
struct InEvents { std::vector<const clap_event_header_t*> evs; };
static uint32_t inSize(const clap_input_events_t* l) {
    return static_cast<uint32_t>(static_cast<const InEvents*>(l->ctx)->evs.size());
}
static const clap_event_header_t* inGet(const clap_input_events_t* l, uint32_t i) {
    return static_cast<const InEvents*>(l->ctx)->evs[i];
}
static bool outPush(const clap_output_events_t*, const clap_event_header_t*) { return true; }

// memory stream
struct Mem { std::vector<char> data; size_t pos = 0; };
static int64_t memWrite(const clap_ostream_t* s, const void* buf, uint64_t n) {
    auto* m = static_cast<Mem*>(s->ctx);
    m->data.insert(m->data.end(), static_cast<const char*>(buf), static_cast<const char*>(buf) + n);
    return static_cast<int64_t>(n);
}
static int64_t memRead(const clap_istream_t* s, void* buf, uint64_t n) {
    auto* m = static_cast<Mem*>(s->ctx);
    size_t avail = m->data.size() - m->pos;
    size_t take = avail < n ? avail : static_cast<size_t>(n);
    std::memcpy(buf, m->data.data() + m->pos, take);
    m->pos += take;
    return static_cast<int64_t>(take);
}

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : "/tmp/catapult_asan.clap";
    void* lib = dlopen(path, RTLD_NOW);
    if (!lib) { std::printf("dlopen failed: %s\n", dlerror()); return 2; }
    auto* entry = static_cast<const clap_plugin_entry_t*>(dlsym(lib, "clap_entry"));
    if (!entry || !entry->init(path)) { std::printf("entry init failed\n"); return 2; }
    auto* factory = static_cast<const clap_plugin_factory_t*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
    const clap_plugin_descriptor_t* desc = factory->get_plugin_descriptor(factory, 0);
    auto snapshot = reinterpret_cast<bool (*)(void*, const char*)>(dlsym(lib, "egrin_snapshot_png"));

    std::vector<float> inL(4096, 0.3f), inR(4096, 0.3f), outL(4096), outR(4096);
    float* inCh[2] = {inL.data(), inR.data()};
    float* outCh[2] = {outL.data(), outR.data()};
    clap_audio_buffer_t inBuf{inCh, nullptr, 2, 0, 0};
    clap_audio_buffer_t outBuf{outCh, nullptr, 2, 0, 0};
    clap_event_transport_t transport{};
    transport.header.size = sizeof(transport);
    transport.header.type = CLAP_EVENT_TRANSPORT;
    transport.flags = CLAP_TRANSPORT_HAS_TEMPO;
    transport.tempo = 150.0;

    long rssWarm = -1;
    int failures = 0;
    for (int iter = 0; iter < 100; ++iter) {
        const clap_plugin_t* plug = factory->create_plugin(factory, &host, desc->id);
        if (!plug || !plug->init(plug)) { std::printf("create failed\n"); return 2; }
        auto* params = static_cast<const clap_plugin_params_t*>(plug->get_extension(plug, CLAP_EXT_PARAMS));
        auto* state = static_cast<const clap_plugin_state_t*>(plug->get_extension(plug, CLAP_EXT_STATE));
        // activate/process/deactivate twice per instance (DAW re-activation)
        for (int act = 0; act < 2; ++act) {
            plug->activate(plug, act ? 96000.0 : 48000.0, 32, 4096);
            plug->start_processing(plug);
            // param events: intensity sweep + macro churn
            clap_event_param_value_t evs[6]{};
            for (int i = 0; i < 6; ++i) {
                evs[i].header.size = sizeof(evs[i]);
                evs[i].header.type = CLAP_EVENT_PARAM_VALUE;
                evs[i].header.space_id = CLAP_CORE_EVENT_SPACE_ID;
                evs[i].note_id = -1; evs[i].port_index = -1; evs[i].channel = -1; evs[i].key = -1;
            }
            evs[0].param_id = 1; evs[0].value = 40.0 + iter % 60;
            evs[1].param_id = 2; evs[1].value = iter % 7;
            evs[2].param_id = 5; evs[2].value = 30.0 + iter % 70;
            evs[3].param_id = 12; evs[3].value = iter % 2;
            evs[4].param_id = 13; evs[4].value = iter % 3 == 0 ? 1.0 : 0.0;
            evs[5].param_id = 4; evs[5].value = 50.0 + iter % 50;
            InEvents ie;
            for (auto& e : evs) ie.evs.push_back(&e.header);
            clap_input_events_t inEv{&ie, inSize, inGet};
            clap_output_events_t outEv{nullptr, outPush};
            clap_process_t proc{};
            proc.steady_time = 0;
            proc.frames_count = 4096;
            proc.transport = &transport;
            proc.audio_inputs = &inBuf; proc.audio_inputs_count = 1;
            proc.audio_outputs = &outBuf; proc.audio_outputs_count = 1;
            proc.in_events = &inEv; proc.out_events = &outEv;
            for (int b = 0; b < 12; ++b) plug->process(plug, &proc);
            plug->stop_processing(plug);
            plug->deactivate(plug);
        }
        // state save/load roundtrip
        Mem mem;
        clap_ostream_t os{&mem, memWrite};
        if (!state->save(plug, &os)) { std::printf("state save failed\n"); ++failures; }
        Mem mem2; mem2.data = mem.data;
        clap_istream_t is{&mem2, memRead};
        if (!state->load(plug, &is)) { std::printf("state load failed\n"); ++failures; }
        double v = 0;
        params->get_value(plug, 1, &v);
        // GUI snapshot (creates Cairo surfaces + font faces each call)
        if (snapshot && iter % 10 == 0) snapshot(plug->plugin_data, "/tmp/leak_gui.png");
        plug->destroy(plug);
        if (iter == 10) rssWarm = rssKb();
    }
    long rssEnd = rssKb();
    std::printf("RSS warmup %ld kB -> end %ld kB (delta %+ld kB)\n", rssWarm, rssEnd, rssEnd - rssWarm);
    bool ok = failures == 0 && (rssEnd - rssWarm) < 8192;
    std::printf("[%s] 100x CLAP lifecycle: RSS flat\n", ok ? "PASS" : "FAIL");
    entry->deinit();
    dlclose(lib);
    return ok ? 0 : 1;
}
