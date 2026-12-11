// CATAPULT — VST3 wrapper (SingleComponentEffect, Steinberg VST3 SDK).
// Editor: X11/Cairo on Linux, Win32/GDI+ on Windows (shared gui_layout.h).
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "public.sdk/source/vst/vstparameters.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ustring.h"
#include "base/source/fstreamer.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/gui/iplugview.h"

#include "../src/endless_grin.h"
#include "gui_layout.h"
#if defined(_WIN32)
#include "gui_win32.h"
#elif defined(__linux__)
#include "gui_x11.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

enum : ParamID {
    PID_BYPASS = 0, PID_INTENSITY = 1, PID_PRESET = 2, PID_OUTPUT = 3,
    PID_MIX = 4, PID_SPACE = 5, PID_RISER = 6, PID_FILTER = 7, PID_LOWKEEP = 8,
    PID_LEVELMATCH = 9, PID_CURVE = 10, PID_DELAYSYNC = 11, PID_DIRECTION = 12, PID_FREEZE = 13
};

// ------------------------------------------------------------- parameters
class IntensityParam : public RangeParameter {
public:
    IntensityParam() : RangeParameter(STR16("Intensity"), PID_INTENSITY, STR16("%"), 0.0, 110.0,
                                      0.0, 0, ParameterInfo::kCanAutomate) { setPrecision(1); }
    void toString(ParamValue v, String128 str) const override {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.1f%%", toPlain(v));
        UString(str, 128).fromAscii(buf);
    }
};
class PresetParam : public Parameter {
public:
    PresetParam() : Parameter(STR16("Preset"), PID_PRESET, nullptr, 3.0, 6,
                              ParameterInfo::kCanAutomate | ParameterInfo::kIsList) {}
    ParamValue toPlain(ParamValue v) const override { return std::round(v * 6.0); }
    ParamValue toNormalized(ParamValue v) const override { return v / 6.0; }
    void toString(ParamValue v, String128 str) const override {
        int idx = static_cast<int>(toPlain(v));
        idx = std::max(0, std::min(egrin::kPresetCount - 1, idx));
        UString(str, 128).fromAscii(egrin::kPresets[idx].name);
    }
    bool fromString(const TChar* str, ParamValue& v) const override {
        UString ustr(const_cast<TChar*>(str), 128);
        char buf[128];
        ustr.toAscii(buf, 128);
        for (int i = 0; i < egrin::kPresetCount; ++i) {
            if (std::strcmp(buf, egrin::kPresets[i].name) == 0) {
                v = toNormalized(i);
                return true;
            }
        }
        double plain = 0;
        if (UString(const_cast<TChar*>(str), tstrlen(str)).scanFloat(plain)) {
            v = toNormalized(plain);
            return true;
        }
        return false;
    }
};
class OutputParam : public RangeParameter {
public:
    OutputParam() : RangeParameter(STR16("Output"), PID_OUTPUT, STR16("dB"), -24.0, 12.0, 0.0, 0,
                                   ParameterInfo::kCanAutomate) { setPrecision(1); }
    void toString(ParamValue v, String128 str) const override {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%+.1f dB", toPlain(v));
        UString(str, 128).fromAscii(buf);
    }
};
class BypassParam : public Parameter {
public:
    BypassParam() : Parameter(STR16("Bypass"), PID_BYPASS, nullptr, 0.0, 1,
                              ParameterInfo::kCanAutomate | ParameterInfo::kIsBypass) {}
    void toString(ParamValue v, String128 str) const override {
        UString(str, 128).fromAscii(v > 0.5 ? "On" : "Off");
    }
};
class PercentParam : public RangeParameter {
public:
    PercentParam(const TChar* name, ParamID id, double def)
        : RangeParameter(name, id, STR16("%"), 0.0, 100.0, def, 0,
                         ParameterInfo::kCanAutomate) { setPrecision(0); }
    void toString(ParamValue v, String128 str) const override {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.0f%%", toPlain(v));
        UString(str, 128).fromAscii(buf);
    }
};
class ToggleParam : public Parameter {
public:
    ToggleParam(const TChar* name, ParamID id, double def)
        : Parameter(name, id, nullptr, def, 1, ParameterInfo::kCanAutomate) {}
    void toString(ParamValue v, String128 str) const override {
        UString(str, 128).fromAscii(v > 0.5 ? "On" : "Off");
    }
};
class ListParam : public Parameter {
public:
    const char* const* names;
    int count;
    ListParam(const TChar* name, ParamID id, const char* const* namesIn, int countIn, double def)
        : Parameter(name, id, nullptr, def, countIn - 1,
                    ParameterInfo::kCanAutomate | ParameterInfo::kIsList),
          names(namesIn), count(countIn) {}
    ParamValue toPlain(ParamValue v) const override { return std::round(v * (count - 1)); }
    ParamValue toNormalized(ParamValue v) const override { return v / (count - 1); }
    void toString(ParamValue v, String128 str) const override {
        int idx = static_cast<int>(toPlain(v));
        idx = std::max(0, std::min(count - 1, idx));
        UString(str, 128).fromAscii(names[idx]);
    }
    bool fromString(const TChar* str, ParamValue& v) const override {
        UString ustr(const_cast<TChar*>(str), 128);
        char buf[128];
        ustr.toAscii(buf, 128);
        for (int i = 0; i < count; ++i) {
            if (std::strcmp(buf, names[i]) == 0) { v = toNormalized(i); return true; }
        }
        return false;
    }
};
const char* kCurveNames[3] = {"Natural", "Linear", "Late"};
const char* kSyncNames[6] = {"Dotted 8th", "8th", "Quarter", "Dotted Quarter", "16th", "8th Triplet"};
const char* kDirNames[2] = {"Rise", "Fall"};

