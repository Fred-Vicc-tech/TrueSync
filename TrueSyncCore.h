// TrueSyncCore.h - gemensamt för VST2 och VST3: parametrar, griden, spårlistan, uppspelningen, export och sparat tillstånd.
#pragma once
#include "TrueSyncDSP.h"

#include <chrono>
#include <mutex>
#include <thread>
#if defined(_WIN32)
  #include <windows.h>
#else
  #include <sys/stat.h>
#endif

namespace truesync {

const int kEditorWidth = 1280, kEditorHeight = 729;

// Ordningen får aldrig ändras (sparade projekt). Nya läggs sist.
enum { kParamBpm = 0, kParamTighten, kParamHumanize, kParamBar, kParamClick, kParamSynced, kNumParams };
static const char* const kParamNames[kNumParams] = { "BPM", "Tighten", "Human", "Beats", "Click", "Synced" };
static const char* const kLongNames[kNumParams] = { "BPM", "Tighten", "Humanize", "Beats per Bar", "Click", "Synced" };
const double kBpmMin = 40, kBpmMax = 240;
inline double bpmOf(float v) { return std::floor((kBpmMin + (double)v * (kBpmMax - kBpmMin)) * 100 + 0.5) / 100; }
inline float bpmNorm(double b) { return (float)((clampd(b, kBpmMin, kBpmMax) - kBpmMin) / (kBpmMax - kBpmMin)); }
inline int barOf(float v) { return 2 + (int)std::floor(clampd(v, 0, 1) * 6 + 0.5); }
inline float barNorm(int b) { return (float)((clampd(b, 2, 8) - 2) / 6); }
inline bool switchOn(float v) { return v >= 0.5f; }
inline float defaultParam(int i) { return i == kParamBpm ? bpmNorm(120) : (i == kParamBar ? barNorm(4) : 0.0f); }
inline int stepCount(int i) { return i == kParamBar ? 6 : (i >= kParamClick ? 1 : 0); }
inline void bpmText(double b, char* o, size_t n)
{
    const long long c = (long long)std::floor(b * 100 + 0.5);
    if (c % 100 == 0) std::snprintf(o, n, "%lld", c / 100); else if (c % 10 == 0) std::snprintf(o, n, "%lld.%lld", c / 100, c % 100 / 10); else std::snprintf(o, n, "%lld.%02lld", c / 100, c % 100);
}
inline void paramDisplayText(int i, float v, char* o, size_t n)
{
    o[0] = 0;
    if (i == kParamBpm) bpmText(bpmOf(v), o, n);
    else if (i == kParamTighten) std::snprintf(o, n, "%.0f %%", v * 100.0);
    else if (i == kParamHumanize) std::snprintf(o, n, "%.1f ms", v * kHumanizeMaxMs);
    else if (i == kParamBar) std::snprintf(o, n, "%d", barOf(v));
    else if (i < kNumParams) std::snprintf(o, n, "%s", switchOn(v) ? "On" : "Off");
}
inline bool paramFromText(int i, const char* t, float& v)
{
    double x = 0; if (std::sscanf(t, "%lf", &x) != 1) return false;
    if (i == kParamBpm) v = bpmNorm(x); else if (i == kParamTighten) v = (float)clampd(x / 100, 0, 1); else if (i == kParamHumanize) v = (float)clampd(x / kHumanizeMaxMs, 0, 1); else if (i == kParamBar) v = barNorm((int)x); else v = x >= 0.5 ? 1.0f : 0.0f;
    return true;
}
inline void copyString(char* dst, const char* src, size_t maxLen) { size_t i = 0; for (; i + 1 < maxLen && src[i]; ++i) dst[i] = src[i]; dst[i] = 0; }

// --- Filer med UTF-8-namn ---
#if defined(_WIN32)
inline std::wstring utf8w(const std::string& s) { const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0); std::wstring w((size_t)std::max(0, n), L' '); if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n); return w; }
inline std::string wutf8(const std::wstring& w) { const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr); std::string s((size_t)std::max(0, n), ' '); if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr); return s; }
inline FILE* openFile(const std::string& p, bool write) { return _wfopen(utf8w(p).c_str(), write ? L"wb" : L"rb"); }
inline bool fileExists(const std::string& p) { return GetFileAttributesW(utf8w(p).c_str()) != INVALID_FILE_ATTRIBUTES; }
inline void makeFolder(const std::string& p) { CreateDirectoryW(utf8w(p).c_str(), nullptr); }
inline void removeFile(const std::string& p) { DeleteFileW(utf8w(p).c_str()); }
const char kSlash = '\\';
#else
inline FILE* openFile(const std::string& p, bool write) { return std::fopen(p.c_str(), write ? "wb" : "rb"); }
inline bool fileExists(const std::string& p) { struct stat s; return stat(p.c_str(), &s) == 0; }
inline void makeFolder(const std::string& p) { mkdir(p.c_str(), 0755); }
inline void removeFile(const std::string& p) { std::remove(p.c_str()); }
const char kSlash = '/';
#endif
inline bool readFile(const std::string& path, std::vector<unsigned char>& out, size_t maxBytes = (size_t)3 << 30)
{
    FILE* f = openFile(path, false); if (!f) return false;
    out.clear(); std::vector<unsigned char> b(1 << 20); size_t n;
    while (out.size() < maxBytes && (n = std::fread(b.data(), 1, b.size(), f)) > 0) out.insert(out.end(), b.begin(), b.begin() + (long)n);
    std::fclose(f); return !out.empty();
}
inline bool writeFile(const std::string& path, const unsigned char* d, size_t n)
{
    FILE* f = openFile(path, true); if (!f) return false;
    bool ok = std::fwrite(d, 1, n, f) == n; ok = std::fclose(f) == 0 && ok;
    if (!ok) removeFile(path);
    return ok;
}
inline std::string folderOf(const std::string& p) { const size_t k = p.find_last_of("\\/"); return k == std::string::npos ? std::string(".") : p.substr(0, k); }
inline std::string stemOf(const std::string& p) { const size_t k = p.find_last_of("\\/"); std::string s = k == std::string::npos ? p : p.substr(k + 1); const size_t d = s.find_last_of('.'); if (d != std::string::npos && d > 0) s.resize(d); return s; }
inline AudioPtr loadAudio(const std::string& path) { std::vector<unsigned char> d; try { return readFile(path, d) ? decodeAudioFile(d.data(), d.size()) : nullptr; } catch (const std::bad_alloc&) { return nullptr; } }

