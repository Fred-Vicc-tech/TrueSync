// TrueSyncTests.cpp - provar ljudmotorn på påhittade spår där slagens lägen är kända
#include "TrueSyncDSP.h"
#include <random>
using namespace truesync;
static int fails = 0;
static void check(bool ok, const char* n) { std::printf("%s  %s\n", ok ? "PASS" : "FAIL", n); std::fflush(stdout); if (!ok) ++fails; }

struct Song { Audio drums; std::vector<double> beats, mids; };
static void add(std::vector<float>& x, double at, int kind, double g, std::mt19937& r)
{
    std::uniform_real_distribution<double> u(-1, 1); const long long a = (long long)at;
    const int n = (int)(kRate * (kind == 0 ? 0.35 : kind == 1 ? 0.3 : 0.08)); double hp = 0, pv = 0;
    for (int i = 0; i < n && a + i < (long long)x.size(); ++i) {
        const double t = i / kRate, nz = u(r); hp = 0.85 * (hp + nz - pv); pv = nz; double v = 0;
        if (kind == 0) v = std::exp(-t * 11) * std::sin(2 * kPi * (50 * t + 2.2 * (1 - std::exp(-t * 45)))) + 0.25 * nz * std::exp(-t * 400);
        if (kind == 1) v = 0.5 * std::exp(-t * 20) * std::sin(2 * kPi * 190 * t) + 0.5 * nz * std::exp(-t * 16);
        if (kind == 2) v = 0.6 * hp * std::exp(-t * 60);
        if (a + i >= 0) x[(size_t)(a + i)] += (float)(g * v);
    }
}
// mode 0 = rock med drift och slarviga slag, 1 = shuffle, 2 = med 8 slags break, 3 = snabb punk
static Song song(int mode, double bpm, int beats, double jitterMs, unsigned seed)
{
    Song s; std::mt19937 r(seed); std::normal_distribution<double> nd(0, 1);
    double t = 0.37 * kRate;
    for (int i = 0; i < beats; ++i) { s.beats.push_back(t + jitterMs * 1e-3 * kRate * nd(r)); const double b = bpm * (1 + 0.025 * std::sin(i * 0.05) + 0.00015 * i); t += 60 / b * kRate; }
    s.drums.channels = 1; s.drums.l.assign((size_t)(t + kRate), 0.0f); std::vector<float>& x = s.drums.l;
    for (int i = 0; i < beats; ++i) {
        if (mode == 2 && i >= 40 && i < 48) continue;
        const double p = s.beats[i], q = i + 1 < beats ? s.beats[i + 1] : p + 60 / bpm * kRate;
        add(x, p, i % 2 ? 1 : 0, i % 4 == 0 ? 0.75 : 0.62, r); add(x, p, 2, 0.25, r);
        const double f = mode == 1 ? 2 / 3.0 : 0.5; const double m = p + (q - p) * f + 4e-3 * kRate * nd(r);
        if (i + 1 < beats) { add(x, m, 2, 0.22, r); s.mids.push_back(m); if (mode == 0 && i % 4 == 2) add(x, m, 0, 0.6, r); }
    }
    for (float& v : x) v += (float)(1e-4 * nd(r));
    return s;
}
static double nearest(const std::vector<Hit>& h, double p) { double m = 1e18; for (auto& a : h) if (std::fabs(a.src - p) < std::fabs(m)) m = a.src - p; return m; }