// ------------------------------------------------------------- editor view
class EgrinEffect;

struct ViewAdapter {
    EgrinEffect* effect = nullptr;
};

double viewReadParam(void* plug, uint32_t id);
void viewWriteParam(void* plug, uint32_t id, double plain);

class EgrinView : public FObject, public IPlugView {
public:
    explicit EgrinView(EgrinEffect* e) : effect(e) {
        adapter.effect = e;
#if defined(_WIN32)
        window.ctl.plug = &adapter;
        window.ctl.readParam = viewReadParam;
        window.ctl.writeParam = viewWriteParam;
#elif defined(__linux__)
        window.ctl.plug = &adapter;
        window.ctl.readParam = viewReadParam;
        window.ctl.writeParam = viewWriteParam;
#endif
    }
    ~EgrinView() override {
#if defined(_WIN32) || defined(__linux__)
        window.destroy();
#endif
    }

    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override {
#if defined(_WIN32)
        return std::strcmp(type, kPlatformTypeHWND) == 0 ? kResultTrue : kResultFalse;
#elif defined(__linux__)
        return std::strcmp(type, kPlatformTypeX11EmbedWindowID) == 0 ? kResultTrue : kResultFalse;
#else
        (void)type;
        return kResultFalse;
#endif
    }
    tresult PLUGIN_API attached(void* parent, FIDString type) override {
        if (isPlatformTypeSupported(type) != kResultTrue) return kResultFalse;
#if defined(_WIN32)
        if (!window.attach(static_cast<HWND>(parent))) return kResultFalse;
        window.show();
        return kResultOk;
#elif defined(__linux__)
        if (!window.attach(reinterpret_cast<unsigned long>(parent))) return kResultFalse;
        window.show();
        return kResultOk;
#else
        (void)parent;
        return kResultFalse;
#endif
    }
    tresult PLUGIN_API removed() override {
#if defined(_WIN32) || defined(__linux__)
        window.destroy();
#endif
        return kResultOk;
    }
    tresult PLUGIN_API onWheel(float) override { return kResultOk; }
    tresult PLUGIN_API onKeyDown(char16, int16, int16) override { return kResultFalse; }
    tresult PLUGIN_API onKeyUp(char16, int16, int16) override { return kResultFalse; }
    tresult PLUGIN_API getSize(ViewRect* size) override {
        *size = ViewRect(0, 0, egrin_gui::kW, egrin_gui::kH);
        return kResultOk;
    }
    tresult PLUGIN_API onSize(ViewRect*) override { return kResultOk; }
    tresult PLUGIN_API onFocus(TBool) override { return kResultOk; }
    tresult PLUGIN_API canResize() override { return kResultFalse; }
    tresult PLUGIN_API checkSizeConstraint(ViewRect* rect) override {
        rect->right = rect->left + egrin_gui::kW;
        rect->bottom = rect->top + egrin_gui::kH;
        return kResultTrue;
    }
    tresult PLUGIN_API setFrame(IPlugFrame*) override { return kResultOk; }

