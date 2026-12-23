// TrueSyncVST3.cpp - VST3-versionen av TrueSync. Samma ljudmotor
// (TrueSyncDSP.h) och samma kärna (TrueSyncCore.h) som VST2-versionen;
// bara kopplingen till värdprogrammet skiljer sig.
//
// Byggs med Steinbergs VST 3 SDK (MIT-licens, se LICENSE-VST3-SDK.txt).
// Projekt sparas i samma format som VST2-versionen.
#include "TrueSyncCore.h"

#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/common/pluginview.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/vsttypes.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

// Egna, slumpade id-nummer för TrueSync VST3 (får aldrig ändras)
static const FUID kTrueSyncUid(0x8B1D63F7, 0x2E5A4C91, 0xB70F94C6, 0x5D3A81EE);

int32 stepCountFor(int index)
{
    return truesync::stepCount(index);
}

void toTChar(const char* in, TChar* out, int maxLen)
{
    int i = 0;
    for (; in && in[i] && i < maxLen - 1; ++i) out[i] = (TChar)(unsigned char)in[i];
    out[i] = 0;
}

void fromTChar(const TChar* in, char* out, int maxLen)
{
    int i = 0;
    for (; in && in[i] && i < maxLen - 1; ++i) out[i] = (in[i] < 128) ? (char)in[i] : '?';
    out[i] = 0;
}

class TTParameter : public Parameter
{
public:
    TTParameter(int index)
    {
        toTChar(truesync::kLongNames[index], info.title, 128);
        toTChar(truesync::kParamNames[index], info.shortTitle, 128);
        info.id = (ParamID)index;
        info.stepCount = stepCountFor(index);
        info.defaultNormalizedValue = truesync::defaultParam(index);
        info.unitId = kRootUnitId;
        info.flags = ParameterInfo::kCanAutomate | (info.stepCount > 0 ? ParameterInfo::kIsList : 0);
        valueNormalized = info.defaultNormalizedValue;
    }

    void toString(ParamValue normValue, String128 string) const override
    {
        char buf[64];
        truesync::paramDisplayText((int)info.id, (float)normValue, buf, sizeof buf);
        toTChar(buf, string, 128);
    }

    bool fromString(const TChar* string, ParamValue& normValue) const override
    {
        char buf[64];
        fromTChar(string, buf, sizeof buf);
        float v;
        if (!truesync::paramFromText((int)info.id, buf, v)) return false;
        normValue = v;
        return true;
    }
};

const ParamID kBypassId = 1000;

class TrueSyncVst3 : public SingleComponentEffect, public truesync::Core
{
public:
    static FUnknown* createInstance(void*) { return (IAudioProcessor*)new TrueSyncVst3; }

    tresult PLUGIN_API initialize(FUnknown* context) override
    {
        const tresult r = SingleComponentEffect::initialize(context);
        if (r != kResultOk) return r;
        addAudioInput(STR16("Stereo In"), SpeakerArr::kStereo);
        addAudioOutput(STR16("Stereo Out"), SpeakerArr::kStereo);
        for (int i = 0; i < truesync::kNumParams; ++i) parameters.addParameter(new TTParameter(i));
        parameters.addParameter(STR16("Bypass"), nullptr, 1, 0.0, ParameterInfo::kCanAutomate | ParameterInfo::kIsBypass, kBypassId);
        return kResultOk;
    }