// --- Vågformen i tre upplösningar ---
struct Peaks
{
    static const int kLevels = 3; std::vector<float> lo[kLevels], hi[kLevels]; AudioPtr a;
    static int size(int l) { return l == 0 ? 64 : (l == 1 ? 512 : 4096); }
    void build(AudioPtr s)
    {
        a = s; const long long n = s->frames(); const std::vector<float>& R = s->right();
        lo[0].assign((size_t)(n / 64 + 1), 0); hi[0] = lo[0];
        for (long long i = 0; i < n; ++i) { const float v = 0.5f * (s->l[i] + R[i]); float &x = lo[0][i / 64], &y = hi[0][i / 64]; if (v < x) x = v; if (v > y) y = v; }
        for (int l = 1; l < kLevels; ++l) { lo[l].assign(lo[l - 1].size() / 8 + 1, 0); hi[l] = lo[l]; for (size_t i = 0; i < lo[l - 1].size(); ++i) { lo[l][i / 8] = std::min(lo[l][i / 8], lo[l - 1][i]); hi[l][i / 8] = std::max(hi[l][i / 8], hi[l - 1][i]); } }
    }
    void range(double s0, double s1, float& mn, float& mx) const
    {
        mn = mx = 0; if (!a) return; const long long n = a->frames(); long long i0 = (long long)std::floor(s0), i1 = (long long)std::ceil(s1); i0 = std::max(0LL, i0); i1 = std::min(n, std::max(i1, i0 + 1)); if (i0 >= i1) return;
        const double w = s1 - s0; const int l = w > 16384 ? 2 : (w > 2048 ? 1 : (w > 256 ? 0 : -1));
        if (l < 0) { const std::vector<float>& R = a->right(); mn = 9; mx = -9; for (long long i = i0; i < i1; ++i) { const float v = 0.5f * (a->l[i] + R[i]); mn = std::min(mn, v); mx = std::max(mx, v); } return; }
        const int q = size(l); for (long long i = i0 / q; i <= (i1 - 1) / q && i < (long long)lo[l].size(); ++i) { mn = std::min(mn, lo[l][i]); mx = std::max(mx, hi[l][i]); }
    }
};
typedef std::shared_ptr<Peaks> PeaksPtr;

enum { kModeAuto = 0, kModeSplice, kModeSmooth };
enum { kIdle = 0, kWorking, kDone, kError };
struct Track { std::string path; int mode = kModeAuto; int state = kIdle; std::string info; int used = 0; };
const int kMaxTracks = 32;

struct Core
{
    std::atomic<float> params[kNumParams];
    void* editor = nullptr;
    std::vector<unsigned char> chunk;
    std::atomic<float> outPeak{ 0.0f };
    std::atomic<double> hostBpm{ 0.0 };                    // projektets tempo: låten får sitt riktiga BPM, inte hälften eller dubbelt

    // Allt nedan skyddas av lock (aldrig i ljudtråden)
    std::recursive_mutex lock;
    Grid grid; std::vector<Grid> undo;
    std::vector<Track> tracks; int drumIndex = -1;         // trumspåret ligger alltid först
    std::string gridName = "No grid", status = "Load the drum track to begin.", outFolder;
    AudioPtr drums; PeaksPtr peaks; bool triedDrums = false;
    int selected = 0;                                      // valt spår
    uint64_t revision = 1;                                 // räknas upp när något som syns ändras
    double newBpm = 0;                                     // föreslaget BPM: ställs in av fönstret (värden ska få veta)

    std::atomic<bool> busy{ false }, cancel{ false }, notifyHost{ false }; std::atomic<float> progress{ 0.0f };

    Core() { for (int i = 0; i < kNumParams; ++i) params[i].store(defaultParam(i)); }
    virtual ~Core() { stopWork(); }
    virtual void hostAutomate(int, float) {}
    virtual void hostBeginEdit(int) {}
    virtual void hostEndEdit(int) {}
    virtual void hostStateChanged() {}

    void prepare(double fs) { sr_.store(fs > 1000 ? fs : 44100.0); }
    void setParam(int i, float v) { if (i >= 0 && i < kNumParams && v >= 0.0f && v <= 1.0f) params[i].store(v); }
    void setParamFromEditor(int i, float v) { setParam(i, v); if (i >= 0 && i < kNumParams) hostAutomate(i, params[i].load()); }
    Settings settings() const { Settings s; s.bpm = bpmOf(params[kParamBpm].load()); s.tighten = params[kParamTighten].load(); s.humanizeMs = params[kParamHumanize].load() * kHumanizeMaxMs; s.beatsPerBar = barOf(params[kParamBar].load()); return s; }
    static uint64_t keyFor(const Grid& g, const Settings& s)
    {
        uint64_t h = 1469598103934665603ull; auto mix = [&](long long v) { h = (h ^ (uint64_t)v) * 1099511628211ull; h ^= h >> 29; };
        mix(std::llround(s.bpm * 100)); mix(std::llround(s.tighten * 10000)); mix(std::llround(s.humanizeMs * 1000)); mix(s.beatsPerBar); mix(((g.one % s.beatsPerBar) + s.beatsPerBar) % s.beatsPerBar); mix(g.length);
        for (const Beat& b : g.beats) mix(std::llround(b.src * 1000));
        mix(-1);
        for (const Hit& x : g.hits) { mix(std::llround(x.src * 1000)); mix(x.fix); }
        for (const TempoChange& t : g.tempo) { mix(-7); for (const TempoPoint& q : t.p) { mix(std::llround(q.at * 1000)); mix(std::llround(q.bpm * 100)); } }
        return h;
    }
    uint64_t key() { std::lock_guard<std::recursive_mutex> q(lock); return keyFor(grid, settings()); }

    // Planen (tidskartan och skarvpunkterna) sparas i mallen, så att alla spår får exakt samma skarvar även senare
    Plan plan()
    {
        Grid g; Settings s = settings(); AudioPtr d; uint64_t k;
        { std::lock_guard<std::recursive_mutex> q(lock); g = grid; d = drums; k = keyFor(g, s); if (k == planKey_) return plan_; }
        Plan p = makePlan(g, s, d.get());
        std::lock_guard<std::recursive_mutex> q(lock); plan_ = p; planKey_ = k; return p;
    }