static void trackTest(const char* name, int mode, double bpm, int beats, double jit, int firstOne = 0)
{
    const Song s = song(mode, bpm, beats, jit, 5 + mode); const Analysis a = analyze(s.drums, 4, nullptr);
    double worst = 0, sum = 0, off = 0; int hit = 0, cnt = 0;
    for (int i = 0; i < beats; ++i) { if (mode == 2 && i >= 40 && i < 48) continue; off += nearest(a.onsets.hits, s.beats[i]); ++cnt; } off /= cnt;
    for (int i = 0; i < beats; ++i) {
        double m = 1e18; for (auto& b : a.grid.beats) m = std::min(m, std::fabs(b.src - s.beats[i] - off)); m = m / kRate * 1000;
        const double lim = mode == 2 && i >= 40 && i < 48 ? 25 : 3; if (m < lim) ++hit; worst = std::max(worst, m); sum += m;
    }
    int inside = 0; for (auto& b : a.grid.beats) if (b.src > s.beats[0] - 500 && b.src < s.beats.back() + 500) ++inside;
    int oneIdx = -1; for (int i = 0; i < (int)a.grid.beats.size(); ++i) if (std::fabs(a.grid.beats[i].src - s.beats[firstOne]) < 1500) oneIdx = i;
    const bool one = oneIdx >= 0 && (((a.grid.one - oneIdx) % 4) + 4) % 2 == 0;    // 1 och 3 är lika i trumslingan
    char t[200]; std::snprintf(t, sizeof t, "%s: %d/%d taktslag, varst %.2f ms, antal %d, snitt %.2f BPM", name, hit, beats, worst, inside, stats(a.grid).avg);
    check(hit == beats && inside == beats && one, t);
}
static double levelDb(const std::vector<float>& x, double f, long long a, long long b) { double c = 0, s = 0, wS = 0; for (long long i = a; i < b; ++i) { const double w = 0.5 - 0.5 * std::cos(2 * kPi * (i - a) / (double)(b - a)); c += w * x[i] * std::cos(2 * kPi * f * i / kRate); s += w * x[i] * std::sin(2 * kPi * f * i / kRate); wS += w; } return 20 * std::log10(2 * std::sqrt(c * c + s * s) / wS + 1e-12); }