    tresult PLUGIN_API terminate() override { stopWork(); return SingleComponentEffect::terminate(); }

    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
                                          SpeakerArrangement* outputs, int32 numOuts) override
    {
        if (numIns == 1 && numOuts == 1 && inputs[0] == SpeakerArr::kStereo && outputs[0] == SpeakerArr::kStereo)
            return SingleComponentEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
        return kResultFalse;
    }

    tresult PLUGIN_API canProcessSampleSize(int32 symbolicSampleSize) override
    {
        return symbolicSampleSize == kSample32 ? kResultTrue : kResultFalse;
    }

    tresult PLUGIN_API setupProcessing(ProcessSetup& setup) override
    {
        prepare(setup.sampleRate);
        return SingleComponentEffect::setupProcessing(setup);
    }

    tresult PLUGIN_API setActive(TBool state) override
    {
        if (!state) playing.store(false);
        return SingleComponentEffect::setActive(state);
    }

    uint32 PLUGIN_API getLatencySamples() override { return 0; }

    tresult PLUGIN_API process(ProcessData& data) override
    {
        if (IParameterChanges* changes = data.inputParameterChanges) {
            const int32 count = changes->getParameterCount();
            for (int32 i = 0; i < count; ++i) {
                IParamValueQueue* q = changes->getParameterData(i);
                if (!q) continue;
                const int32 points = q->getPointCount();
                int32 offset = 0;
                ParamValue value = 0.0;
                if (points > 0 && q->getPoint(points - 1, offset, value) == kResultTrue) {
                    if (q->getParameterId() == kBypassId) {
                        bypass_ = value >= 0.5;   // ljudet går ändå igenom oförändrat; bypass tystar uppspelningen
                        if (Parameter* bp = parameters.getParameter(kBypassId)) bp->setNormalized(value);
                    }
                    else setParam((int)q->getParameterId(), (float)value);
                }
            }
        }
        if (data.processContext && (data.processContext->state & ProcessContext::kTempoValid) && data.processContext->tempo > 1.0) hostBpm.store(data.processContext->tempo);
        if (data.numSamples <= 0 || data.numOutputs < 1 || !data.outputs) return kResultOk;
        AudioBusBuffers& out = data.outputs[0];
        if (out.numChannels < 1 || !out.channelBuffers32) return kResultOk;

        const float* inL = nullptr;
        const float* inR = nullptr;
        if (data.numInputs > 0 && data.inputs && data.inputs[0].numChannels > 0 && data.inputs[0].channelBuffers32) {
            inL = data.inputs[0].channelBuffers32[0];
            inR = data.inputs[0].numChannels > 1 ? data.inputs[0].channelBuffers32[1] : inL;
        }
        float* outL = out.channelBuffers32[0];
        float* outR = out.numChannels > 1 ? out.channelBuffers32[1] : nullptr;
        const int32 n = data.numSamples;
        if (bypass_) playing.store(false);
        processAudio(inL, inR, outL, outR, n, false);
        out.silenceFlags = 0;
        return kResultOk;
    }

    tresult PLUGIN_API getState(IBStream* state) override
    {
        if (!state) return kInvalidArgument;
        const std::vector<unsigned char>& c = saveState();
        int32 written = 0;
        if (state->write((void*)c.data(), (int32)c.size(), &written) != kResultOk || written != (int32)c.size()) return kResultFalse;
        unsigned char tail[8] = { 'T', 'S', 'b', 'y', 0, 0, 0, 0 };
        tail[4] = bypass_ ? 1 : 0;
        return state->write(tail, 8, &written) == kResultOk && written == 8 ? kResultOk : kResultFalse;
    }

    tresult PLUGIN_API setState(IBStream* state) override
    {
        if (!state) return kInvalidArgument;
        std::vector<unsigned char> data;
        std::vector<unsigned char> rb(65536);
        unsigned char* buf = rb.data();
        for (;;) {
            int32 got = 0;
            if (state->read(buf, (int32)rb.size(), &got) != kResultOk || got <= 0) break;
            data.insert(data.end(), buf, buf + got);
            if (data.size() > (size_t)256 << 20) break;
        }
        if (!loadState(data.data(), data.size())) return kResultFalse;
        bool bp = false;
        // Bypass-svansen ligger alltid sist (A/B-data ligger mellan parametrarna och svansen)
        if (data.size() >= (size_t)24 && std::memcmp(&data[data.size() - 8], "TSby", 4) == 0) bp = data[data.size() - 4] != 0;
        bypass_ = bp;
        SingleComponentEffect::setParamNormalized(kBypassId, bp ? 1.0 : 0.0);
        for (int i = 0; i < truesync::kNumParams; ++i) SingleComponentEffect::setParamNormalized((ParamID)i, params[i].load());
        return kResultOk;
    }

    tresult PLUGIN_API setParamNormalized(ParamID id, ParamValue value) override
    {
        const tresult r = SingleComponentEffect::setParamNormalized(id, value);
        if (id == kBypassId) bypass_ = value >= 0.5;
        else setParam((int)id, (float)value);
        return r;
    }

    void hostAutomate(int index, float value) override
    {
        SingleComponentEffect::setParamNormalized((ParamID)index, value);
        EditController::performEdit((ParamID)index, value);
    }
    void hostBeginEdit(int index) override { EditController::beginEdit((ParamID)index); }
    void hostEndEdit(int index) override { EditController::endEdit((ParamID)index); }
    void hostStateChanged() override { setDirty(true); }

    IPlugView* PLUGIN_API createView(FIDString name) override;

private:
    bool bypass_ = false;
};

// Fönstret: samma GDI+-fönster som i VST2-versionen
class TrueSyncView : public CPluginView
{
public:
    explicit TrueSyncView(truesync::Core* core) : CPluginView(nullptr), core_(core)
    {
        rect = ViewRect(0, 0, truesync::kEditorWidth, truesync::kEditorHeight);
    }
    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override
    {
#if defined(_WIN32)
        return (type && std::strcmp(type, kPlatformTypeHWND) == 0) ? kResultTrue : kResultFalse;
#else
        (void)type;
        return kResultFalse;
#endif
    }
    tresult PLUGIN_API attached(void* parent, FIDString type) override
    {
        if (isPlatformTypeSupported(type) != kResultTrue) return kResultFalse;
        const tresult r = CPluginView::attached(parent, type);
#if defined(_WIN32)
        truesync::editorOpen(core_, parent);
#endif
        return r;
    }
    tresult PLUGIN_API removed() override
    {
#if defined(_WIN32)
        truesync::editorClose(core_);
#endif
        return CPluginView::removed();
    }
    tresult PLUGIN_API canResize() override { return kResultFalse; }
private:
    truesync::Core* core_;
};

IPlugView* PLUGIN_API TrueSyncVst3::createView(FIDString name)
{
#if defined(_WIN32)
    if (name && std::strcmp(name, ViewType::kEditor) == 0) return new TrueSyncView(this);
#else
    (void)name;
#endif
    return nullptr;
}

} // namespace

BEGIN_FACTORY_DEF("2F Productions", "https://2f.se", "mailto:info@2f.se")

    DEF_CLASS2(INLINE_UID_FROM_FUID(kTrueSyncUid),
               PClassInfo::kManyInstances,
               kVstAudioEffectClass,
               "TrueSync",
               0,
               "Fx|Tools",
               "1.3.0",
               kVstVersionString,
               TrueSyncVst3::createInstance)

END_FACTORY