    // --- Ändringar i griden ---
    void remember() { undo.push_back(grid); if (undo.size() > 60) undo.erase(undo.begin()); }
    void changed() { ++revision; hostStateChanged(); }
    // Tempoändringarna ska ligga kvar på samma ställe i musiken när griden ändras
    double srcOfBeat(const Grid& g, double rel) const { const double x = clampd(rel + g.one, 0, (double)g.beats.size() - 1.001); const int i = (int)x; return g.beats[i].src + (x - i) * (g.beats[i + 1].src - g.beats[i].src); }
    double beatOfSrc(const Grid& g, double src) const { int i = (int)(std::upper_bound(g.beats.begin(), g.beats.end(), src, [](double v, const Beat& b) { return v < b.src; }) - g.beats.begin()) - 1; i = std::max(0, std::min(i, (int)g.beats.size() - 2)); return i + (src - g.beats[i].src) / (g.beats[i + 1].src - g.beats[i].src) - g.one; }
    void followMusic(const Grid& old)
    {
        if (old.tempo.empty() || !old.valid() || !grid.valid()) return; grid.tempo.clear(); double prev = -1e9;
        for (const TempoChange& c : old.tempo) { TempoChange n = c; for (TempoPoint& q : n.p) { q.at = std::max(prev, std::floor(beatOfSrc(grid, srcOfBeat(old, q.at)) * 2 + 0.5) / 2); prev = q.at; } grid.tempo.push_back(n); }
    }
    // TEMPO: ny ändring från ett taktslag (från ettan räknat). Övergångarna är en halv takt.
    int addTempo(double from, double to, double bpm)
    {
        std::lock_guard<std::recursive_mutex> q(lock); if (!grid.valid()) return -1; const double half = std::max(0.5, barOf(params[kParamBar].load()) / 2.0), end = (double)grid.beats.size() - 1 - grid.one;
        size_t i = 0; while (i < grid.tempo.size() && grid.tempo[i].p[0].at < from) ++i;
        if (i > 0 && (grid.tempo[i - 1].p.back().at > from || grid.tempo[i - 1].open())) return -1;
        to = std::min(to, end); if (i < grid.tempo.size()) to = std::min(to, grid.tempo[i].p[0].at);
        if (from < -grid.one || to - from < 2 * half + 0.5) return -1;
        bpm = limitTempo(bpm); remember(); grid.tempo.insert(grid.tempo.begin() + (long)i, TempoChange{ { { from, 0 }, { from + half, bpm }, { to - half, bpm }, { to, 0 } } }); changed(); return (int)i;
    }
    double limitTempo(double v) const { const double b = settings().bpm; return std::floor(clampd(v, std::max(20.0, b * 0.6), b * 1.6) * 100 + 0.5) / 100; }
    void removeTempo(int i) { std::lock_guard<std::recursive_mutex> q(lock); if (i < 0 || i >= (int)grid.tempo.size()) return; remember(); grid.tempo.erase(grid.tempo.begin() + i); changed(); }
    bool tempoOk(int i, int k) const { return i >= 0 && i < (int)grid.tempo.size() && k >= 0 && k < (int)grid.tempo[(size_t)i].p.size(); }
    // Får punktens BPM ändras? Alla i mitten, och låtens allra sista punkt
    bool tempoFree(int i, int k) const { return tempoOk(i, k) && k > 0 && (k + 1 < (int)grid.tempo[(size_t)i].p.size() || i + 1 == (int)grid.tempo.size()); }
    double tempoBpm(int i, int k) const { const double b = grid.tempo[(size_t)i].p[(size_t)k].bpm; return b > 0 ? b : settings().bpm; }
    // Punkterna kan inte gå om varandra eller in i nästa ändring
    void moveTempoPoint(int i, int k, double at)
    {
        std::lock_guard<std::recursive_mutex> q(lock); if (!tempoOk(i, k)) return; std::vector<TempoPoint>& p = grid.tempo[(size_t)i].p;
        const double lo = k ? p[(size_t)k - 1].at : (i ? grid.tempo[(size_t)i - 1].p.back().at : -(double)grid.one), hi = k + 1 < (int)p.size() ? p[(size_t)k + 1].at : (i + 1 < (int)grid.tempo.size() ? grid.tempo[(size_t)i + 1].p[0].at : (double)grid.beats.size() - 1 - grid.one);
        p[(size_t)k].at = quant(clampd(at, lo, std::max(lo, hi))); changed();
    }
    void setTempoBpm(int i, int k, double v)
    {
        std::lock_guard<std::recursive_mutex> q(lock); if (!tempoFree(i, k)) return; std::vector<TempoPoint>& p = grid.tempo[(size_t)i].p;
        v = limitTempo(v); p[(size_t)k].bpm = k + 1 == (int)p.size() && std::fabs(v - settings().bpm) < 0.006 ? 0 : v; changed();
    }
    // Ny punkt på linjen mellan k och k + 1
    int addTempoPoint(int i, int k, double at, double bpm)
    {
        std::lock_guard<std::recursive_mutex> q(lock); if (!tempoOk(i, k) || !tempoOk(i, k + 1) || grid.tempo[(size_t)i].p.size() >= 200) return -1; std::vector<TempoPoint>& p = grid.tempo[(size_t)i].p;
        remember(); p.insert(p.begin() + k + 1, TempoPoint{ quant(clampd(at, p[(size_t)k].at, p[(size_t)k + 1].at)), limitTempo(bpm) }); changed(); return k + 1;
    }
    // Tar bort en punkt i mitten. Försvinner den sista av dem finns ingen ändring kvar.
    bool removeTempoPoint(int i, int k)
    {
        std::lock_guard<std::recursive_mutex> q(lock); if (!tempoOk(i, k) || k == 0 || k + 1 == (int)grid.tempo[(size_t)i].p.size()) return false; remember();
        TempoChange& c = grid.tempo[(size_t)i]; c.p.erase(c.p.begin() + k); if (c.p.size() < 3 && !c.open()) grid.tempo.erase(grid.tempo.begin() + i); changed(); return true;
    }
    std::vector<Suggestion> suggestions; uint64_t suggestKey = 0;
    void updateSuggestions() { std::lock_guard<std::recursive_mutex> q(lock); const int bar = barOf(params[kParamBar].load()); uint64_t k = (uint64_t)bar * 131 + (uint64_t)(grid.one + 100000); for (const Beat& b : grid.beats) k = k * 1099511628211ull + (uint64_t)std::llround(b.src * 1000); if (k != suggestKey) { suggestKey = k; suggestions = suggestTempo(grid, bar); } }
    void undoEdit() { std::lock_guard<std::recursive_mutex> q(lock); if (undo.empty()) return; grid = undo.back(); undo.pop_back(); changed(); }
    int beatNear(double src, double tol) const { int bi = -1; double bd = tol; for (int i = 0; i < (int)grid.beats.size(); ++i) { const double d = std::fabs(grid.beats[i].src - src); if (d <= bd) { bd = d; bi = i; } } return bi; }
    int hitNear(double src, double tol) const { int bi = -1; double bd = tol; for (int i = 0; i < (int)grid.hits.size(); ++i) { const double d = std::fabs(grid.hits[i].src - src); if (d <= bd) { bd = d; bi = i; } } return bi; }
    static double quant(double s) { return std::floor(s * 1000 + 0.5) / 1000; }
    bool moveBeat(int i, double src)
    {
        std::lock_guard<std::recursive_mutex> q(lock); const int n = (int)grid.beats.size(); if (i < 0 || i >= n) return false;
        int a = i - 1, b = i + 1; while (a >= 0 && grid.beats[a].kind == kEstimated) --a; while (b < n && grid.beats[b].kind == kEstimated) ++b;
        const double gap = 0.05 * kRate; if (a >= 0) src = std::max(src, grid.beats[a].src + gap * (i - a)); if (b < n) src = std::min(src, grid.beats[b].src - gap * (b - i));
        const Grid old = grid; grid.beats[i] = { quant(src), kUser }; fillGrid(grid); if (grid.beats.size() != old.beats.size()) followMusic(old); changed(); return true;
    }
    void addBeat(double src)
    {
        std::lock_guard<std::recursive_mutex> q(lock); if (!grid.valid() || src <= grid.beats.front().src || src >= grid.beats.back().src || beatNear(src, 0.05 * kRate) >= 0) return;
        remember(); int i = 0; while (grid.beats[i].src < src) ++i;
        grid.beats.insert(grid.beats.begin() + i, { quant(src), kUser }); if (grid.one >= i) ++grid.one; fillGrid(grid); followMusic(undo.back()); changed();
    }
    void deleteBeat(int i)
    {
        std::lock_guard<std::recursive_mutex> q(lock); if (i < 0 || i >= (int)grid.beats.size()) return;
        int safe = 0; for (const Beat& b : grid.beats) safe += b.kind != kEstimated; if (safe - (grid.beats[i].kind != kEstimated) < 2) return;
        remember(); grid.beats.erase(grid.beats.begin() + i); if (grid.one > i) --grid.one; fillGrid(grid); followMusic(undo.back()); changed();
    }
    void setOne(int i) { std::lock_guard<std::recursive_mutex> q(lock); if (i < 0 || i >= (int)grid.beats.size()) return; remember(); grid.one = i; followMusic(undo.back()); changed(); }
    void toggleHit(int i) { std::lock_guard<std::recursive_mutex> q(lock); if (i < 0 || i >= (int)grid.hits.size()) return; remember(); grid.hits[i].fix ^= 1; changed(); }
    Beat snapped(double s) const { const int h = hitNear(s, 0.035 * kRate); return h >= 0 ? Beat{ grid.hits[h].src, kFound } : Beat{ quant(s), kEstimated }; }
    enum { kOpDouble, kOpHalf, kOpShift };
    void reshape(int op)
    {
        std::lock_guard<std::recursive_mutex> q(lock); if (!grid.valid()) return;
        Grid g = grid; g.beats.clear(); const std::vector<Beat>& b = grid.beats; const int n = (int)b.size();
        if (op == kOpHalf) { const int st = ((grid.one % 2) + 2) % 2; for (int i = st; i < n; i += 2) g.beats.push_back(b[i]); g.one = (grid.one - st) / 2; }
        else for (int i = 0; i < n; ++i) { if (op == kOpDouble) g.beats.push_back(b[i]); if (i + 1 < n) g.beats.push_back(snapped(0.5 * (b[i].src + b[i + 1].src))); }
        if (op == kOpDouble) g.one = grid.one * 2;
        int safe = 0; for (const Beat& x : g.beats) safe += x.kind != kEstimated;
        const double bpm = stats(grid).avg * (op == kOpDouble ? 2 : (op == kOpHalf ? 0.5 : 1)); if (safe < 2 || bpm < 30 || bpm > 400) return;
        remember(); fillGrid(g); grid = g; followMusic(undo.back()); if (op != kOpShift) for (TempoChange& c : grid.tempo) for (TempoPoint& t : c.p) t.bpm *= op == kOpDouble ? 2 : 0.5; if (op != kOpShift) newBpm = settings().bpm * (op == kOpDouble ? 2 : 0.5); changed();
    }

