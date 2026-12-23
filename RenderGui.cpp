// RenderGui.cpp - ritar fönstret till PNG med samma kod som pluginet, med ett påhittat trumspår.
#define main testMain
#include "TrueSyncTests.cpp"
#undef main
#include "TrueSyncCore.h"

int main()
{
    Song s = song(0, 118, 200, 7, 11); makeFolder("demo"); const char* nm[6] = { "Drums", "Bass", "Vocals", "Organ", "Guitar", "Backing vocals" };
    for (int i = 0; i < 6; ++i) { const auto w = encodeWav24(s.drums, 1); writeFile(std::string("demo") + kSlash + nm[i] + ".wav", w.data(), w.size()); }
    bool ok = true; auto c = std::make_unique<Core>();
    ok &= editorRenderPng(c.get(), L"TrueSync_start.png", RenderView());
    c->loadDrums(std::string("demo") + kSlash + "Drums.wav"); c->waitForWork(); c->setParam(kParamBpm, bpmNorm(c->newBpm));
    std::vector<std::string> t; for (int i = 1; i < 6; ++i) t.push_back(std::string("demo") + kSlash + nm[i] + ".wav"); c->addTracks(t);
    RenderView v; v.hoverX = 176; v.hoverY = 107; ok &= editorRenderPng(c.get(), L"TrueSync_song.png", v);
    { int b = 0; while (c->grid.beats[(size_t)b].src < 30 * kRate) ++b; c->moveBeat(b, c->grid.beats[(size_t)b].src + 900); for (size_t i = 0; i < c->grid.hits.size(); ++i) { int q; double f, k, ms; if (c->grid.hits[i].src > 31 * kRate && offGrid(c->grid, c->grid.hits[i], q, f, k, ms)) { c->grid.hits[i].src += 1000; c->toggleHit((int)i + 4); c->moveHit((int)i + 4, c->grid.hits[i + 4].src + 900, false); v.hit = (int)i + 4; break; } }
      v.hoverX = 262; v.hoverY = 545; v.from = 29 * kRate; v.perPixel = 5 * kRate / 1204; v.select = b; ok &= editorRenderPng(c.get(), L"TrueSync_edit.png", v); }
    c->setParam(kParamHumanize, 0.3f); c->setParam(kParamTighten, 0.5f); c->cycleMode(3); c->cycleMode(3); c->toggleMute(2); c->cycleLevel(4); c->cycleLevel(5); c->cycleLevel(5); c->setParam(kParamSynced, 1); for (int i = 0; i < 9000 && !c->allSynced(); ++i) { c->pumpSync(false); std::this_thread::sleep_for(std::chrono::milliseconds(5)); } c->pumpSync(false);
    v.hoverX = 1120; v.hoverY = 471; v.select = -1; ok &= editorRenderPng(c.get(), L"TrueSync_synced.png", v);
    c->setParam(kParamSynced, 0); c->setParam(kParamHumanize, 0); c->setParam(kParamTighten, 0); { const double o = refBeat(c->grid, c->settings()) - c->grid.one; c->addTempoPoint(-1, 80 + o); c->addTempoPoint(0, 84 + o); c->setTempoBpm(1, 115.2); c->addTempoPoint(1, 100 + o); c->addTempoPoint(2, 104 + o); c->setTempoBpm(3, c->settings().bpm); c->setTempoCurve(0, 3); c->setTempoCurve(2, -3); c->setLoop(88 + o, 96 + o, true); RenderView q; q.tempo = 1; q.hoverX = 830; q.hoverY = 230; q.from = c->srcOfBeat(c->grid, 75 + o); q.perPixel = 19 * kRate / 1204; ok &= editorRenderPng(c.get(), L"TrueSync_tempo.png", q); }
    RenderView b; b.backLang = 0; ok &= editorRenderPng(c.get(), L"TrueSync_back_eng.png", b); b.backLang = 1; ok &= editorRenderPng(c.get(), L"TrueSync_back_swe.png", b);
    for (int i = 0; i < 6; ++i) { removeFile(std::string("demo") + kSlash + nm[i] + ".wav"); }   // bara bilderna sparas
    std::printf("render %s\n", ok ? "ok" : "FAILED"); return ok ? 0 : 1;
}
