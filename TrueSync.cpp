// TrueSync.cpp - VST2-versionen: kopplar kärnan (TrueSyncCore.h) och
// ljudmotorn (TrueSyncDSP.h) till värdprogrammet via VST2-gränssnittet.
//
// Fönstret finns i TrueSyncEditor.cpp och är detsamma som i VST3-versionen.
//
// Trådar:
//   - Ljudtråden anropar processReplacing. Där sker ingen allokering och inga lås.
#include "vst2.h"
#include "TrueSyncCore.h"

#include <cstdio>
#include <cstring>
#include <new>

#if defined(_WIN32)
  #define TRUESYNC_HAS_EDITOR 1
#else
  #define TRUESYNC_HAS_EDITOR 0
#endif

using namespace truesync;

namespace {

const VstInt32 kUniqueId = ('T' << 24) | ('r' << 16) | ('S' << 8) | 'y';
const VstInt32 kVersion = 1410;           // TrueSync 1.4.1

struct Plugin : Core
{
    AEffect effect;
    audioMasterCallback host = nullptr;
    ERect rect;

    void hostAutomate(int index, float value) override
    {
        if (host) host(&effect, audioMasterAutomate, index, 0, nullptr, value);
    }
    void hostBeginEdit(int index) override { if (host) host(&effect, audioMasterBeginEdit, index, 0, nullptr, 0.0f); }
    void hostEndEdit(int index) override { if (host) host(&effect, audioMasterEndEdit, index, 0, nullptr, 0.0f); }
    void hostStateChanged() override { if (host) host(&effect, audioMasterUpdateDisplay, 0, 0, nullptr, 0.0f); }
};

Plugin* fromEffect(AEffect* e) { return e ? static_cast<Plugin*>(e->object) : nullptr; }

// ---------------------------------------------------------------------------
// Ljudbehandling
// ---------------------------------------------------------------------------
void processBlock(Plugin* p, float** inputs, float** outputs, VstInt32 n, bool accumulate)
{
    if (!p || !outputs || !outputs[0] || n <= 0) return;
    const float* inL = inputs ? inputs[0] : nullptr;
    const float* inR = inputs ? inputs[1] : nullptr;
    if (p->host) { const VstTimeInfo* ti = reinterpret_cast<const VstTimeInfo*>(p->host(&p->effect, audioMasterGetTime, 0, kVstTempoValid, nullptr, 0.0f)); if (ti && (ti->flags & kVstTempoValid) && ti->tempo > 1.0) p->hostBpm.store(ti->tempo); }
    p->processAudio(inL, inR, outputs[0], outputs[1], n, accumulate);
}

void VSTCALLBACK_processReplacing(AEffect* e, float** in, float** out, VstInt32 n) { processBlock(fromEffect(e), in, out, n, false); }
void VSTCALLBACK_process(AEffect* e, float** in, float** out, VstInt32 n) { processBlock(fromEffect(e), in, out, n, true); }

// ---------------------------------------------------------------------------
// Parametrar
// ---------------------------------------------------------------------------
void setParameter(AEffect* e, VstInt32 index, float value)
{
    Plugin* p = fromEffect(e);
    if (!p) return;
    p->setParam(index, value);
}

float getParameter(AEffect* e, VstInt32 index)
{
    Plugin* p = fromEffect(e);
    if (!p || index < 0 || index >= kNumParams) return 0.0f;
    return p->params[index].load();
}

// ---------------------------------------------------------------------------
// Dispatcher: värdens kommandon till pluginet
// ---------------------------------------------------------------------------
VstIntPtr dispatcher(AEffect* e, VstInt32 opcode, VstInt32 index, VstIntPtr value, void* ptr, float opt)
{
    Plugin* p = fromEffect(e);
    if (!p) return 0;

    switch (opcode) {
    case effOpen: return 0;

    case effClose:
#if TRUESYNC_HAS_EDITOR
        editorClose(p);
#endif
        p->stopWork();
        delete p;
        return 0;

    case effSetSampleRate:
        p->prepare(opt);
        return 0;

    case effSetBlockSize: return 0;

    case effMainsChanged:
        if (!value) p->playing.store(false);
        return 0;

    case effGetParamName:
        if (ptr && index >= 0 && index < kNumParams) copyString((char*)ptr, kParamNames[index], 8);
        return 0;
    case effGetParamLabel:
        if (ptr && index >= 0 && index < kNumParams) copyString((char*)ptr, "", 8);
        return 0;
    case effGetParamDisplay:
        if (ptr && index >= 0 && index < kNumParams) {
            char buf[32];
            paramDisplayText(index, p->params[index].load(), buf, sizeof buf);
            copyString((char*)ptr, buf, 8);
        }
        return 0;
    case effCanBeAutomated:
        return (index >= 0 && index < kNumParams) ? 1 : 0;

    case effGetProgram: return 0;
    case effSetProgram: return 0;
    case effGetProgramName: if (ptr) copyString((char*)ptr, "TrueSync", 24); return 0;
    case effSetProgramName: return 0;
    case effGetProgramNameIndexed: if (ptr && index == 0) { copyString((char*)ptr, "TrueSync", 24); return 1; } return 0;

    case effGetChunk: {
        if (!ptr) return 0;
        const std::vector<unsigned char>& c = p->saveState();
        *static_cast<void**>(ptr) = (void*)c.data();
        return (VstIntPtr)c.size();
    }
    case effSetChunk:
        if (!ptr || value <= 0) return 0;
        if (!p->loadState(ptr, (size_t)value)) return 0;
        return 1;

    case effGetPlugCategory: return kPlugCategEffect;
    case effGetEffectName:
        if (ptr) copyString((char*)ptr, "TrueSync", 32);
        return 1;
    case effGetProductString:
        if (ptr) copyString((char*)ptr, "TrueSync Tempo Correction", 64);
        return 1;
    case effGetVendorString:
        if (ptr) copyString((char*)ptr, "2F Productions", 64);
        return 1;
    case effGetVendorVersion: return kVersion;
    case effGetVstVersion: return 2400;
    case effGetTailSize: return 0;

    case effCanDo: {
        const char* s = static_cast<const char*>(ptr);
        if (!s) return 0;
        return 0;
    }

#if TRUESYNC_HAS_EDITOR
    case effEditGetRect:
        if (ptr) *static_cast<ERect**>(ptr) = &p->rect;
        return 1;
    case effEditOpen:
        editorOpen(p, ptr);
        return 1;
    case effEditClose:
        editorClose(p);
        return 1;
    case effEditIdle: return 0;
#endif

    default: return 0;
    }
}

} // namespace