    // --- Arbete i bakgrunden: ett jobb i taget ---
    void stopWork() { cancel.store(true); if (worker_.joinable()) worker_.join(); cancel.store(false); busy.store(false); }
    template <class F> bool start(F f)
    {
        if (busy.load()) return false;
        if (worker_.joinable()) worker_.join();
        cancel.store(false); progress.store(0.0f); busy.store(true);
        try { worker_ = std::thread([this, f]() { try { f(); } catch (...) { say("Not enough memory."); } busy.store(false); }); } catch (...) { busy.store(false); return false; }
        return true;
    }
    void say(const std::string& s) { std::lock_guard<std::recursive_mutex> q(lock); status = s; ++revision; }
    void waitForWork() { if (worker_.joinable()) worker_.join(); }

    bool loadDrums(const std::string& path) { return start([this, path]() { readDrums(path, true); }); }
    bool reanalyze() { std::string p; { std::lock_guard<std::recursive_mutex> q(lock); if (drumIndex < 0) return false; p = tracks[0].path; } return start([this, p]() { readDrums(p, true); }); }
    // Efter att ett projekt öppnats: bara vågformen, griden är redan sparad
    void reloadDrums()
    {
        std::string p; { std::lock_guard<std::recursive_mutex> q(lock); if (drums || triedDrums || drumIndex < 0 || busy.load()) return; triedDrums = true; p = tracks[0].path; }
        start([this, p]() { readDrums(p, false); });
    }
    void addTracks(const std::vector<std::string>& paths)
    {
        std::lock_guard<std::recursive_mutex> q(lock); if (busy.load()) return;
        for (const std::string& p : paths) { bool have = false; for (const Track& t : tracks) have = have || t.path == p; if (!have && (int)tracks.size() < kMaxTracks) { Track t; t.path = p; tracks.push_back(t); } }
        changed();
    }
    void removeTrack(int i)
    {
        std::lock_guard<std::recursive_mutex> q(lock); if (busy.load() || i < 0 || i >= (int)tracks.size() || i == drumIndex) return;
        tracks.erase(tracks.begin() + i); if (selected >= i) selected = std::max(0, selected - 1); changed();
    }
    void cycleMode(int i) { std::lock_guard<std::recursive_mutex> q(lock); if (busy.load() || i < 0 || i >= (int)tracks.size()) return; Track& t = tracks[i]; t.mode = (t.mode + 1) % 3; t.state = kIdle; t.info.clear(); changed(); }

