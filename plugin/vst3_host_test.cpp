// CATAPULT VST3 host test: loads the .so, drives the real VST3 ABI.
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/ivsthostapplication.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/base/ustring.h"
#include "base/source/fobject.h"
#include "public.sdk/source/common/memorystream.h"

#include <dlfcn.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace Steinberg;
using namespace Steinberg::Vst;

static int failures = 0;
static void check(const char* name, bool ok, const char* detail = "") {
    std::printf("[%s] %-44s %s\n", ok ? "PASS" : "FAIL", name, detail);
    if (!ok) ++failures;
}

class HostApp : public FObject, public IHostApplication {
public:
    tresult PLUGIN_API getName(String128 name) override {
        UString(name, 128).fromAscii("egrin-vst3-test");
        return kResultOk;
    }
    tresult PLUGIN_API createInstance(TUID, TUID, void**) override { return kNotImplemented; }
    OBJ_METHODS(HostApp, FObject)
    DEFINE_INTERFACES
        DEF_INTERFACE(IHostApplication)
    END_DEFINE_INTERFACES(FObject)
    REFCOUNT_METHODS(FObject)
};

class TestQueue : public FObject, public IParamValueQueue {
public:
    ParamID id = 0;
    std::vector<std::pair<int32, ParamValue>> points;
    ParamID PLUGIN_API getParameterId() override { return id; }
    int32 PLUGIN_API getPointCount() override { return static_cast<int32>(points.size()); }
    tresult PLUGIN_API getPoint(int32 index, int32& offset, ParamValue& value) override {
        if (index < 0 || index >= static_cast<int32>(points.size())) return kResultFalse;
        offset = points[index].first;
        value = points[index].second;
        return kResultOk;
    }
    tresult PLUGIN_API addPoint(int32 offset, ParamValue value, int32& index) override {
        index = static_cast<int32>(points.size());
        points.push_back({offset, value});
        return kResultOk;
    }
    OBJ_METHODS(TestQueue, FObject)
    DEFINE_INTERFACES
        DEF_INTERFACE(IParamValueQueue)
    END_DEFINE_INTERFACES(FObject)
    REFCOUNT_METHODS(FObject)
};

