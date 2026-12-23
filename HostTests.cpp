// HostTests.cpp - låtsas vara en VST2-värd (som Live): ljud, mall, export, projekt, och på Windows även fönstret med musen.
#if defined(_WIN32)
  #include <windows.h>
  #include <shlobj.h>
#endif
#include "vst2.h"
#define main testMain
#include "TrueSyncTests.cpp"
#undef main
#include "TrueSyncCore.h"
VST_EXPORT AEffect* VSTPluginMain(audioMasterCallback host);
static int g_begin = 0, g_end = 0, g_auto = 0;
static VstIntPtr host(AEffect*, VstInt32 op, VstInt32, VstIntPtr, void*, float) { if (op == audioMasterVersion) return 2400; if (op == audioMasterBeginEdit) ++g_begin; if (op == audioMasterEndEdit) ++g_end; if (op == audioMasterAutomate) ++g_auto; return 0; }
static VstIntPtr oldHost(AEffect*, VstInt32, VstInt32, VstIntPtr, void*, float) { return 0; }
static const std::string D = std::string("hosttest \xC3\xA5\xC3\xA4\xC3\xB6") + kSlash;      // mapp med åäö

int main()
{
    makeFolder(D.substr(0, D.size() - 1)); makeFolder(D + "TrueSync 118 BPM"); makeFolder(D + "TrueSync 119 BPM");
    const Song s = song(0, 118, 120, 6, 21); { auto w = encodeWav24(s.drums, 1); writeFile(D + "Trummor.wav", w.data(), w.size()); }
    Audio org; org.channels = 2; org.l.resize(s.drums.l.size()); org.r = org.l; for (size_t i = 0; i < org.l.size(); ++i) { org.l[i] = (float)(0.3 * std::sin(i * 0.031) + 0.2 * std::sin(i * 0.047)); org.r[i] = (float)(0.3 * std::sin(i * 0.031 + 1)); } { auto w = encodeWav24(org, 1); writeFile(D + "Orgel.wav", w.data(), w.size()); }
    { // hela arbetsgången
        Core c; check(c.loadDrums(D + "Trummor.wav"), "trumsparet laddas"); c.waitForWork(); check(c.grid.valid() && c.newBpm > 110 && c.newBpm < 126, "grid och foreslaget BPM"); c.setParam(kParamBpm, bpmNorm(c.newBpm)); c.addTracks({ D + "Orgel.wav", D + "Orgel.wav", D + "finns inte.wav" }); check(c.tracks.size() == 3, "samma spar laggs inte till tva ganger");
        c.setParam(kParamHumanize, 0.2f); check(c.saveGridFile(D + "mall.grid"), "mallen sparas");
        check(c.applyAll() && !c.applyAll(), "APPLY startar, bara ett jobb i taget"); c.waitForWork(); check(c.tracks[0].state == kDone && c.tracks[1].state == kDone && c.tracks[2].state == kError, "tva spar sparade, det saknade sparet ger fel"); check(c.tracks[0].used == kModeSplice && c.tracks[1].used == kModeSmooth, "AUTO: trummor SPLICE, orgel SMOOTH");
        std::vector<unsigned char> f; readFile(c.outFolder + kSlash + "Trummor.wav", f); check(f.size() > 44 && rdLE(&f[24], 4) == 44100 && rdLE(&f[34], 2) == 24, "filen ar 44,1 kHz 24 bitar"); const AudioPtr a = decodeAudioFile(f.data(), f.size()), b = loadAudio(c.outFolder + kSlash + "Orgel.wav"); check(a && b && a->frames() == b->frames(), "sparen blir exakt lika langa");
        { std::vector<unsigned char> o; readFile(D + "Trummor.wav", o); const auto w = encodeWav24(s.drums, 1); check(o == w, "originalet ar ororort"); }
        // mallen i en ny instans, utan trumspåret: samma resultat bit för bit
        Core k; check(k.loadGridFile(D + "mall.grid") && k.grid.valid() && k.key() == c.key(), "mallen oppnas i en ny instans"); const Plan p1 = c.plan(), p2 = k.plan(); bool same = p1.splices.size() == p2.splices.size() && p1.startOffset == p2.startOffset; for (size_t i = 0; same && i < p1.splices.size(); ++i) same = p1.splices[i].dst == p2.splices[i].dst && p1.splices[i].to == p2.splices[i].to && p1.splices[i].from == p2.splices[i].from; check(same && p1.splices.size() > 50, "exakt samma skarvpunkter fran mallen");
        k.addTracks({ D + "Trummor.wav" }); k.cycleMode(0); k.applyAll(); k.waitForWork(); std::vector<unsigned char> f2; readFile(k.outFolder + kSlash + "Trummor 2.wav", f2); check(f2 == f, "sparet blir identiskt via mallen, inget skrivs over");
        // projekt
        const auto st = c.saveState(); Core q; check(q.loadState(st.data(), st.size()) && q.key() == c.key() && q.tracks.size() == 3 && q.drumIndex == 0, "projektet sparas och oppnas"); q.reloadDrums(); q.waitForWork(); check(q.drums && q.status == "Ready.", "vagformen lases in igen"); { const Plan p3 = q.plan(); check(p3.splices.size() == p1.splices.size() && p3.splices.back().dst == p1.splices.back().dst, "skarvpunkterna finns i projektet"); }
        bool crash = false; for (size_t n = 0; n < st.size(); n += 97) { Core z; crash = crash || z.loadState(st.data(), n); } check(!crash, "trasiga projekt avvisas");
        // redigering
        const size_t nb = c.grid.beats.size(); const double bp = stats(c.grid).avg; const uint64_t k0 = c.key(); c.reshape(Core::kOpDouble); check(std::fabs(stats(c.grid).avg - 2 * bp) < 1.5 && std::fabs(c.newBpm - 2 * c.settings().bpm) < 0.01, "x2"); c.reshape(Core::kOpHalf); check(std::fabs(stats(c.grid).avg - bp) < 0.8, "/2"); c.undoEdit(); c.undoEdit(); check(c.grid.beats.size() == nb && c.key() == k0, "UNDO");
        c.reshape(Core::kOpShift); c.undoEdit(); c.deleteBeat(20); check(c.grid.beats.size() == nb - 1, "DELETE"); c.undoEdit(); c.addBeat(0.5 * (c.grid.beats[20].src + c.grid.beats[21].src)); check(c.grid.beats.size() == nb + 1 && c.grid.beats[21].kind == kUser, "ADD"); c.undoEdit(); c.remember(); c.moveBeat(20, c.grid.beats[20].src + 1e9); bool mono = true; for (size_t i = 1; i < c.grid.beats.size(); ++i) mono = mono && c.grid.beats[i].src > c.grid.beats[i - 1].src; check(mono, "ett slag kan inte dras forbi nasta"); c.undoEdit(); c.setOne(9); c.undoEdit(); check(c.key() == k0, "UNDO ger tillbaka allt");
        { // TEMPO
            const int one = c.grid.one; const int i = c.addTempo(16, 32, 112.0); check(i == 0 && c.grid.tempo.size() == 1 && c.grid.tempo[0].at[1] == 18 && c.grid.tempo[0].at[2] == 30, "TEMPO: ny andring med halvtakts overgangar"); check(c.addTempo(20, 40, 110) < 0 && c.addTempo(40, 56, 125) == 1 && c.addTempo(28, 60, 1) < 0, "TEMPO: andringar kan inte ligga ovanpa varandra"); check(c.key() != k0, "TEMPO: spelas och exporteras om");
            c.moveTempoPoint(0, 1, 99); c.moveTempoPoint(0, 3, 99); check(c.grid.tempo[0].at[1] == 29.5 && c.grid.tempo[0].at[3] == 40, "TEMPO: punkterna gar inte forbi varandra"); c.setTempoBpm(0, 5000); check(c.grid.tempo[0].bpm < 200, "TEMPO: rimliga granser"); c.setTempoBpm(0, 112);
            const double src = c.srcOfBeat(c.grid, 16); c.deleteBeat(one + 5); check(std::fabs(c.srcOfBeat(c.grid, c.grid.tempo[0].at[0]) - src) < 0.3 * kRate && c.grid.tempo[0].at[0] == 15, "TEMPO: foljer musiken nar ett slag tas bort"); c.undoEdit(); c.setOne(one + 2); check(c.grid.tempo[0].at[0] == 14, "TEMPO: foljer musiken nar ettan flyttas"); c.undoEdit();
            check(c.saveGridFile(D + "tempo.grid"), "TEMPO: mallen sparas"); Core k3; check(k3.loadGridFile(D + "tempo.grid") && k3.key() == c.key() && k3.grid.tempo.size() == 2 && k3.plan().splices.size() == c.plan().splices.size(), "TEMPO: mallen ger samma linje och skarvar"); const auto st2 = c.saveState(); Core k4; check(k4.loadState(st2.data(), st2.size()) && k4.key() == c.key(), "TEMPO: sparas i projektet");
            c.removeTempo(1); c.removeTempo(0); check(c.grid.tempo.empty(), "TEMPO: DELETE");
        }
        c.applyAll(); c.cancel.store(true); c.waitForWork(); check(!c.busy.load(), "STOP");
    }
    check(!VSTPluginMain(nullptr) && !VSTPluginMain(oldHost), "for gammal vard: skapas inte");
    AEffect* e = VSTPluginMain(host); check(e && e->numInputs == 2 && e->numOutputs == 2 && e->numParams == kNumParams && e->initialDelay == 0, "stereoeffekt utan fordrojning"); char nm[64] = {}; e->dispatcher(e, effGetEffectName, 0, 0, nm, 0); check(!std::strcmp(nm, "TrueSync"), "namnet TrueSync"); Core* core = nullptr;
    for (int i = 0; i < kNumParams; ++i) check(std::strlen(kParamNames[i]) < 8, "parameternamn far plats");
    e->dispatcher(e, effSetSampleRate, 0, 0, nullptr, 48000.0f); e->dispatcher(e, effMainsChanged, 0, 1, nullptr, 0); std::vector<float> in(480), l(480), r(480); for (int i = 0; i < 480; ++i) in[i] = (float)std::sin(i * 0.05);
    float* a[2] = { in.data(), in.data() }; float* b[2] = { l.data(), r.data() }; e->processReplacing(e, a, b, 480); check(l == in && r == in, "sparets ljud gar igenom ororort"); e->processReplacing(e, nullptr, b, 480); check(l[100] == 0, "inga ingangar: tyst");
#if defined(_WIN32)
    HWND w = CreateWindowExW(0, L"STATIC", L"host", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 1300, 790, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    ERect* er = nullptr; e->dispatcher(e, effEditGetRect, 0, 0, &er, 0); check(er && er->right == kEditorWidth && er->bottom == kEditorHeight, "fonstrets storlek"); e->dispatcher(e, effEditOpen, 0, 0, w, 0); HWND p = GetWindow(w, GW_CHILD); check(p != nullptr, "fonstret oppnas"); (void)core;
    auto pump = [&](int ms) { const DWORD t0 = GetTickCount(); MSG m; while (GetTickCount() - t0 < (DWORD)ms) { if (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } else Sleep(5); } };
    auto P = [](int x, int y) { return MAKELPARAM(x, y); }; auto click = [&](int x, int y) { SendMessageW(p, WM_LBUTTONDOWN, MK_LBUTTON, P(x, y)); SendMessageW(p, WM_LBUTTONUP, 0, P(x, y)); }; auto v = [&](int i) { return e->getParameter(e, i); };
    auto drag = [&](int x0, int y0, int x1, int y1) { SendMessageW(p, WM_LBUTTONDOWN, MK_LBUTTON, P(x0, y0)); SendMessageW(p, WM_MOUSEMOVE, MK_LBUTTON, P((x0 + x1) / 2, (y0 + y1) / 2)); SendMessageW(p, WM_MOUSEMOVE, MK_LBUTTON, P(x1, y1)); SendMessageW(p, WM_LBUTTONUP, 0, P(x1, y1)); };
    auto state = [&](Core& c) { void* d = nullptr; const VstIntPtr n = e->dispatcher(e, effGetChunk, 0, 0, &d, 0); return c.loadState(d, (size_t)n); };
    auto loud = [&](int blocks) { double s2 = 0; for (int k = 0; k < blocks; ++k) { e->processReplacing(e, nullptr, b, 480); for (float x : l) s2 += x * x; } return s2; };
    pump(100);
    { // släpp trumspåret på fönstret som från Utforskaren
        wchar_t cwd[512]; GetCurrentDirectoryW(512, cwd); const std::wstring f = std::wstring(cwd) + L"\\" + utf8w(D + "Trummor.wav"), f2 = std::wstring(cwd) + L"\\" + utf8w(D + "Orgel.wav");
        auto drop = [&](const std::wstring& q, int x, int y) { const size_t n = sizeof(DROPFILES) + (q.size() + 2) * 2; HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, n); DROPFILES* d = (DROPFILES*)GlobalLock(h); d->pFiles = sizeof(DROPFILES); d->pt.x = x; d->pt.y = y; d->fWide = TRUE; std::memcpy((char*)d + sizeof(DROPFILES), q.c_str(), q.size() * 2); GlobalUnlock(h); SendMessageW(p, WM_DROPFILES, (WPARAM)h, 0); };
        drop(f, 600, 300); Core c; for (int i = 0; i < 100; ++i) { pump(100); if (state(c) && c.grid.valid()) break; } pump(300); check(c.grid.valid() && c.drumIndex == 0, "slapp trumsparet pa GRID"); drop(f2, 800, 600); pump(100); check(state(c) && c.tracks.size() == 2, "slapp fler spar pa TRACKS"); }
    check(bpmOf(v(kParamBpm)) > 110 && bpmOf(v(kParamBpm)) < 126, "BPM stalls in efter trumsparet"); { Core c; state(c); check(std::fabs(bpmOf(v(kParamBpm)) - stats(c.grid).avg) < 0.006, "foreslaget BPM har tva decimaler"); } const double b0 = bpmOf(v(kParamBpm));
    drag(86, 545, 86, 525); check(bpmOf(v(kParamBpm)) == std::floor(b0 + 5.5), "dra i BPM: hela tal"); SendMessageW(p, WM_LBUTTONDBLCLK, MK_LBUTTON, P(86, 545)); check(bpmOf(v(kParamBpm)) == std::floor(b0 + 0.5), "dubbelklick: narmaste hela BPM"); click(170, 545); check(bpmOf(v(kParamBpm)) == b0, "AVERAGE: tillbaka till medeltempot"); SendMessageW(p, WM_LBUTTONDBLCLK, MK_LBUTTON, P(86, 545));
    drag(262, 545, 262, 495); check(std::fabs(v(kParamTighten) - 0.2f) < 1e-4, "TIGHTEN"); drag(350, 545, 350, 420); check(std::fabs(v(kParamHumanize) - 0.5f) < 1e-4, "HUMANIZE"); click(348, 471); check(barOf(v(kParamBar)) == 3, "BEATS PER BAR"); click(412, 471);
    click(560, 107); pump(80); { Core c0, c1; state(c0); const Beat* q = nullptr; int x = -1;   // två takter syns: hitta ett taktslag och dra det
        const double pp = 8 * 60 / stats(c0.grid).avg * kRate / 1204; for (auto& z : c0.grid.beats) { const double xx = 38 + z.src / pp; if (z.kind == kFound && xx > 300 && xx < 900) { q = &z; x = (int)std::floor(xx + 0.5); break; } } check(q != nullptr, "taktslag syns i 2 BARS");
        if (q) { const double src = q->src; SendMessageW(p, WM_KEYDOWN, VK_MENU, 0); drag(x, 250, x + 40, 250); state(c1); int us = 0; double d = 1e9; for (auto& z : c1.grid.beats) if (z.kind == kUser) { ++us; d = z.src - src; } char t[120]; std::snprintf(t, sizeof t, "dra ett taktslag: %d flyttat, %.0f samplingar (40 px = %.0f)", us, d, 40 * pp); check(us == 1 && std::fabs(d - 40 * pp) < 8 * pp, t); click(476, 411); Core c2; state(c2); check(c2.key() == c0.key(), "UNDO i fonstret");
            // TEMPO med musen: hela låten syns, punkternas lägen räknas ut
            click(x, 250); click(556, 411); pump(60); Core t1; state(t1); check(t1.grid.tempo.size() == 1, "TEMPO-knappen lagger in en andring"); click(442, 107); pump(60);
            if (t1.grid.tempo.size() == 1) {
                const double base = t1.settings().bpm, all = (double)t1.grid.length / 1204; auto PX = [&](Core& q2, int k) { return (int)std::floor(38 + q2.srcOfBeat(q2.grid, q2.grid.tempo[0].at[k]) / all + 0.5); }; auto PY = [&](Core& q2, double v2) { const double hi = std::max(base, q2.grid.tempo[0].bpm), lo = std::min(base, q2.grid.tempo[0].bpm); return (int)std::floor(193 + 37 + (hi + 1.4 - v2) * std::min(18.0, 128.0 / (hi - lo + 3.6)) + 0.5); };
                const double b1 = t1.grid.tempo[0].bpm; check(std::fabs(b1 * 5 - std::floor(b1 * 5 + 0.5)) < 1e-6, "TEMPO: jamna steg om 0,2"); const int mx = (PX(t1, 1) + PX(t1, 2)) / 2, my = PY(t1, b1); drag(mx, my, mx, my + 18); Core t2; state(t2); check(std::fabs(t2.grid.tempo[0].bpm - (b1 - 1)) < 1e-6, "TEMPO: dra linjen 1 BPM ner");
                const int ax = PX(t2, 3), ay = PY(t2, base); drag(ax, ay, ax + 30, ay); Core t3; state(t3); const double a3 = t3.grid.tempo[0].at[3]; check(a3 > t2.grid.tempo[0].at[3] && a3 * 2 == std::floor(a3 * 2) && t3.grid.tempo[0].bpm == t2.grid.tempo[0].bpm, "TEMPO: dra en punkt i sidled, 1/8");
                click(476, 411); Core t4; state(t4); check(t4.grid.tempo[0].at[3] == t2.grid.tempo[0].at[3], "TEMPO: UNDO"); click(PX(t4, 1), PY(t4, t4.grid.tempo[0].bpm)); click(180, 411); Core t5; state(t5); check(t5.grid.tempo.empty() && t5.grid.beats.size() == t4.grid.beats.size(), "TEMPO: DELETE tar bort andringen, inte ett taktslag"); check(t5.key() == c0.key(), "TEMPO: utan andring ar allt som forut"); } click(560, 107); pump(60); } }
    click(148, 107); double s2 = 0; for (int i = 0; i < 100 && s2 < 1; ++i) { pump(50); s2 += loud(10); } check(s2 > 1, "PLAY: originalet hors"); click(300, 107); pump(1500); check(v(kParamSynced) == 1 && loud(100) > 1, "SYNCED: det rattade hors"); click(366, 107); check(v(kParamClick) == 1, "CLICK"); pump(200); double mx = 0; for (int i = 0; i < 300; ++i) { loud(1); for (float x : l) mx = std::max(mx, (double)std::fabs(x)); } check(mx < 1.35, "CLICK ar mjukt"); click(148, 107); pump(50); loud(5); check(loud(5) == 0, "PLAY av: tyst");
    click(1122, 471); Core cc; for (int i = 0; i < 300; ++i) { pump(100); state(cc); if (!cc.outFolder.empty()) break; } check(!cc.outFolder.empty(), "APPLY fran fonstret"); click(1000, 548); click(100, 30); pump(60); SendMessageW(p, WM_MOUSEWHEEL, MAKEWPARAM(0, (WORD)-240), 0); pump(60); click(100, 30); pump(60);
    check(g_begin == g_end && g_begin > 8 && g_auto > 8, "varje andring borjar och slutar (automation)"); for (int i = 0; i < 5; ++i) { e->dispatcher(e, effEditClose, 0, 0, nullptr, 0); e->dispatcher(e, effEditOpen, 0, 0, w, 0); pump(40); } check(GetWindow(w, GW_CHILD) != nullptr, "oppna och stanga flera ganger");
#endif
    e->dispatcher(e, effMainsChanged, 0, 0, nullptr, 0); e->dispatcher(e, effClose, 0, 0, nullptr, 0);
    std::printf("%s (%d fel)\n", fails ? "FAILED" : "OK", fails); return fails ? 1 : 0;
}