    // Rättar alla spår i listan och sparar dem som nya filer. Originalen rörs aldrig.
    bool applyAll()
    {
        { std::lock_guard<std::recursive_mutex> q(lock); if (busy.load() || !grid.valid() || tracks.empty()) return false; }
        return start([this]() {
            const Plan p = plan(); const Settings set = settings(); std::vector<Track> list; long long drumLen; std::string dir, gname, gtext;
            { std::lock_guard<std::recursive_mutex> q(lock); for (Track& t : tracks) { t.state = kWorking; t.info = "waiting"; } list = tracks; drumLen = grid.length; char b[32]; bpmText(set.bpm, b, sizeof b); dir = folderOf(list[0].path) + kSlash + "TrueSync " + b + " BPM"; gname = drumIndex >= 0 ? stemOf(list[0].path) : gridName; gtext = gridText(); ++revision; }
            makeFolder(dir);
            std::vector<std::string> names; for (const Track& t : list) { std::string f; for (int k = 1; ; ++k) { f = dir + kSlash + stemOf(t.path) + (k > 1 ? " " + std::to_string(k) : std::string()) + ".wav"; bool used = fileExists(f); for (const std::string& x : names) used = used || x == f; if (!used) break; } names.push_back(f); }
            { std::string f; for (int k = 1; ; ++k) { f = dir + kSlash + gname + (k > 1 ? " " + std::to_string(k) : std::string()) + ".grid"; if (!fileExists(f)) break; } writeFile(f, (const unsigned char*)gtext.data(), gtext.size()); }
            std::atomic<int> next{ 0 }, done{ 0 }, bad{ 0 }; const int n = (int)list.size(); std::vector<std::atomic<float>> part((size_t)n); for (auto& x : part) x.store(0);
            auto run = [&]() {
                for (int i; (i = next.fetch_add(1)) < n && !cancel.load();) {
                    auto prog = [&, i](float f) { part[(size_t)i].store(f); float s = 0; for (auto& x : part) s += x.load(); progress.store(s / n); return !cancel.load(); };
                    setTrack(i, kWorking, "working", 0); std::string info; int used = 0; bool ok = false;
                    try {
                        const AudioPtr a = loadAudio(list[i].path);
                        if (!a) info = fileExists(list[i].path) ? "cannot read this file" : "file is missing";
                        else {
                            used = list[i].mode == kModeAuto ? (i == 0 && drumIndex == 0 ? (int)kModeSplice : (wantsSmooth(*a, p) ? (int)kModeSmooth : (int)kModeSplice)) : list[i].mode;
                            const AudioPtr o = used == kModeSmooth ? renderSmooth(*a, p, prog) : renderSplice(*a, p);
                            if (o) {
                                const double pk = peakOf(*o), g = pk > 1.0 ? 0.9999 / pk : 1.0; const auto w = encodeWav24(*o, g); ok = writeFile(names[i], w.data(), w.size());
                                if (!ok) info = "cannot write the file";
                                else {
                                    info = "saved"; char t[64];
                                    if (g < 1.0) { std::snprintf(t, sizeof t, ", %.1f dB", 20 * std::log10(g)); info += t; }
                                    if (std::fabs(a->fileRate - kRate) > 0.5) { std::snprintf(t, sizeof t, ", was %.1f kHz", a->fileRate / 1000); info += t; }
                                    if (std::llabs(a->frames() - drumLen) > 4410) { std::snprintf(t, sizeof t, ", %+.1f s vs drums", (a->frames() - drumLen) / kRate); info += t; }
                                }
                            }
                        }
                    } catch (const std::bad_alloc&) { info = "not enough memory"; ok = false; }
                    if (cancel.load() && !ok) { setTrack(i, kIdle, "", 0); break; }
                    if (!ok) bad.fetch_add(1); else done.fetch_add(1);
                    setTrack(i, ok ? kDone : kError, info, used); prog(1.0f);
                }
            };
            const int th = std::min(n, (int)std::min(4u, std::max(1u, std::thread::hardware_concurrency()))); std::vector<std::thread> pool;
            for (int k = 1; k < th; ++k) { try { pool.emplace_back(run); } catch (...) { break; } }
            run(); for (std::thread& t : pool) t.join();
            std::lock_guard<std::recursive_mutex> q(lock); for (Track& t : tracks) if (t.state == kWorking) { t.state = kIdle; t.info.clear(); }
            outFolder = dir; status = cancel.load() ? "Stopped." : (bad.load() ? std::to_string(bad.load()) + " of " + std::to_string(n) + " tracks failed." : std::to_string(done.load()) + (n == 1 ? " track saved, 44.1 kHz 24 bit." : " tracks saved, 44.1 kHz 24 bit.")); ++revision;
        });
    }