// ---------------------------------------------------------------------------
// Ingång: värden anropar denna funktion för att skapa pluginet
// ---------------------------------------------------------------------------
VST_EXPORT AEffect* VSTPluginMain(audioMasterCallback host)
{
    if (!host) return nullptr;
    if (host(nullptr, audioMasterVersion, 0, 0, nullptr, 0.0f) == 0) return nullptr;

    Plugin* p = new (std::nothrow) Plugin();
    if (!p) return nullptr;
    p->host = host;

    AEffect& e = p->effect;
    std::memset(&e, 0, sizeof(AEffect));
    e.magic = kEffectMagic;
    e.dispatcher = dispatcher;
    e.process = VSTCALLBACK_process;
    e.processReplacing = VSTCALLBACK_processReplacing;
    e.setParameter = setParameter;
    e.getParameter = getParameter;
    e.numPrograms = 1;
    e.numParams = kNumParams;
    e.numInputs = 2;
    e.numOutputs = 2;
    e.flags = effFlagsCanReplacing | effFlagsProgramChunks
#if TRUESYNC_HAS_EDITOR
            | effFlagsHasEditor
#endif
            ;
    e.object = p;
    e.uniqueID = kUniqueId;
    e.version = kVersion;
    e.initialDelay = 0;
    p->rect.top = 0; p->rect.left = 0;
    p->rect.bottom = (short)kEditorHeight; p->rect.right = (short)kEditorWidth;

    return &e;
}