    OBJ_METHODS(EgrinView, FObject)
    DEFINE_INTERFACES
        DEF_INTERFACE(IPlugView)
    END_DEFINE_INTERFACES(FObject)
    REFCOUNT_METHODS(FObject)

private:
    EgrinEffect* effect;
    ViewAdapter adapter;
#if defined(_WIN32)
    egrin_gui::Win32GuiWindow window;
#elif defined(__linux__)
    egrin_gui::X11GuiWindow window;
#endif
};

// ------------------------------------------------------------- effect
class EgrinEffect : public SingleComponentEffect {
public:
    static const FUID uid;
    static FUnknown* createInstance(void*) {
        return static_cast<IAudioProcessor*>(new EgrinEffect());
    }

    tresult PLUGIN_API initialize(FUnknown* context) override {
        tresult r = SingleComponentEffect::initialize(context);
        if (r != kResultOk) return r;
        addAudioInput(STR16("Stereo In"), SpeakerArr::kStereo);
        addAudioOutput(STR16("Stereo Out"), SpeakerArr::kStereo);
        parameters.addParameter(new BypassParam());
        parameters.addParameter(new IntensityParam());
        parameters.addParameter(new PresetParam());
        parameters.addParameter(new OutputParam());
        parameters.addParameter(new PercentParam(STR16("Mix"), PID_MIX, 100.0));
        parameters.addParameter(new PercentParam(STR16("Space"), PID_SPACE, 100.0));
        parameters.addParameter(new PercentParam(STR16("Riser"), PID_RISER, 100.0));
        parameters.addParameter(new PercentParam(STR16("Filter"), PID_FILTER, 100.0));
        parameters.addParameter(new PercentParam(STR16("Low Keep"), PID_LOWKEEP, 0.0));
        parameters.addParameter(new ToggleParam(STR16("Level Match"), PID_LEVELMATCH, 1.0));
        parameters.addParameter(new ListParam(STR16("Curve"), PID_CURVE, kCurveNames, 3, 0.0));
        parameters.addParameter(new ListParam(STR16("Delay Sync"), PID_DELAYSYNC, kSyncNames, 6, 0.0));
        parameters.addParameter(new ListParam(STR16("Direction"), PID_DIRECTION, kDirNames, 2, 0.0));
        parameters.addParameter(new ToggleParam(STR16("Freeze"), PID_FREEZE, 0.0));
        processContextRequirements.needTempo();
        applyAllParams();
        return kResultOk;
    }

    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
                                          SpeakerArrangement* outputs, int32 numOuts) override {
        if (numIns == 1 && numOuts == 1 && inputs[0] == SpeakerArr::kStereo &&
            outputs[0] == SpeakerArr::kStereo)
            return kResultOk;
        return kResultFalse;
    }

    tresult PLUGIN_API setupProcessing(ProcessSetup& setup) override {
        sampleRate = setup.sampleRate;
        engine.prepare(static_cast<float>(sampleRate));
        applyAllParams();
        return SingleComponentEffect::setupProcessing(setup);
    }

    tresult PLUGIN_API setActive(TBool state) override {
        if (state) {
            engine.prepare(static_cast<float>(sampleRate));
            applyAllParams();
        }
        return SingleComponentEffect::setActive(state);
    }

    tresult PLUGIN_API canProcessSampleSize(int32 symbolicSampleSize) override {
        return (symbolicSampleSize == kSample32 || symbolicSampleSize == kSample64)
                   ? kResultTrue
                   : kResultFalse;
    }
    uint32 PLUGIN_API getLatencySamples() override { return 0; }
    uint32 PLUGIN_API getTailSamples() override {
        return plainValue(PID_INTENSITY) > 0.01 ? static_cast<uint32>(sampleRate * 4.0) : 0;
    }

    tresult PLUGIN_API setParamNormalized(ParamID tag, ParamValue value) override {
        tresult r = SingleComponentEffect::setParamNormalized(tag, value);
        if (r == kResultOk) applyParam(tag);
        return r;
    }

    double plainValue(ParamID id) {
        Parameter* p = getParameterObject(id);
        return p ? p->toPlain(p->getNormalized()) : 0.0;
    }
    void applyParam(ParamID id) {
        double plain = plainValue(id);
        switch (id) {
            case PID_INTENSITY: engine.setIntensity(static_cast<float>(plain)); break;
            case PID_PRESET: engine.setPreset(static_cast<int>(std::lround(plain))); break;
            case PID_OUTPUT: engine.setOutputDb(static_cast<float>(plain)); break;
            case PID_MIX: engine.setMix(static_cast<float>(plain)); break;
            case PID_SPACE: engine.setSpace(static_cast<float>(plain)); break;
            case PID_RISER: engine.setRiser(static_cast<float>(plain)); break;
            case PID_FILTER: engine.setFilterAmt(static_cast<float>(plain)); break;
            case PID_LOWKEEP: engine.setLowKeep(static_cast<float>(plain)); break;
            case PID_LEVELMATCH: engine.setLevelMatch(plain > 0.5); break;
            case PID_CURVE: engine.setCurve(static_cast<int>(std::lround(plain))); break;
            case PID_DELAYSYNC: engine.setDelaySync(static_cast<int>(std::lround(plain))); break;
            case PID_DIRECTION: engine.setDirection(static_cast<int>(std::lround(plain))); break;
            case PID_FREEZE: engine.setFreeze(plain > 0.5); break;
            case PID_BYPASS: bypass = plain > 0.5; break;
            default: break;
        }
    }
    void applyAllParams() {
        for (ParamID id = PID_BYPASS; id <= PID_FREEZE; ++id) applyParam(id);
    }

    tresult PLUGIN_API process(ProcessData& data) override {
        if (data.processContext && (data.processContext->state & ProcessContext::kTempoValid))
            engine.setBpm(static_cast<float>(data.processContext->tempo));

        if (data.inputParameterChanges) {
            int32 count = data.inputParameterChanges->getParameterCount();
            for (int32 i = 0; i < count; ++i) {
                IParamValueQueue* queue = data.inputParameterChanges->getParameterData(i);
                if (!queue) continue;
                int32 points = queue->getPointCount();
                if (points <= 0) continue;
                int32 offset = 0;
                ParamValue value = 0;
                if (queue->getPoint(points - 1, offset, value) == kResultOk)
                    setParamNormalized(queue->getParameterId(), value);
            }
        }

        if (data.numInputs == 0 || data.numOutputs == 0 || data.numSamples == 0)
            return kResultOk;
        AudioBusBuffers& in = data.inputs[0];
        AudioBusBuffers& out = data.outputs[0];
        if (in.numChannels < 2 || out.numChannels < 2) return kResultOk;
        int32 n = data.numSamples;

        if (data.symbolicSampleSize == kSample64) {
            process64(in.channelBuffers64[0], in.channelBuffers64[1],
                      out.channelBuffers64[0], out.channelBuffers64[1], n);
        } else {
            if (bypass) {
                if (out.channelBuffers32[0] != in.channelBuffers32[0])
                    std::memcpy(out.channelBuffers32[0], in.channelBuffers32[0], n * sizeof(float));
                if (out.channelBuffers32[1] != in.channelBuffers32[1])
                    std::memcpy(out.channelBuffers32[1], in.channelBuffers32[1], n * sizeof(float));
            } else {
                engine.process(out.channelBuffers32[0], out.channelBuffers32[1],
                               in.channelBuffers32[0], in.channelBuffers32[1], n);
            }
        }
        out.silenceFlags = 0;
        return kResultOk;
    }

    tresult PLUGIN_API getState(IBStream* state) override {
        IBStreamer streamer(state, kLittleEndian);
        streamer.writeInt32(2); // version
        for (ParamID id = PID_BYPASS; id <= PID_FREEZE; ++id)
            streamer.writeDouble(plainValue(id));
        return kResultOk;
    }
    tresult PLUGIN_API setState(IBStream* state) override {
        IBStreamer streamer(state, kLittleEndian);
        int32 version = 0;
        if (!streamer.readInt32(version)) return kResultFalse;
        if (version == 1) {
            double intensity = 0, preset = 3, output = 0, byp = 0;
            if (!streamer.readDouble(intensity)) return kResultFalse;
            if (!streamer.readDouble(preset)) return kResultFalse;
            if (!streamer.readDouble(output)) return kResultFalse;
            if (!streamer.readDouble(byp)) return kResultFalse;
            setParamNormalized(PID_INTENSITY, getParameterObject(PID_INTENSITY)->toNormalized(intensity));
            setParamNormalized(PID_PRESET, getParameterObject(PID_PRESET)->toNormalized(preset));
            setParamNormalized(PID_OUTPUT, getParameterObject(PID_OUTPUT)->toNormalized(output));
            setParamNormalized(PID_BYPASS, byp > 0.5 ? 1.0 : 0.0);
            return kResultOk;
        }
        for (ParamID id = PID_BYPASS; id <= PID_FREEZE; ++id) {
            double v = 0;
            if (!streamer.readDouble(v)) return kResultFalse;
            Parameter* p = getParameterObject(id);
            if (p) setParamNormalized(id, p->toNormalized(v));
        }
        return kResultOk;
    }
    // controller state == processor state for a single-component plug-in
    tresult PLUGIN_API setComponentState(IBStream* state) override { return setState(state); }

    IPlugView* PLUGIN_API createView(const char* name) override {
        if (name && std::strcmp(name, ViewType::kEditor) == 0) {
            // FObject refcount starts at 1: the caller owns that ref.
            return new EgrinView(this);
        }
        return nullptr;
    }