    // --- Lyssna: valt spår, original eller rättat ---
    std::atomic<bool> playing{ false };
    double playPos() { std::lock_guard<std::mutex> q(playLock_); return seekTo_ >= 0 ? seekTo_ : pos_; }
    // Läget räknas i originalets tid eller i den rättade tiden, efter det ljud som är laddat. Under spelning tonas ljudet ner i 5 ms före hoppet.
    void seek(double p) { std::lock_guard<std::mutex> q(playLock_); p = std::max(0.0, p); if (playing.load() && buf_) seekTo_ = p; else { pos_ = p; seekTo_ = -1; } }
    uint64_t wantedPreview() { std::lock_guard<std::recursive_mutex> q(lock); if (selected < 0 || selected >= (int)tracks.size()) return 0; const bool sy = switchOn(params[kParamSynced].load()) && grid.valid(); uint64_t h = sy ? keyFor(grid, settings()) + (uint64_t)tracks[selected].mode + 1 : 77; for (char c : tracks[selected].path) h = (h ^ (unsigned char)c) * 1099511628211ull; return h ? h : 1; }
    uint64_t loadedPreview() const { return previewKey_.load(); }
    bool previewSynced() { std::lock_guard<std::mutex> q(playLock_); return bufSynced_; }
    // Hämtar ljudet som ska spelas. Läget i låten behålls när man växlar.
    bool preparePreview()
    {
        const uint64_t want = wantedPreview(); if (!want || want == previewKey_.load() || busy.load()) return false;
        return start([this, want]() {
            Track t; AudioPtr a; bool sy; { std::lock_guard<std::recursive_mutex> q(lock); if (selected < 0 || selected >= (int)tracks.size()) return; t = tracks[selected]; sy = switchOn(params[kParamSynced].load()) && grid.valid(); if (selected == drumIndex) a = drums; }
            const bool isDrum = a != nullptr;
            if (!a) { std::lock_guard<std::recursive_mutex> q(lock); if (rawPath_ == t.path) a = raw_; }
            if (!a) a = loadAudio(t.path);
            if (!a) { say("Cannot read " + stemOf(t.path) + "."); playing.store(false); previewKey_.store(want); return; }
            if (!isDrum) { std::lock_guard<std::recursive_mutex> q(lock); raw_ = a; rawPath_ = t.path; }
            Plan p; if (sy) { p = plan(); const bool sm = t.mode == kModeSmooth || (t.mode == kModeAuto && !isDrum && wantsSmooth(*a, p)); a = sm ? renderSmooth(*a, p, [this](float f) { progress.store(f); return !cancel.load(); }) : renderSplice(*a, p); if (!a) return; }
            std::vector<Anchor> map; bool hadMap = false; { std::lock_guard<std::recursive_mutex> q(lock); if (grid.valid()) { map = sy ? p.anchors : makeAnchors(grid, settings()); hadMap = map.size() > 1; } }
            AudioPtr old; { std::lock_guard<std::mutex> q(playLock_); old = buf_; if (seekTo_ >= 0) { pos_ = seekTo_; seekTo_ = -1; } if (hadMap && bufSynced_ != sy) pos_ = std::max(0.0, sy ? mapSrcToDst(map, pos_) : mapDstToSrc(map, pos_)); buf_ = a; bufSynced_ = sy; }
            previewKey_.store(want);
        });
    }
    // CLICK: taktslagen i det som spelas (originalets eller de rättade lägena)
    void updateClicks()
    {
        std::vector<Click> c; { std::lock_guard<std::recursive_mutex> q(lock); if (grid.valid()) { const Settings s = settings(); const std::vector<Anchor> a = makeAnchors(grid, s); const bool sy = previewSynced(); int i = 0; for (const Anchor& x : a) if (x.beat) { c.push_back({ sy ? x.dst : x.src, (((i - grid.one) % s.beatsPerBar) + s.beatsPerBar) % s.beatsPerBar == 0 }); ++i; } } }
        std::lock_guard<std::mutex> q(playLock_); clicks_.swap(c);
    }

    // --- Ljudtråden: ljudet går igenom oförändrat, uppspelningen läggs till ---
    void processAudio(const float* inL, const float* inR, float* outL, float* outR, int n, bool acc)
    {
        if (!outL || n <= 0) return;
        for (int i = 0; i < n; ++i) { const float a = inL ? inL[i] : 0.0f, b = inR ? inR[i] : a; if (acc) { outL[i] += a; if (outR) outR[i] += b; } else { outL[i] = a; if (outR) outR[i] = b; } }
        std::unique_lock<std::mutex> q(playLock_, std::try_to_lock);
        const double sr = sr_.load(); const float target = playing.load() ? 1.0f : 0.0f, st = (float)(1.0 / (0.005 * sr));
        if (q.owns_lock() && buf_ && (target > 0 || gain_ > 0)) {
            const std::vector<float>&L = buf_->l, &R = buf_->right(); const long long len = (long long)L.size(); const double step = kRate / sr;
            const bool ck = switchOn(params[kParamClick].load(std::memory_order_relaxed)); size_t c = std::lower_bound(clicks_.begin(), clicks_.end(), pos_, [](const Click& x, double v) { return x.at < v; }) - clicks_.begin();
            for (int i = 0; i < n; ++i) {
                const float tg = seekTo_ >= 0 ? 0.0f : target; if (seekTo_ >= 0 && gain_ <= 0) { pos_ = seekTo_; seekTo_ = -1; clickT_ = -1; c = std::lower_bound(clicks_.begin(), clicks_.end(), pos_, [](const Click& x, double v) { return x.at < v; }) - clicks_.begin(); }
                gain_ = tg > gain_ ? std::min(tg, gain_ + st) : std::max(tg, gain_ - st);
                if (pos_ >= len) { playing.store(false); pos_ = 0; gain_ = 0; break; }
                const long long k = (long long)pos_; const float f = (float)(pos_ - k);
                auto rd = [&](const std::vector<float>& x) { auto X = [&](long long j) { return j >= 0 && j < len ? x[(size_t)j] : 0.0f; }; const float a = X(k - 1), b = X(k), d = X(k + 1), e = X(k + 2); if (f == 0) return b; return b + 0.5f * f * (d - a + f * (2 * a - 5 * b + 4 * d - e + f * (3 * (b - d) + e - a))); };
                float l = rd(L), r = rd(R);
                // Mjukt, lågt träblock (ingen skarp ton)
                if (ck) { while (c < clicks_.size() && clicks_[c].at <= pos_) { clickT_ = 0; clickHz_ = clicks_[c].one ? 880.0 : 587.0; ++c; } if (clickT_ >= 0) { const double t = clickT_ / sr; const float v = (float)(0.11 * std::exp(-t * 90) * std::min(1.0, t * 700) * std::sin(2 * kPi * clickHz_ * t)); l += v; r += v; clickT_ = t > 0.08 ? -1 : clickT_ + 1; } }
                outL[i] += l * gain_; if (outR) outR[i] += r * gain_; pos_ += step;
            }
        }
        float pk = outPeak.load(std::memory_order_relaxed) * (float)std::exp(-n / (0.3 * sr)); for (int i = 0; i < n; ++i) { pk = std::max(pk, std::fabs(outL[i])); if (outR) pk = std::max(pk, std::fabs(outR[i])); } outPeak.store(pk, std::memory_order_relaxed);
    }