int main()
{
    trackTest("rock 118 BPM med drift", 0, 118, 200, 4);
    trackTest("shuffle 96", 1, 96, 160, 3);
    trackTest("break utan trummor", 2, 124, 160, 2);
    trackTest("rakt 165", 3, 165, 300, 3);
    trackTest("ballad 72", 0, 72, 90, 5);

    { // kick på alla fyra slagen, hi-hat och virvel 10-30 ms före kicken: griden ska följa kicken, och 2 och 4 är virveln
        std::mt19937 r(77); std::uniform_real_distribution<double> u(0, 1); std::normal_distribution<double> nd(0, 1); Audio x; x.channels = 1; std::vector<double> k; double t0 = 0.4 * kRate; for (int i = 0; i < 160; ++i) { k.push_back(t0 + 0.004 * kRate * nd(r)); t0 += 60 / (139 * (1 + 0.02 * std::sin(i * 0.06))) * kRate; }
        x.l.assign((size_t)(t0 + kRate), 0.0f); for (int i = 0; i < 160; ++i) { add(x.l, k[i], 0, 0.7, r); add(x.l, k[i] - (0.004 + 0.012 * u(r)) * kRate, 2, 0.3, r); if (i % 4 == 1 || i % 4 == 3) add(x.l, k[i] - (0.015 + 0.012 * u(r)) * kRate, 1, 0.7, r); if (i < 159) add(x.l, 0.5 * (k[i] + k[i + 1]), 2, 0.3, r); }
        const Grid q = analyze(x, 4, nullptr, 139).grid; std::vector<double> e; int one = -1; for (int i = 0; i < 160; ++i) { double m = 1e9; for (int b = 0; b < (int)q.beats.size(); ++b) if (std::fabs(q.beats[b].src - k[i]) < std::fabs(m)) { m = q.beats[b].src - k[i]; if (i == 0) one = b; } e.push_back(m); }
        double m = 0, w = 0; for (double v : e) m += v / 160; for (double v : e) w = std::max(w, std::fabs(v - m)); char t[160]; std::snprintf(t, sizeof t, "kick pa alla fyra, hi-hat och virvel fore: griden foljer kicken inom %.2f ms", w / 44.1); check(w < 2.5 * 44.1 && std::fabs(m) < 4 * 44.1, t); check(one >= 0 && (((q.one - one) % 4) + 4) % 2 == 0, "virveln hamnar pa 2 och 4");
    }
    { // rätt tempo, inte hälften eller dubbelt: utan hjälp, och med projektets tempo från värden
        int own = 0, hint = 0, all = 0; for (int mode : { 0, 1, 3 }) for (double b : { 58., 66., 76., 88., 100., 112., 126., 140., 154., 168., 180., 196., 210. }) {
            const Song q = song(mode, b, 70, 3, 40 + (unsigned)b); double t = 0; for (int i = 1; i < 70; ++i) t += q.beats[i] - q.beats[i - 1]; const double real = 60 * kRate * 69 / t; ++all;
            const double x = stats(analyze(q.drums, 4, nullptr).grid).avg, y = stats(analyze(q.drums, 4, nullptr, b).grid).avg; if (std::fabs(x / real - 1) < 0.03) ++own; else std::printf("      utan hjalp: typ %d, %.0f BPM hittades som %.1f\n", mode, real, x); if (std::fabs(y / real - 1) < 0.03) ++hint; else std::printf("      MED projekttempo: typ %d, %.0f BPM hittades som %.1f\n", mode, real, y);
        }
        char t[120]; std::snprintf(t, sizeof t, "ratt BPM (58-210): %d av %d med projektets tempo, %d utan", hint, all, own); check(hint == all && own >= all * 0.8, t);
    }

    const Song s = song(0, 118, 200, 6, 11); const Analysis an = analyze(s.drums, 4, nullptr); const Grid& g = an.grid;
    Settings set; set.bpm = 118;
    const Plan p = makePlan(g, set, &s.drums); const AudioPtr o = renderSplice(s.drums, p);
    { // slagen mäts i det färdiga ljudet
        const Onsets q = analyze(*o, 4, nullptr).onsets; double w = 0, w0 = 0; int c = 0; const double T = 60 / 118.0 * kRate; std::vector<double> e;
        for (int i = 0; i < 200; ++i) { const double d = mapSrcToDst(p.anchors, s.beats[i]); e.push_back(nearest(q.hits, std::floor(d / T + 0.5) * T)); }
        // Verkligt läge (slagens lägen är kända) och uppmätt på nytt i den färdiga filen; kick och virvel var för sig (olika form på anslaget)
        std::vector<double> z; for (int i = 0; i < 200; ++i) { const double d = mapSrcToDst(p.anchors, s.beats[i]); z.push_back(d - std::floor(d / T + 0.5) * T); }
        double m = 0, md[2] = { 0, 0 }, mz[2] = { 0, 0 }; int again = 0; for (int i = 0; i < 200; ++i) { m += e[i] / 200; md[i & 1] += e[i] / 100; mz[i & 1] += z[i] / 100; }
        for (int i = 0; i < 200; ++i) { const double v = std::fabs(z[i] - mz[i & 1]); w = std::max(w, v); if (v < 44) ++c; if (std::fabs(e[i] - md[i & 1]) < 66) ++again; }
        double per = (s.beats[199] - s.beats[0]) / 199; for (int i = 0; i < 200; ++i) w0 = std::max(w0, std::fabs(s.beats[i] - s.beats[0] - per * i));
        char t[200]; std::snprintf(t, sizeof t, "rattat: 1-2-3-4 inom %.2f ms i fardiga filen (fore: %.0f ms), %d/200 inom 1 ms, %d aterfunna", w / 44.1, w0 / 44.1, c, again); check(c >= 198 && again >= 190 && std::fabs(mz[0] - mz[1]) < 4 * 44.1, t);
        check(std::fabs(m) < 5 * 44.1, "filen borjar pa en taktstart");
        const Anchor* one = nullptr; for (size_t i = 0, b = 0; i < p.anchors.size(); ++i) if (p.anchors[i].beat) { if ((int)b == g.one) one = &p.anchors[i]; ++b; }
        const double bars = one->dst / (4 * T); check(std::fabs(bars - std::floor(bars + 0.5)) < 1e-6 && mapSrcToDst(p.anchors, 0) >= -0.0051 * kRate, "ettan ligger pa hel takt, inget klipps i borjan");
    }
    { // ljudet mellan skarvarna är bit för bit originalet
        long long same = 0, tot = 0; int off = p.startOffset; size_t k = 0;
        for (long long i = 0; i < o->frames(); ++i) { while (k < p.splices.size() && i >= p.splices[k].dst + p.splices[k].fade) off = p.splices[k++].to; if (k < p.splices.size() && i >= p.splices[k].dst) continue; const long long j = i - off; if (j < 0 || j >= s.drums.frames()) continue; ++tot; if (o->l[i] == s.drums.l[j]) ++same; }
        char t[160]; std::snprintf(t, sizeof t, "%.1f %% av ljudet ar oforandrat original, %d skarvar", 100.0 * tot / o->frames(), (int)p.splices.size()); check(same == tot && tot > 0.85 * o->frames(), t);
        int bad = 0; for (size_t i = 0; i < p.splices.size(); ++i) { const Splice& q = p.splices[i]; if (i && q.dst < p.splices[i - 1].dst + p.splices[i - 1].fade) ++bad; for (auto& a : p.anchors) if (a.src > 0 && a.beat && q.dst < a.dst && q.dst + q.fade > a.dst + 44) ++bad; } check(bad == 0, "inga skarvar i anslagen eller ovanpa varandra");
    }
    { // summan av spåren bevaras
        Audio b = s.drums, c = s.drums; std::mt19937 r(3); std::uniform_real_distribution<float> u(-0.3f, 0.3f); for (size_t i = 0; i < b.l.size(); ++i) { b.l[i] = u(r); c.l[i] = s.drums.l[i] + b.l[i]; }
        const AudioPtr ob = renderSplice(b, p), oc = renderSplice(c, p); float m = 0; for (size_t i = 0; i < oc->l.size(); ++i) m = std::max(m, std::fabs(oc->l[i] - o->l[i] - ob->l[i])); check(m < 1e-6f, "SPLICE: summan av rattade spar = rattad mix");
    }
    { // TIGHTEN
        Song q = song(0, 120, 80, 0, 9); Analysis a2 = analyze(q.drums, 4, nullptr);
        for (auto& h : a2.grid.hits) { int b; double f, k, ms; if (offGrid(a2.grid, h, b, f, k, ms) && b == 20) { h.src += 0.02 * kRate; } }
        auto worst = [&](double ti, bool fix) { Settings z; z.bpm = 120; z.tighten = ti; Grid gg = a2.grid; if (fix) for (auto& h : gg.hits) h.fix = 1; double w = 0; const auto A = makeAnchors(gg, z); for (auto& a : A) if (!a.beat && a.src > gg.beats[2].src && a.src < gg.beats[78].src) { const double x = a.dst / (kRate / 8); w = std::max(w, std::fabs(x - std::floor(x + 0.5)) * 125); } return w; };
        const double w0 = worst(0, false), w5 = worst(0.6, false), w1 = worst(1, false), wf = worst(0, true); char t[160]; std::snprintf(t, sizeof t, "TIGHTEN 0/60/100 %%: mellanslag varst %.1f / %.1f / %.2f ms, klickade %.2f", w0, w5, w1, wf); check(w0 > 15 && w5 < 25.5 && w5 <= w0 && w1 < 0.05 && wf < 0.05, t);
    }
    { // Tempolinjen: raka linjer och kurvor mellan punkterna, som en automation
        Grid gt = g; gt.tempo = { { 80, 0 }, { 82, 112 }, { 90, 112 }, { 90, 125.4 }, { 97.5, 109, 0, 3.5 }, { 108, 0 }, { 120, 0 }, { 120, 121.4 }, { 128, 121.4 }, { 128, 0 }, { 140, 0, 0, -8 }, { 152, 124.2, 0, 8 }, { 156, 0 }, { 160, 0 }, { 176, 96 }, { 180, 92.2 } };   // trappa, tvärt hopp, kurvor, och ett slut som saktar in
        const TempoMap tm(gt, set); const double o = gt.one - refBeat(gt, set); double t = 0, w = 0; const int st = 2000;     // facit: summera små steg
        for (long long k = 0; k < 190LL * st; ++k) { if (k % st == 0) w = std::max(w, std::fabs(tm.at((double)k / st) - t * kRate)); const double x = (k + 0.5) / st - o; double v = 118; for (size_t j = 0; j < gt.tempo.size() && x >= gt.tempo[j].at; ++j) { const TempoPoint& a = gt.tempo[j]; const double a0 = a.bpm > 0 ? a.bpm : 118; v = a0; if (j + 1 < gt.tempo.size() && gt.tempo[j + 1].at > a.at) { const double a1 = gt.tempo[j + 1].bpm > 0 ? gt.tempo[j + 1].bpm : 118, u = (x - a.at) / (gt.tempo[j + 1].at - a.at); v = a0 + (a1 - a0) * (a.curve != 0 ? (1 - std::exp(-a.curve * std::min(1.0, u))) / (1 - std::exp(-a.curve)) : std::min(1.0, u)); } } t += 60 / v / st; }
        const auto A = makeAnchors(gt, set); double wa = 0; int i = 0; const double rf = refBeat(gt, set); for (const Anchor& a : A) if (a.beat) { wa = std::max(wa, std::fabs(a.dst - tm.at(i - rf))); ++i; }
        char tx[160]; std::snprintf(tx, sizeof tx, "TEMPO: linjen stammer inom %.4f ms, taktslagen ligger pa den (%.4f)", w / 44.1, wa / 44.1); check(w < 0.6 && wa < 1e-6, tx);
        const Plan pt = makePlan(gt, set, &s.drums); const AudioPtr ot = renderSplice(s.drums, pt); check(ot->frames() == outLength(pt, s.drums.frames()) && ot->frames() > o + 1, "TEMPO: spar rattas med linjen");
        check(suggestTempo(g, 4).empty() || std::fabs(suggestTempo(g, 4)[0].bpm - stats(g).avg) >= 1.9, "TEMPO: forslag bara vid minst 2 BPM");
        Grid q; std::mt19937 r(5); std::normal_distribution<double> nd(0, 1); double at = 5000; for (int k = 0; k < 420; ++k) { q.beats.push_back({ at + 300 * nd(r), kFound }); at += 60 * kRate / (k >= 200 && k < 232 ? 116.0 : 120.0); } q.length = (long long)at; const auto sg = suggestTempo(q, 4);
        check(sg.size() == 1 && std::fabs(sg[0].from - 200) <= 4 && std::fabs(sg[0].to - 232) <= 4 && std::fabs(sg[0].bpm - 116) < 0.7, "TEMPO: hittar ett parti som gar 4 BPM langsammare"); int fa = 0; for (int z = 0; z < 60; ++z) { Grid e; at = 5000; for (int k = 0; k < 420; ++k) { e.beats.push_back({ at + 440 * nd(r), kFound }); at += 60 * kRate / 120; } fa += !suggestTempo(e, 4).empty(); } check(fa == 0, "TEMPO: inga forslag i en lat med vanligt svaj");
    }
    { // HUMANIZE
        Settings z = set; z.humanizeMs = 20; const auto A = makeAnchors(g, set), B = makeAnchors(g, z); double w = 0, prev = 0, dd = 0, vv = 0; int n = 0; for (size_t i = 0, j = 0; i < A.size() && j < B.size(); ++i) { if (!A[i].beat) continue; while (j < B.size() && !B[j].beat) ++j; const double d = (B[j].dst - A[i].dst) / 44.1; w = std::max(w, std::fabs(d)); if (n) { dd += (d - prev) * (d - prev); vv += d * d; } prev = d; ++n; ++j; }
        check(w > 8 && w <= 20.001 && dd < 1.5 * vv, "HUMANIZE: hogst sa mycket som ratten visar, sammanhangande drift");
        const Plan ph = makePlan(g, z, &s.drums); check(std::fabs((double)outLength(ph, s.drums.frames()) - outLength(p, s.drums.frames())) < 25 * 44.1, "HUMANIZE: laten blir inte langre");
    }
    { // SMOOTH: orgelackord ska behålla tonhöjd och nivå, utan smuts mellan tonerna
        Audio org; org.channels = 2; const long long n = s.drums.frames(); const double fr[4] = { 110, 220.7, 277.2, 329.6 }; for (int c = 0; c < 2; ++c) { auto& x = c ? org.r : org.l; x.resize(n); for (long long i = 0; i < n; ++i) { double v = 0; for (int k = 0; k < 4; ++k) v += 0.12 * std::sin(2 * kPi * fr[k] * i / kRate + k + c); x[i] = (float)v; } }
        const auto t0 = clock(); const AudioPtr a = renderSmooth(org, p, nullptr), b = renderSplice(org, p); const double sec = (double)(clock() - t0) / CLOCKS_PER_SEC;
        auto dirt = [&](const Audio& q) { double e = -200; for (int k = 0; k < 8; ++k) for (double f : { 160.0, 245.0, 300.0, 450.0 }) e = std::max(e, levelDb(q.l, f, 441000 + k * 200000, 441000 + k * 200000 + 132300)); return e; };
        double lv = 0; for (int k = 0; k < 4; ++k) lv = std::max(lv, std::fabs(levelDb(a->l, fr[k], 882000, 882000 + 88200) - 20 * std::log10(0.12)));
        double rmin = 1e9, rmax = 0; for (long long i = 88200; i + 4410 < a->frames() - 88200; i += 4410) { double e = 0; for (int q = 0; q < 4410; ++q) e += a->r[i + q] * a->r[i + q]; rmin = std::min(rmin, e); rmax = std::max(rmax, e); }
        char t[220]; std::snprintf(t, sizeof t, "SMOOTH orgel: smuts %.0f dB (SPLICE %.0f dB), toner inom %.2f dB, niva svajar %.1f dB, %.1f s for %.0f s ljud", dirt(*a), dirt(*b), lv, 10 * std::log10(rmax / rmin), sec, n / kRate); check(dirt(*a) < -60 && lv < 0.6, t);
        check(wantsSmooth(org, p) && !wantsSmooth(s.drums, p), "AUTO: orgel = SMOOTH, trummor = SPLICE");
        int far_ = 0; const AudioPtr d = renderSmooth(s.drums, p, nullptr); const Onsets q = analyze(*d, 4, nullptr).onsets; double w = 0; const Onsets q0 = analyze(*o, 4, nullptr).onsets; for (int i = 1; i < 199; ++i) { const double x = mapSrcToDst(p.anchors, s.beats[i]); const double e = std::fabs(nearest(q.hits, x) - nearest(q0.hits, x)); if (e > 3.0 * 44.1) ++far_; else w += e / 198; }
        std::snprintf(t, sizeof t, "SMOOTH och SPLICE ligger lika i tid: i snitt %.2f ms, %d av 198 over 3 ms", w / 44.1, far_); check(w < 1.0 * 44.1 && far_ <= 8, t);
        // tempo exakt som originalet = ljudet kommer tillbaka
        Plan id; id.anchors = { { 0, 0, true }, { 1e7, 1e7, true } }; const AudioPtr e = renderSmooth(org, id, nullptr); float m = 0; for (long long i = 0; i < n - 3000; ++i) m = std::max(m, std::fabs(e->l[i] - org.l[i]) + std::fabs(e->r[i] - org.r[i])); check(m < 2e-4f, "SMOOTH utan andring = originalet");
    }
    { // falska slag
        int extra = 0; for (auto& h : an.onsets.hits) { double m = 1e9; for (double b : s.beats) m = std::min(m, std::fabs(h.src - b)); for (double b : s.mids) m = std::min(m, std::fabs(h.src - b)); if (m > 0.01 * kRate) ++extra; } int miss = 0; for (double b : s.mids) if (std::fabs(nearest(an.onsets.hits, b)) > 0.01 * kRate) ++miss;
        char t[120]; std::snprintf(t, sizeof t, "mellanslag: %d falska, %d missade av %d", extra, miss, (int)s.mids.size()); check(extra <= 4 && miss <= 6, t);
    }
    { // filer
        const auto w = encodeWav24(*o, 1); check(rdLE(&w[24], 4) == 44100 && rdLE(&w[34], 2) == 24, "WAV 44,1 kHz 24 bitar"); const AudioPtr b = decodeAudioFile(w.data(), w.size()); float m = 0; for (size_t i = 0; b && i < b->l.size(); ++i) m = std::max(m, std::fabs(b->l[i] - std::min(1.0f, std::max(-1.0f, o->l[i])))); check(b && b->frames() == o->frames() && b->channels == 1 && m < 1.5e-7f, "WAV skrivs och lases likadant");
        std::vector<float> x(48000); for (int i = 0; i < 48000; ++i) x[i] = (float)std::sin(2 * kPi * 1000 * i / 48000.0); const auto y = resampleTo441(x, 48000); double e = 0; for (int i = 2000; i < 42000; ++i) e = std::max(e, std::fabs(y[i] - std::sin(2 * kPi * 1000 * i / 44100.0))); check(e < 1e-4, "48 kHz raknas om till 44,1");
        for (size_t k = 0; k < 60; ++k) decodeAudioFile(w.data(), k); check(!decodeAudioFile((const unsigned char*)"RIFFxxxxWAVE", 12), "trasig fil avvisas");
    }
    { Audio z; z.channels = 1; z.l.assign(441000, 0.0f); const Analysis a = analyze(z, 4, nullptr); check(!a.grid.valid(), "tyst fil: ingen grid"); }
    std::printf("%s (%d fel)\n", fails ? "FAILED" : "OK", fails); return fails ? 1 : 0;
}