private:
    void process64(double* inL, double* inR, double* outL, double* outR, int32 n) {
        const int32 kChunk = 1024;
        float bufInL[kChunk], bufInR[kChunk], bufOutL[kChunk], bufOutR[kChunk];
        for (int32 pos = 0; pos < n; pos += kChunk) {
            int32 m = std::min(kChunk, n - pos);
            if (bypass) {
                if (outL != inL) std::memcpy(outL + pos, inL + pos, m * sizeof(double));
                if (outR != inR) std::memcpy(outR + pos, inR + pos, m * sizeof(double));
                continue;
            }
            for (int32 i = 0; i < m; ++i) {
                bufInL[i] = static_cast<float>(inL[pos + i]);
                bufInR[i] = static_cast<float>(inR[pos + i]);
            }
            engine.process(bufOutL, bufOutR, bufInL, bufInR, m);
            for (int32 i = 0; i < m; ++i) {
                outL[pos + i] = bufOutL[i];
                outR[pos + i] = bufOutR[i];
            }
        }
    }

    egrin::EndlessGrin engine;
    double sampleRate = 48000.0;
    bool bypass = false;
};

const FUID EgrinEffect::uid(0xCA7A9C41, 0x5B7D4E02, 0x9A1F3C88, 0xD0E5B617);

double viewReadParam(void* plug, uint32_t id) {
    auto* a = static_cast<ViewAdapter*>(plug);
    return a->effect->plainValue(static_cast<ParamID>(id));
}
void viewWriteParam(void* plug, uint32_t id, double plain) {
    auto* a = static_cast<ViewAdapter*>(plug);
    EgrinEffect* e = a->effect;
    Parameter* p = e->getParameterObject(static_cast<ParamID>(id));
    if (!p) return;
    ParamValue norm = p->toNormalized(plain);
    e->beginEdit(static_cast<ParamID>(id));
    e->performEdit(static_cast<ParamID>(id), norm);
    e->setParamNormalized(static_cast<ParamID>(id), norm);
    e->endEdit(static_cast<ParamID>(id));
}

} // namespace

BEGIN_FACTORY_DEF("SEKITEI810", "", "")
    DEF_CLASS2(INLINE_UID_FROM_FUID(EgrinEffect::uid), PClassInfo::kManyInstances,
               kVstAudioEffectClass, "CATAPULT", 0, "Fx", "1.0.0",
               kVstVersionString, EgrinEffect::createInstance)
END_FACTORY