    // --- Mallen (.grid): vanlig text med heltal, samma i projektet ---
    std::string gridText()
    {
        std::lock_guard<std::recursive_mutex> q(lock); const Settings s = settings(); std::string o = "TrueSync Grid 1\n"; char b[128];
        auto add = [&](const char* f, long long x) { std::snprintf(b, sizeof b, f, x); o += b; };
        add("bpm %lld\n", std::llround(s.bpm * 100)); add("tighten %lld\n", std::llround(s.tighten * 10000)); add("humanize %lld\n", std::llround(s.humanizeMs * 1000)); add("bar %lld\n", s.beatsPerBar); add("one %lld\n", grid.one); add("length %lld\n", grid.length); add("rate %lld\n", 44100);
        for (const Beat& x : grid.beats) { std::snprintf(b, sizeof b, "b %lld %d\n", std::llround(x.src * 1000), x.kind); o += b; }
        for (const Hit& x : grid.hits) { std::snprintf(b, sizeof b, "h %lld %lld %d\n", std::llround(x.src * 1000), std::llround(x.strength * 1000), x.fix); o += b; }
        for (const TempoChange& t : grid.tempo) { o += "p"; for (const TempoPoint& q : t.p) { std::snprintf(b, sizeof b, " %lld %lld", std::llround(q.at * 1000), std::llround(q.bpm * 100)); o += b; } o += "\n"; }
        for (double x : grid.guards) add("g %lld\n", std::llround(x * 1000));
        if (grid.valid() && planKey_ == keyFor(grid, s)) { add("offset %lld\n", plan_.startOffset); for (const Splice& x : plan_.splices) { std::snprintf(b, sizeof b, "s %lld %d %d %d\n", x.dst, x.fade, x.from, x.to); o += b; } }
        return o + "end\n";
    }
    bool loadGridText(const std::string& t, bool fromEditor)
    {
        if (t.compare(0, 16, "TrueSync Grid 1\n") && t.compare(0, 17, "TrueSync Grid 1\r\n")) return false;
        Grid g; Plan p; long long v[7] = { 12000, 0, 0, 4, 0, 0, 44100 }; bool end = false, hasPlan = false; static const char* const nm[7] = { "bpm", "tighten", "humanize", "bar", "one", "length", "rate" };
        for (size_t i = t.find('\n') + 1; i < t.size();) {
            size_t e = t.find('\n', i); if (e == std::string::npos) e = t.size(); const std::string l = t.substr(i, e - i); i = e + 1; long long a = 0, b = 0, c = 0, d = 0; char w[16] = {};
            const int k = std::sscanf(l.c_str(), "%15s %lld %lld %lld %lld", w, &a, &b, &c, &d); if (k < 1) continue; const std::string n = w;
            if (n == "end") { end = true; break; }
            if (k < 2) return false;
            for (int j = 0; j < 7; ++j) if (n == nm[j]) v[j] = a;
            if (n == "b" && k >= 3) { const double s = a / 1000.0; if (!g.beats.empty() && s <= g.beats.back().src) return false; g.beats.push_back({ s, (int)clampd((double)b, 0, 2) }); }
            if (n == "h" && k >= 4) g.hits.push_back({ a / 1000.0, (float)(b / 1000.0), c ? 1 : 0 });
            if (n == "p" || n == "t") {        // p = fria punkter, t = fyra punkter (v1.1)
                std::vector<long long> x; const char* z = l.c_str() + 1; for (char* e2 = nullptr; ; z = e2) { const long long y = std::strtoll(z, &e2, 10); if (e2 == z) break; x.push_back(y); }
                if (n == "t") { if (x.size() != 5) return false; x = { x[0], 0, x[1], x[4], x[2], x[4], x[3], 0 }; }
                TempoChange t2; double prev = g.tempo.empty() ? -1e12 : g.tempo.back().p.back().at; bool ok = x.size() >= 4 && x.size() <= 400 && !(x.size() & 1) && x[1] == 0 && g.tempo.size() < 1000 && (g.tempo.empty() || !g.tempo.back().open());
                for (size_t j = 0; ok && j < x.size(); j += 2) { const double at = x[j] / 1000.0; ok = at >= prev && (x[j + 1] == 0 ? (j == 0 || j + 2 == x.size()) : (x[j + 1] >= 1000 && x[j + 1] <= 100000)); prev = at; t2.p.push_back({ at, x[j + 1] / 100.0 }); }
                if (!ok) return false;
                g.tempo.push_back(t2);
            }
            if (n == "g") { const double s = a / 1000.0; if (!g.guards.empty() && s < g.guards.back()) return false; g.guards.push_back(s); }
            if (n == "offset") { p.startOffset = (int)a; hasPlan = true; }
            if (n == "s" && k >= 5) { if (b < 1 || b > 5000 || (!p.splices.empty() && a < p.splices.back().dst + p.splices.back().fade)) return false; p.splices.push_back({ a, (int)b, (int)c, (int)d }); }
            if (g.beats.size() > 100000 || g.hits.size() > 1000000) return false;
        }
        if (!end || v[6] != 44100 || v[5] < 0 || g.beats.size() == 1) return false;
        std::sort(g.hits.begin(), g.hits.end(), [](const Hit& a, const Hit& b) { return a.src < b.src; }); g.one = (int)clampd((double)v[4], -1e6, 1e6); g.length = v[5];
        const float np[4] = { bpmNorm(v[0] / 100.0), (float)clampd(v[1] / 10000.0, 0, 1), (float)clampd(v[2] / 1000.0 / kHumanizeMaxMs, 0, 1), barNorm((int)clampd((double)v[3], 2, 8)) };
        for (int i = 0; i < 4; ++i) { if (fromEditor) { hostBeginEdit(i); setParamFromEditor(i, np[i]); hostEndEdit(i); } else setParam(i, np[i]); }
        std::lock_guard<std::recursive_mutex> q(lock); undo.clear(); grid = g; newBpm = 0;
        if (hasPlan && g.valid()) { p.anchors = makeAnchors(g, settings()); plan_ = p; planKey_ = keyFor(g, settings()); } else planKey_ = 0;
        ++revision; return true;
    }
    bool saveGridFile(const std::string& path) { plan(); const std::string t = gridText(); if (!writeFile(path, (const unsigned char*)t.data(), t.size())) return false; std::lock_guard<std::recursive_mutex> q(lock); gridName = stemOf(path); status = "Grid saved."; changed(); return true; }
    // En öppnad mall gäller för alla spår i listan. Trumspåret i listan tas bort om det inte är mallens eget.
    bool loadGridFile(const std::string& path)
    {
        std::vector<unsigned char> d; if (busy.load() || !readFile(path, d, (size_t)64 << 20) || !loadGridText(std::string(d.begin(), d.end()), true)) return false;
        std::lock_guard<std::recursive_mutex> q(lock); gridName = stemOf(path); if (!drums || drums->frames() != grid.length) { if (drumIndex == 0) { drumIndex = -1; } drums.reset(); peaks.reset(); }
        for (Track& t : tracks) { t.state = kIdle; t.info.clear(); } status = "Grid loaded. Add tracks and press APPLY."; changed(); return true;
    }