class TestChanges : public FObject, public IParameterChanges {
public:
    std::vector<TestQueue*> queues;
    ~TestChanges() override { for (auto* q : queues) q->release(); }
    int32 PLUGIN_API getParameterCount() override { return static_cast<int32>(queues.size()); }
    IParamValueQueue* PLUGIN_API getParameterData(int32 index) override {
        return (index >= 0 && index < static_cast<int32>(queues.size())) ? queues[index] : nullptr;
    }
    IParamValueQueue* PLUGIN_API addParameterData(const ParamID& id, int32& index) override {
        auto* q = new TestQueue();
        q->id = id;
        index = static_cast<int32>(queues.size());
        queues.push_back(q);
        return q;
    }
    void add(ParamID id, ParamValue v) {
        int32 idx = 0;
        auto* q = static_cast<TestQueue*>(addParameterData(id, idx));
        int32 pi = 0;
        q->addPoint(0, v, pi);
    }
    OBJ_METHODS(TestChanges, FObject)
    DEFINE_INTERFACES
        DEF_INTERFACE(IParameterChanges)
    END_DEFINE_INTERFACES(FObject)
    REFCOUNT_METHODS(FObject)
};

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : "plugin/build-vst3/catapult.so";
    void* lib = dlopen(path, RTLD_NOW);
    if (!lib) { std::printf("dlopen failed: %s\n", dlerror()); return 1; }
    using GetFactoryFn = IPluginFactory* (*)();
    auto getFactory = reinterpret_cast<GetFactoryFn>(dlsym(lib, "GetPluginFactory"));
    check("GetPluginFactory exported", getFactory != nullptr);
    if (!getFactory) return 1;
    IPluginFactory* factory = getFactory();
    check("factory", factory != nullptr);
    PFactoryInfo finfo{};
    factory->getFactoryInfo(&finfo);
    std::printf("       vendor: %s\n", finfo.vendor);
    check("one class", factory->countClasses() == 1);
    PClassInfo cinfo{};
    factory->getClassInfo(0, &cinfo);
    std::printf("       class: %s [%s]\n", cinfo.name, cinfo.category);
    check("class is audio effect", std::strcmp(cinfo.category, kVstAudioEffectClass) == 0);

    IComponent* comp = nullptr;
    tresult r = factory->createInstance(cinfo.cid, IComponent::iid, reinterpret_cast<void**>(&comp));
    check("createInstance IComponent", r == kResultOk && comp != nullptr);
    if (!comp) return 1;

    auto* host = new HostApp();
    check("initialize",
          comp->initialize(static_cast<FUnknown*>(static_cast<IHostApplication*>(host))) == kResultOk);

    IAudioProcessor* proc = nullptr;
    comp->queryInterface(IAudioProcessor::iid, reinterpret_cast<void**>(&proc));
    IEditController* ctrl = nullptr;
    comp->queryInterface(IEditController::iid, reinterpret_cast<void**>(&ctrl));
    check("processor + controller (single component)", proc && ctrl);
    check("14 parameters", ctrl->getParameterCount() == 14);
    {
        ParameterInfo info{};
        ctrl->getParameterInfo(1, info);
        char name[64];
        UString(info.title, 64).toAscii(name, 64);
        check("param 1 is Intensity", std::strcmp(name, "Intensity") == 0, name);
        String128 str{};
        ctrl->getParamStringByValue(2, 1.0, str);
        char s[64];
        UString(str, 64).toAscii(s, 64);
        check("preset 6 string", std::strcmp(s, "Breaking Point") == 0, s);
        ParamValue v = 0;
        ctrl->getParamValueByString(1, STR16("55"), v);
        char buf[64];
        std::snprintf(buf, sizeof buf, "\"55\" -> normalized %.3f", v);
        check("Intensity string->value 55%", std::fabs(v - 0.5) < 0.01, buf);
    }
    check("32+64 bit processing",
          proc->canProcessSampleSize(kSample32) == kResultTrue &&
          proc->canProcessSampleSize(kSample64) == kResultTrue);
    check("zero latency", proc->getLatencySamples() == 0);

    SpeakerArrangement inArr = SpeakerArr::kStereo, outArr = SpeakerArr::kStereo;
    check("stereo bus arrangement",
          proc->setBusArrangements(&inArr, 1, &outArr, 1) == kResultOk);
    ProcessSetup setup{kRealtime, kSample32, 4096, 48000.0};
    check("setupProcessing", proc->setupProcessing(setup) == kResultOk);
    comp->activateBus(kAudio, kInput, 0, true);
    comp->activateBus(kAudio, kOutput, 0, true);
    check("setActive", comp->setActive(true) == kResultOk);

    const int32 N = 48000;
    std::vector<float> inL(N), inR(N), outL(N), outR(N);
    float* inCh[2] = {inL.data(), inR.data()};
    float* outCh[2] = {outL.data(), outR.data()};
    AudioBusBuffers inBus{}, outBus{};
    inBus.numChannels = 2; inBus.channelBuffers32 = inCh;
    outBus.numChannels = 2; outBus.channelBuffers32 = outCh;
    ProcessContext ctx{};
    ctx.state = ProcessContext::kPlaying | ProcessContext::kTempoValid;
    ctx.tempo = 150.0;
    ctx.sampleRate = 48000.0;

    auto fillSine = [&](float freq, float amp) {
        for (int i = 0; i < N; ++i) {
            float s = amp * std::sin(2.0f * 3.14159265f * freq * i / 48000.0f);
            inL[i] = s; inR[i] = s;
        }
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
    auto runProcess = [&](TestChanges* changes) {
        ProcessData data{};
        data.processMode = kRealtime;
        data.symbolicSampleSize = kSample32;
        data.numSamples = N;
        data.numInputs = 1; data.inputs = &inBus;
        data.numOutputs = 1; data.outputs = &outBus;
        data.inputParameterChanges = changes;
        data.processContext = &ctx;
        return proc->process(data);
    };

    // 0% null
    {
        fillSine(220.0f, 0.5f);
        auto* ch = new TestChanges();
        ch->add(1, 0.0); ch->add(2, 1.0); // Intensity 0, preset 6
        check("process @0%", runProcess(ch) == kResultOk);
        float maxDiff = 0;
        for (int i = 0; i < N; ++i) maxDiff = std::max(maxDiff, std::fabs(outL[i] - inL[i]));
        char buf[64]; std::snprintf(buf, sizeof buf, "max|diff|=%.3g", maxDiff);
        check("VST3 0% nulls", maxDiff == 0.0f, buf);
        ch->release();
    }
    // 100% kills 60 Hz
    {
        fillSine(60.0f, 0.5f);
        auto* ch = new TestChanges();
        ch->add(1, 100.0 / 110.0);
        runProcess(ch);
        runProcess(ch);
        float g = goertzel(outL, 60.0f, 24000, 48000);
        char buf[80]; std::snprintf(buf, sizeof buf, "60Hz gain=%.1f dB", 20 * std::log10(g / 0.5f));
        check("VST3 @100% kills 60Hz", g < 0.02f, buf);
        ch->release();
    }
    // state roundtrip
    {
        ctrl->setParamNormalized(1, 73.5 / 110.0);
        ctrl->setParamNormalized(2, 5.0 / 6.0);
        MemoryStream stream;
        check("getState", comp->getState(&stream) == kResultOk);
        ctrl->setParamNormalized(1, 0.0);
        ctrl->setParamNormalized(2, 0.0);
        stream.seek(0, IBStream::kIBSeekSet, nullptr);
        check("setState", comp->setState(&stream) == kResultOk);
        double plain = ctrl->getParamNormalized(1) * 110.0;
        char buf[64]; std::snprintf(buf, sizeof buf, "Intensity restored=%.1f", plain);
        check("state restores 73.5%", std::fabs(plain - 73.5) < 0.01, buf);
    }
    // editor view
    {
        IPlugView* view = ctrl->createView(ViewType::kEditor);
        check("createView editor", view != nullptr);
        if (view) {
            ViewRect rect{};
            view->getSize(&rect);
            char buf[64];
            std::snprintf(buf, sizeof buf, "%dx%d", rect.getWidth(), rect.getHeight());
            check("view size 560x560", rect.getWidth() == 560 && rect.getHeight() == 560, buf);
            check("view X11 supported",
                  view->isPlatformTypeSupported(kPlatformTypeX11EmbedWindowID) == kResultTrue);
            view->release();
        }
    }

    comp->setActive(false);
    comp->terminate();
    // every queryInterface added a ref: release them all
    proc->release();
    ctrl->release();
    comp->release();
    host->release();
    std::printf("\n%s (%d failures)\n", failures == 0 ? "ALL VST3 TESTS PASSED" : "VST3 TESTS FAILED", failures);
    return failures == 0 ? 0 : 1;
}