    const std::vector<unsigned char>& saveState()
    {
        std::lock_guard<std::recursive_mutex> q(lock); std::vector<unsigned char> o; auto raw = [&](const void* p, size_t n) { const unsigned char* b = (const unsigned char*)p; o.insert(o.end(), b, b + n); }; auto i32 = [&](int32_t x) { raw(&x, 4); }; auto str = [&](const std::string& s) { i32((int32_t)s.size()); raw(s.data(), s.size()); };
        raw("TSyn", 4); i32(1); i32(kNumParams); for (int i = 0; i < kNumParams; ++i) { const float f = params[i].load(); raw(&f, 4); }
        str(gridText()); str(gridName); str(outFolder); i32(drumIndex); i32((int32_t)tracks.size()); for (const Track& t : tracks) { str(t.path); i32(t.mode); }
        raw("TEnd", 4); chunk.swap(o); return chunk;
    }
    bool loadState(const void* ptr, size_t size)
    {
        const unsigned char* d = (const unsigned char*)ptr; size_t p = 0; auto get = [&](void* o, size_t n) { if (n > size - p) return false; std::memcpy(o, d + p, n); p += n; return true; };
        auto str = [&](std::string& s) { int32_t n = 0; if (!get(&n, 4) || n < 0 || (size_t)n > size - p) return false; s.assign((const char*)d + p, (size_t)n); p += (size_t)n; return true; };
        char mg[4]; int32_t ver = 0, cnt = 0, di = -1, nt = 0; std::string gt, gn, of; if (!d || size < 12 || !get(mg, 4) || std::memcmp(mg, "TSyn", 4) || !get(&ver, 4) || !get(&cnt, 4) || ver < 1 || cnt < 1 || cnt > 4096) return false;
        float v[kNumParams]; for (int i = 0; i < kNumParams; ++i) v[i] = defaultParam(i); for (int i = 0; i < cnt; ++i) { float f; if (!get(&f, 4)) return false; if (i < kNumParams && f >= 0 && f <= 1) v[i] = f; }
        if (!str(gt) || !str(gn) || !str(of) || !get(&di, 4) || !get(&nt, 4) || nt < 0 || nt > 1000) return false;
        std::vector<Track> tr; for (int i = 0; i < nt; ++i) { Track t; int32_t m = 0; if (!str(t.path) || !get(&m, 4)) return false; t.mode = m >= 0 && m <= 2 ? m : 0; if (i < kMaxTracks) tr.push_back(t); }
        stopWork(); playing.store(false); if (!loadGridText(gt, false)) return false;
        for (int i = 0; i < kNumParams; ++i) params[i].store(v[i]);
        std::lock_guard<std::recursive_mutex> q(lock); tracks = tr; drumIndex = di == 0 && !tr.empty() ? 0 : -1; gridName = gn; outFolder = of; drums.reset(); peaks.reset(); triedDrums = false; selected = 0; raw_.reset(); rawPath_.clear(); status = grid.valid() ? "Ready." : "Load the drum track to begin."; ++revision; return true;
    }

private:
    struct Click { double at; bool one; };
    void setTrack(int i, int st, const std::string& info, int used) { std::lock_guard<std::recursive_mutex> q(lock); if (i < (int)tracks.size()) { tracks[i].state = st; tracks[i].info = info; tracks[i].used = used; ++revision; } }
    void readDrums(const std::string& path, bool newGrid)
    {
        say(newGrid ? "Reading the drum track..." : "Loading..."); AudioPtr a; { std::lock_guard<std::recursive_mutex> q(lock); if (newGrid && drumIndex == 0 && tracks[0].path == path) a = drums; } if (!a) a = loadAudio(path);
        if (!a) { say(newGrid ? "This file cannot be read (WAV and AIFF)." : "The drum track is missing: " + stemOf(path)); return; }
        auto pk = std::make_shared<Peaks>(); pk->build(a); Analysis an; if (newGrid) { an = analyze(*a, settings().beatsPerBar, [this](float f) { progress.store(f); return !cancel.load(); }, hostBpm.load()); if (cancel.load()) return; }
        std::lock_guard<std::recursive_mutex> q(lock);
        if (newGrid) {
            for (Beat& b : an.grid.beats) b.src = quant(b.src);
            for (Hit& h : an.grid.hits) h.src = quant(h.src);
            for (double& x : an.grid.guards) x = quant(x);
            if (drumIndex == 0 && tracks[0].path == path) remember(); else { undo.clear(); gridName = stemOf(path); Track t; t.path = path; for (size_t i = 0; i < tracks.size(); ++i) if (tracks[i].path == path) { tracks.erase(tracks.begin() + (long)i); break; } if (drumIndex == 0 && !tracks.empty()) tracks[0] = t; else tracks.insert(tracks.begin(), t); drumIndex = 0; selected = 0; }
            { const Grid old = grid; const bool same = drumIndex == 0 && !undo.empty() && !old.tempo.empty(); grid = an.grid; if (same) followMusic(old); } for (Track& t : tracks) { t.state = kIdle; t.info.clear(); }
            if (grid.valid()) { newBpm = std::floor(stats(grid).avg * 100 + 0.5) / 100;   // två decimaler, som i Live
                status = "Check the grid: listen with CLICK, then press APPLY."; } else status = "No steady beat was found in this file.";
        } else status = a->frames() == grid.length ? "Ready." : "The drum track has changed since the grid was made.";
        drums = a; peaks = pk; triedDrums = true; ++revision; if (newGrid) notifyHost.store(true);   // värden får veta det från fönstrets tråd
    }

    std::thread worker_; Plan plan_; uint64_t planKey_ = 0;
    std::mutex playLock_; AudioPtr buf_; bool bufSynced_ = false; double pos_ = 0, seekTo_ = -1; float gain_ = 0; std::vector<Click> clicks_; double clickT_ = -1, clickHz_ = 587;
    AudioPtr raw_; std::string rawPath_; std::atomic<uint64_t> previewKey_{ 0 }; std::atomic<double> sr_{ 44100.0 };
};

void editorOpen(Core* core, void* parentWindow);
void editorClose(Core* core);
struct RenderView { int hoverX = -1, hoverY = -1, backLang = -1; double from = 0, perPixel = 0; int select = -1, tempo = -1; };
bool editorRenderPng(Core* core, const wchar_t* path, const RenderView& v);

} // namespace truesync
