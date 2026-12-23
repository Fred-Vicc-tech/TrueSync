// TrueSyncDSP.h - ljudmotorn (ren C++): hittar slagen och taktslagen i trumspåret, räknar ut griden och
// rättar ett spår efter den. Allt räknas i 44,1 kHz; exporten är 24 bitar.
//
//   SPLICE: ljudet spelas oförändrat och hoppar några få samplingar i korta övertoningar mellan slagen.
//           Skarvpunkterna räknas ut från trumspåret och är desamma för alla spår (summan av spåren bevaras).
//   SMOOTH: fasvokoder med låsta toppar, samma tidskarta, för långa toner.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace truesync {

const double kPi = 3.14159265358979323846;
const double kRate = 44100.0;
const double kHumanizeMaxMs = 25.0;             // som i TrueStep

inline double clampd(double x, double lo, double hi) { return x < lo ? lo : (x > hi ? hi : x); }

struct Audio
{
    std::vector<float> l, r; int channels = 2; double fileRate = kRate;
    long long frames() const { return (long long)l.size(); }
    const std::vector<float>& right() const { return channels > 1 ? r : l; }
};
typedef std::shared_ptr<Audio> AudioPtr;
typedef std::function<bool(float)> Progress;    // false = avbryt

// ---------------------------------------------------------------------------
// Filer
// ---------------------------------------------------------------------------
inline uint32_t rdLE(const unsigned char* p, int n) { uint32_t v = 0; for (int i = n - 1; i >= 0; --i) v = (v << 8) | p[i]; return v; }
inline uint32_t rdBE(const unsigned char* p, int n) { uint32_t v = 0; for (int i = 0; i < n; ++i) v = (v << 8) | p[i]; return v; }

inline double besselI0(double x) { double s = 1, t = 1; for (int k = 1; k < 40; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; if (t < 1e-14 * s) break; } return s; }

// Omsampling till 44,1 kHz (Kaiser-fönstrad sinc)
inline std::vector<float> resampleTo441(const std::vector<float>& x, double fs)
{
    if (std::fabs(fs - kRate) < 0.01 || x.empty()) return x;
    const double step = fs / kRate, fc = std::min(1.0, kRate / fs) * 0.97, half = 48.0 / fc;
    const int P = 512, H = (int)std::ceil(half);
    std::vector<float> tab((size_t)(H + 1) * P + 2, 0.0f);
    const double beta = 10.0, ib = 1.0 / besselI0(beta);
    for (size_t i = 0; i < tab.size(); ++i) {
        const double t = (double)i / P, u = t / half;
        if (u >= 1.0) continue;
        const double a = kPi * fc * t;
        tab[i] = (float)(fc * (a < 1e-9 ? 1.0 : std::sin(a) / a) * besselI0(beta * std::sqrt(1 - u * u)) * ib);
    }
    std::vector<float> y((size_t)std::ceil(x.size() / step));
    const long long n = (long long)x.size();
    for (size_t i = 0; i < y.size(); ++i) {
        const double c = i * step; const long long a = std::max(0LL, (long long)std::ceil(c - half)), b = std::min(n - 1, (long long)std::floor(c + half));
        double s = 0;
        for (long long k = a; k <= b; ++k) { const double q = std::fabs(k - c) * P; const size_t j = (size_t)q; const float fr = (float)(q - j); s += x[(size_t)k] * (tab[j] + fr * (tab[j + 1] - tab[j])); }
        y[i] = (float)s;
    }
    return y;
}

inline AudioPtr decodeAudioFile(const unsigned char* d, size_t n)
{
    if (!d || n < 44) return nullptr;
    int ch = 0, bits = 0; bool flt = false, be = false, unsigned8 = false;
    double rate = 0; const unsigned char* data = nullptr; size_t bytes = 0;
    if (!std::memcmp(d, "RIFF", 4) && !std::memcmp(d + 8, "WAVE", 4)) {
        size_t p = 12; unsigned8 = true;
        while (p + 8 <= n) {
            const size_t len = rdLE(d + p + 4, 4), body = p + 8, avail = std::min(len, n - body);
            if (!std::memcmp(d + p, "fmt ", 4) && avail >= 16) {
                int tag = (int)rdLE(d + body, 2); ch = (int)rdLE(d + body + 2, 2); rate = rdLE(d + body + 4, 4); bits = (int)rdLE(d + body + 14, 2);
                if (tag == 0xFFFE && avail >= 26) tag = (int)rdLE(d + body + 24, 2);
                if (tag != 1 && tag != 3) return nullptr;
                flt = tag == 3;
            } else if (!std::memcmp(d + p, "data", 4)) { data = d + body; bytes = avail; if (ch) break; }
            if (len > n - body) break;
            p = body + len + (len & 1);
        }
    } else if (!std::memcmp(d, "FORM", 4) && (!std::memcmp(d + 8, "AIFF", 4) || !std::memcmp(d + 8, "AIFC", 4))) {
        be = true; size_t p = 12;
        while (p + 8 <= n) {
            const size_t len = rdBE(d + p + 4, 4), body = p + 8, avail = std::min(len, n - body);
            if (!std::memcmp(d + p, "COMM", 4) && avail >= 18) {
                ch = (int)rdBE(d + body, 2); bits = (int)rdBE(d + body + 6, 2);
                rate = std::ldexp((double)rdBE(d + body + 10, 4), (int)(rdBE(d + body + 8, 2) & 0x7FFF) - 16383 - 31);
                if (d[11] == 'C' && avail >= 22) {
                    const unsigned char* c = d + body + 18;
                    if (!std::memcmp(c, "sowt", 4)) be = false;
                    else if (!std::memcmp(c, "fl32", 4) || !std::memcmp(c, "FL32", 4)) { flt = true; bits = 32; }
                    else if (std::memcmp(c, "NONE", 4) && std::memcmp(c, "twos", 4) && std::memcmp(c, "in24", 4)) return nullptr;
                }
            } else if (!std::memcmp(d + p, "SSND", 4) && avail > 8) { const size_t off = rdBE(d + body, 4); if (off > avail - 8) return nullptr; data = d + body + 8 + off; bytes = avail - 8 - off; }
            if (len > n - body) break;
            p = body + len + (len & 1);
        }
    } else return nullptr;
    if (!data || ch < 1 || ch > 64 || !(rate >= 8000 && rate <= 400000) || (bits != 8 && bits != 16 && bits != 24 && bits != 32 && !(flt && bits == 64)) || (flt && bits < 32)) return nullptr;
    const int bs = bits / 8;
    const size_t frames = std::min(bytes / ((size_t)bs * ch), (size_t)(rate * 3600.0));
    if (!frames) return nullptr;
    auto one = [&](const unsigned char* p) -> float {
        double v = 0;
        if (flt) {
            unsigned char t[8]; for (int i = 0; i < bs; ++i) t[i] = be ? p[bs - 1 - i] : p[i];
            if (bs == 4) { float f; std::memcpy(&f, t, 4); v = f; } else std::memcpy(&v, t, 8);
        } else if (bs == 1) v = unsigned8 ? (p[0] - 128) / 128.0 : (signed char)p[0] / 128.0;
        else { const uint32_t u = (be ? rdBE(p, bs) : rdLE(p, bs)) << (32 - bits); v = (int32_t)u / 2147483648.0; }
        return std::isfinite(v) ? (float)clampd(v, -16.0, 16.0) : 0.0f;
    };
    auto a = std::make_shared<Audio>();
    a->channels = ch > 1 ? 2 : 1; a->fileRate = rate;
    a->l.resize(frames); if (ch > 1) a->r.resize(frames);
    for (size_t i = 0; i < frames; ++i) { const unsigned char* p = data + i * bs * ch; a->l[i] = one(p); if (ch > 1) a->r[i] = one(p + bs); }
    a->l = resampleTo441(a->l, rate); if (ch > 1) a->r = resampleTo441(a->r, rate);
    return a;
}

// 44,1 kHz, 24 bitar. gain används bara om ljudet annars skulle gå över 0 dB.
inline std::vector<unsigned char> encodeWav24(const Audio& a, double gain, long long length = 0)      // length > ljudet: fylls ut med tystnad
{
    const int ch = a.channels; const size_t have = a.l.size(), n = std::max(have, (size_t)std::max(0LL, length)), bytes = n * 3 * ch, pad = bytes & 1;
    std::vector<unsigned char> o; o.reserve(44 + bytes + pad);
    auto le = [&](uint32_t v, int k) { for (int i = 0; i < k; ++i) o.push_back((unsigned char)(v >> (8 * i))); };
    auto tag = [&](const char* t) { o.insert(o.end(), t, t + 4); };
    tag("RIFF"); le((uint32_t)(36 + bytes + pad), 4); tag("WAVE"); tag("fmt "); le(16, 4); le(1, 2); le(ch, 2); le(44100, 4); le(44100 * 3 * ch, 4); le(3 * ch, 2); le(24, 2);
    tag("data"); le((uint32_t)bytes, 4);
    for (size_t i = 0; i < n; ++i) for (int c = 0; c < ch; ++c) {
        const double v = std::floor((i < have ? (c ? a.r[i] : a.l[i]) : 0.0f) * gain * 8388608.0 + 0.5);
        le((uint32_t)(int32_t)clampd(v, -8388608.0, 8388607.0), 3);
    }
    if (pad) o.push_back(0);
    return o;
}
inline double peakOf(const Audio& a) { double p = 0; for (float x : a.l) p = std::max(p, (double)std::fabs(x)); if (a.channels > 1) for (float x : a.r) p = std::max(p, (double)std::fabs(x)); return p; }

// ---------------------------------------------------------------------------
// FFT
// ---------------------------------------------------------------------------
typedef std::complex<float> cf;
inline cf cmul(cf a, cf b) { return cf(a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real()); }
struct Fft
{
    int n; std::vector<cf> w; std::vector<int> rev;
    explicit Fft(int size) : n(size), w(size / 2), rev(size)
    {
        int lg = 0; while ((1 << lg) < n) ++lg;
        for (int i = 0; i < n / 2; ++i) w[i] = cf((float)std::cos(2 * kPi * i / n), (float)-std::sin(2 * kPi * i / n));
        for (int i = 0; i < n; ++i) { int r = 0; for (int b = 0; b < lg; ++b) if (i >> b & 1) r |= 1 << (lg - 1 - b); rev[i] = r; }
    }
    void run(cf* x) const
    {
        for (int i = 0; i < n; ++i) if (rev[i] > i) std::swap(x[i], x[rev[i]]);
        for (int k = 0; k < n; k += 4) {                       // de två första stegen utan multiplikation
            const cf a = x[k] + x[k + 1], b = x[k] - x[k + 1], c = x[k + 2] + x[k + 3], d = x[k + 2] - x[k + 3], e(d.imag(), -d.real());
            x[k] = a + c; x[k + 2] = a - c; x[k + 1] = b + e; x[k + 3] = b - e;
        }
        for (int m = 4; m < n; m <<= 1) {
            const int st = n / (2 * m);
            for (int k = 0; k < n; k += 2 * m) for (int j = 0; j < m; ++j) {
                const cf a = x[k + j], b = x[k + j + m], t = w[j * st];
                const float br = b.real() * t.real() - b.imag() * t.imag(), bi = b.real() * t.imag() + b.imag() * t.real();
                x[k + j] = cf(a.real() + br, a.imag() + bi); x[k + j + m] = cf(a.real() - br, a.imag() - bi);
            }
        }
    }
};

// ---------------------------------------------------------------------------
// Griden
// ---------------------------------------------------------------------------
enum BeatKind { kFound = 0, kEstimated = 1, kUser = 2 };
struct Beat { double src; int kind; };
struct Hit { double src; float strength; int fix; double move = 0; };       // fix 1 = exakt på närmaste 16-del, 2 = flyttat move samplingar (i originalets tid)
// Tempolinjen: fria punkter genom hela låten. at = taktslag räknat från ettan (grid.one), så att punkterna följer musiken när griden ändras.
// bpm 0 = låtens fasta BPM. Den första punkten ligger alltid där: allt före den går i låtens BPM. Efter den sista punkten går linjen rakt fram.
// Två punkter på samma ställe ger ett tvärt hopp. curve = linjens böjning fram till nästa punkt, 0 = rak.
// base = låtens BPM när punkten ställdes. Ändras låtens BPM följer punkten med lika mycket, till närmaste steg om 0,20.
const double kCurveMax = 8.0;
struct TempoPoint
{
    double at, bpm, base = 0, curve = 0;
    double value(double song) const { if (bpm <= 0) return song; if (base <= 0 || std::fabs(song - base) < 0.005) return bpm; return clampd(std::floor((bpm + song - base) * 5 + 0.5) / 5, 10.0, 1000.0); }
};
// Kurvans form, 0 till 1. En bit av kurvan har samma form (böjningen gånger bitens längd), så en ny punkt på den ändrar inget.
inline double curveShape(double u, double k) { return std::fabs(k) < 1e-6 ? u : (1 - std::exp(-k * u)) / (1 - std::exp(-k)); }
inline double curveThrough(double u, double y) { u = clampd(u, 0.02, 0.98); double a = -kCurveMax, b = kCurveMax; for (int i = 0; i < 40; ++i) { const double m = 0.5 * (a + b); if (curveShape(u, m) < y) a = m; else b = m; } return std::floor((a + b) * 500 + 0.5) / 1000; }
struct Grid
{
    std::vector<Beat> beats; std::vector<Hit> hits;
    std::vector<double> guards;  // alla anslag, även flams: där läggs inga skarvar
    int one = 0;                 // ett taktslag som är en etta
    long long length = 0;        // trumspårets längd
    std::vector<TempoPoint> tempo;    // tempolinjens punkter i tidsordning
    bool valid() const { return beats.size() >= 2; }
};
struct Settings { double bpm = 120; double tighten = 0; double humanizeMs = 0; int beatsPerBar = 4; int level = 16; };      // level: hur små slag spåret följer när de rättas (4 = bara taktslagen, 8, 16)

struct Splice { long long dst; int fade; int from, to; };  // ut[n] = in[n - from] -> in[n - to]
struct Anchor { double src, dst; bool beat; };
struct Plan { std::vector<Anchor> anchors; std::vector<Splice> splices; int startOffset = 0; };

// --- HUMANIZE: exakt samma slumpserie som i TrueStep (rosa brus, Hennig m.fl. 2011) ---
inline double hashUnit(unsigned long long x)
{
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    x ^= x >> 31;
    return (double)(x >> 11) * (2.0 / 9007199254740992.0) - 1.0;
}
inline double humanOffsetMs(long long k, double depthMs)
{
    double sum = 0.0;
    for (int j = 0; j < 8; ++j) {
        const long long block = (k >= 0) ? (k >> j) : -(((-k - 1) >> j) + 1);
        sum += hashUnit((unsigned long long)(block + 0x100000000LL) * 16ULL + (unsigned long long)j);
    }
    return clampd(sum / std::sqrt(8 / 3.0), -2.0, 2.0) * 0.5 * depthMs;
}

// --- Slagen i trumspåret ---
struct Onsets { std::vector<float> env; double envHop = 256; std::vector<Hit> hits; std::vector<float> low, high; std::vector<double> guards; std::vector<size_t> kick; double kickLag = 0; };

inline Onsets findOnsets(const Audio& a, const Progress& prog)
{
    Onsets o;
    const long long n = a.frames();
    const std::vector<float>&L = a.l, &R = a.right();
    const int N = 1024, H = 128, B = 24;
    const Fft fft(N);
    std::vector<float> win(N); for (int i = 0; i < N; ++i) win[i] = (float)(0.5 - 0.5 * std::cos(2 * kPi * i / N));
    int edge[B + 1]; for (int b = 0; b <= B; ++b) { const double lo = 30, hi = 16000; edge[b] = std::max(b + 1, (int)std::floor(lo * std::pow(hi / lo, (double)b / B) * N / kRate + 0.5)); }
    const int frames = (int)(n / H) + 1;
    std::vector<float> E((size_t)frames * B), nov(frames, 0.0f), lowE(frames, 0.0f), highE(frames, 0.0f);
    std::vector<cf> x(N);
    double tot = 0; for (long long i = 0; i < n; ++i) tot += (double)L[i] * L[i] + (double)R[i] * R[i];
    const float eps = (float)(std::max(1e-12, tot / (2.0 * std::max(1LL, n))) * N * 0.004);
    for (int f = 0; f < frames; ++f) {
        const long long s = (long long)f * H - N / 2;
        for (int i = 0; i < N; ++i) { const long long k = s + i; x[i] = (k >= 0 && k < n) ? cf(L[k] * win[i], R[k] * win[i]) : cf(0, 0); }
        fft.run(x.data());
        for (int b = 0; b < B; ++b) {
            float e = 0; const int hi = std::max(edge[b] + 1, edge[b + 1]);
            for (int k = edge[b]; k < hi && k < N / 2; ++k) e += std::norm(x[k]) + std::norm(x[N - k]);
            E[(size_t)f * B + b] = std::log(1.0f + e / (eps * (hi - edge[b]) / 8.0f + 1e-20f));
            if (b < 6) lowE[f] += e; else if (b >= 11) highE[f] += e;
        }
        if (prog && (f & 1023) == 0 && !prog(0.6f * f / frames)) return o;
    }
    const int D = 5;                                           // jämför med 15 ms tidigare
    for (int f = D; f < frames; ++f) { float s = 0; for (int b = 0; b < B; ++b) s += std::max(0.0f, E[(size_t)f * B + b] - E[(size_t)(f - D) * B + b]); nov[f] = s / B; }
    // jämnare nivå genom låten: dela med det lokala maxvärdet (4 s)
    const int W = (int)(2.0 * kRate / H);
    std::vector<float> mx(frames, 0.0f);
    { float gm = 0; for (float v : nov) gm = std::max(gm, v);
      const int blk = W / 4; std::vector<float> bm(frames / blk + 1, 0.0f);
      for (int f = 0; f < frames; ++f) bm[f / blk] = std::max(bm[f / blk], nov[f]);
      for (int f = 0; f < frames; ++f) { float m = 0; for (int k = f / blk - 4; k <= f / blk + 4; ++k) if (k >= 0 && k < (int)bm.size()) m = std::max(m, bm[k]); mx[f] = std::max(m, 0.25f * gm) + 1e-9f; } }
    // slagens exakta läge: där kuvertet börjar stiga
    auto absx = [&](long long i) { return i < 0 || i >= n ? 0.0f : std::fabs(L[i]) + std::fabs(R[i]); };
    // Höjdkurva utan djup bas ger skarpare anslag: differens mot 1 ms tidigare
    auto fast = [&](long long c) { float m = 0; for (int k = -10; k <= 10; ++k) m = std::max(m, absx(c + k)); return m; };
    long long last = -100000;
    for (int f = 2; f + 2 < frames; ++f) {
        const float v = nov[f] / mx[f];
        if (v < 0.16f || nov[f] < nov[f - 1] || nov[f] < nov[f + 1] || nov[f] < nov[f - 2] || nov[f] < nov[f + 2]) continue;
        float around = 0; int cnt = 0; for (int k = f - 40; k <= f + 40; ++k) if (k >= 0 && k < frames) { around += nov[k]; ++cnt; }
        if (nov[f] < 1.6f * around / cnt) continue;
        const long long c = (long long)f * H;
        std::vector<float> e; const int step = 11; const long long a0 = c - 1100, a1 = c + 800;
        for (long long q = a0; q <= a1; q += step) e.push_back(fast(q));
        const int E1 = (int)e.size(); int bi = -1; float bs = 0;             // brantaste stigningen (2 ms)
        auto top = [&](int i, int j) { float m = 0; for (int k = std::max(0, i); k < j && k < E1; ++k) m = std::max(m, e[k]); return m; };
        for (int i = 6; i + 8 < E1; ++i) { const float r = top(i, i + 8) - top(i - 6, i); if (r > bs) { bs = r; bi = i; } }
        if (bi < 0 || top(bi, bi + 8) < 1e-4f) continue;
        // Ett riktigt anslag är starkare än de 12 ms före det, i hela ljudet eller i diskanten (inte bara en våg i en kicksvans)
        const long long q0 = a0 + (long long)bi * step; float da = 0, db = 0, la = 0, lb = 0;
        auto dif = [&](long long i) { return i < 1 || i >= n ? 0.0f : std::fabs(L[i] - L[i - 1]) + std::fabs(R[i] - R[i - 1]); };
        for (long long k = q0 - 530; k < q0 - 20; ++k) { db = std::max(db, dif(k)); lb = std::max(lb, absx(k)); }
        for (long long k = q0 - 20; k < q0 + 300; ++k) { da = std::max(da, dif(k)); la = std::max(la, absx(k)); }
        if (da < 1.4f * db && la < 1.25f * lb) continue;
        const float base = top(bi - 6, bi), th = base + 0.2f * bs; int i = bi; while (i < E1 - 1 && e[i] <= th) ++i;
        const long long at = a0 + (long long)i * step;
        if (at - last < (long long)(0.030 * kRate)) { if (!o.hits.empty() && v > o.hits.back().strength) o.hits.back().strength = v; continue; }
        o.hits.push_back({ (double)std::max(0LL, at), v, 0 }); last = at;
    }
    o.envHop = 2 * H; o.env.resize(frames / 2); o.low.resize(frames / 2); o.high.resize(frames / 2);
    for (int f = 0; f < frames / 2; ++f) { o.env[f] = std::max(nov[2 * f], 2 * f + 1 < frames ? nov[2 * f + 1] : 0.0f) / mx[2 * f]; o.low[f] = lowE[2 * f]; o.high[f] = highE[2 * f]; }
    return o;
}

// --- Kicken: anslag i basen, lägena mätta mot kickens egen genomsnittliga vågform (under 1 ms) ---
struct LowHit { double src; float strength; };
inline std::vector<LowHit> findKicks(const Audio& a)
{
    const long long n = a.frames(); std::vector<LowHit> out; if (n < 44100) return out;
    std::vector<float> m((size_t)n), lp; { const std::vector<float>& R = a.right(); for (long long i = 0; i < n; ++i) m[i] = 0.5f * (a.l[i] + R[i]); } lp = m;
    { // lågpass 150 Hz, fram och tillbaka (ingen tidsförskjutning)
        const double w = 2 * kPi * 150 / kRate, al = std::sin(w) / (2 * 0.7071), c = std::cos(w), a0 = 1 + al, b0 = (1 - c) / 2 / a0, b1 = (1 - c) / a0, a1 = -2 * c / a0, a2 = (1 - al) / a0;
        for (int pass = 0; pass < 2; ++pass) { double z1 = 0, z2 = 0; for (long long i = 0; i < n; ++i) { const double x = lp[i], y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b0 * x - a2 * y; lp[i] = (float)y; } std::reverse(lp.begin(), lp.end()); }
    }
    const int H = 32, W = 22, B = 48; const int f = (int)(n / H); std::vector<double> cs(f + 1, 0.0); for (int i = 0; i < f; ++i) { double e = 0; for (int k = 0; k < H; ++k) e += (double)lp[(size_t)i * H + k] * lp[(size_t)i * H + k]; cs[i + 1] = cs[i] + e; }
    std::vector<float> F(f, 0.0f), D(f, 0.0f); for (int i = 0; i + W < f; ++i) F[i] = (float)std::sqrt((cs[i + W] - cs[i]) / (W * H));
    const int blk = 700; std::vector<float> bm(f / blk + 1, 0.0f); float gm = 0; for (int i = 0; i < f; ++i) { bm[i / blk] = std::max(bm[i / blk], F[i]); gm = std::max(gm, F[i]); }
    if (gm < 1e-4f) return out;
    auto lmax = [&](int i) { float q = 0.2f * gm; for (int k = i / blk - 2; k <= i / blk + 2; ++k) if (k >= 0 && k < (int)bm.size()) q = std::max(q, bm[k]); return q; };
    for (int i = B + W; i < f; ++i) { float q = 0; for (int k = i - W - B; k <= i - W; k += 4) q = std::max(q, F[k]); if (F[i] > 1.8f * q && F[i] > 0.22f * lmax(i)) D[i] = F[i] - q; }
    std::vector<long long> c; std::vector<float> st;
    for (int i = 1; i + 1 < f; ++i) { if (D[i] <= 0) continue; bool top = true; for (int k = std::max(0, i - 40); k <= std::min(f - 1, i + 40) && top; ++k) if (D[k] > D[i] || (D[k] == D[i] && k < i)) top = false; if (top) { if (!c.empty() && (long long)i * H - c.back() < 3000) continue; c.push_back((long long)i * H); st.push_back(F[i] / lmax(i)); } }
    if (c.size() < 4) return out;
    const int P = 660, T = 2400, S = 900, G = 6; auto X = [&](long long i) { return i >= 0 && i < n ? lp[(size_t)i] : 0.0f; };
    std::vector<size_t> ord(c.size()); for (size_t i = 0; i < ord.size(); ++i) ord[i] = i; std::sort(ord.begin(), ord.end(), [&](size_t x, size_t y) { return st[x] > st[y]; });
    std::vector<float> t(T); for (int k = 0; k < T; ++k) t[k] = X(c[ord[ord.size() / 4]] - P + k);
    auto match = [&](long long at, double& best) { best = -1; long long bi = at; double tt = 0; for (int k = 0; k < T; k += G) tt += (double)t[k] * t[k];
        auto corr = [&](long long o) { double xy = 0, xx = 0; for (int k = 0; k < T; k += G) { const double x = X(o - P + k); xy += x * t[k]; xx += x * x; } return xx > 0 && tt > 0 ? xy / std::sqrt(xx * tt) : -1.0; };
        for (long long o = at - S; o <= at + S; o += 12) { const double r = corr(o); if (r > best) { best = r; bi = o; } } const long long b0 = bi; for (long long o = b0 - 11; o <= b0 + 11; ++o) { const double r = corr(o); if (r > best) { best = r; bi = o; } } return bi; };
    const size_t use = std::min((size_t)80, std::max((size_t)4, ord.size() / 2)); std::vector<float> full(T, 0.0f);
    for (int it = 0; it < 3; ++it) { std::vector<double> sum(T, 0.0), fs(T, 0.0); int cnt = 0; for (size_t i = 0; i < use; ++i) { double r; const long long o = match(c[ord[i]], r); if (r < 0.7) continue; ++cnt; for (int k = 0; k < T; ++k) { sum[k] += X(o - P + k); const long long q = o - P + k; fs[k] += q >= 0 && q < n ? m[(size_t)q] : 0.0f; } } if (cnt < 3) break; for (int k = 0; k < T; ++k) { t[k] = (float)(sum[k] / cnt); full[k] = (float)(fs[k] / cnt); } }
    auto rise = [&](const std::vector<float>& x, double th) { float pk = 0; for (float v : x) pk = std::max(pk, std::fabs(v)); for (int k = 0; k < T; ++k) if (std::fabs(x[k]) > th * pk) return k; return P; };
    const int tl = rise(t, 0.25); int lead = tl - rise(full, 0.2); if (lead < 0 || lead > 440) lead = 60;      // anslaget börjar strax före basvågen
    std::vector<float> seg(T);
    for (size_t i = 0; i < c.size(); ++i) { double r; const long long o = match(c[i], r); double at; if (r > 0.72) at = (double)(o - P + tl); else { for (int k = 0; k < T; ++k) seg[k] = X(c[i] - P + k); at = (double)(c[i] - P + rise(seg, 0.25)); } at -= lead; if (at >= 0 && (out.empty() || at > out.back().src + 2500)) out.push_back({ at, std::min(1.0f, st[i]) }); }
    return out;
}

// Varje slag får ett enda läge: kickens om den finns, annars det som hördes. guards = alla anslag (där får det inte skarvas).
inline void mergeKicks(Onsets& o, const std::vector<LowHit>& kicks)
{
    std::vector<Hit> all; size_t j = 0; std::vector<double> d; for (const Hit& h : o.hits) o.guards.push_back(h.src); for (const LowHit& k : kicks) o.guards.push_back(k.src); std::sort(o.guards.begin(), o.guards.end());
    for (const LowHit& k : kicks) {
        while (j < o.hits.size() && o.hits[j].src < k.src - 0.038 * kRate) all.push_back(o.hits[j++]);
        float s = 0.6f + 0.4f * k.strength; double lead = 0; for (; j < o.hits.size() && o.hits[j].src <= k.src + 0.025 * kRate; ++j) { s = std::max(s, o.hits[j].strength); if (o.hits[j].strength > 0.5f && lead == 0) lead = k.src - o.hits[j].src; }
        if (lead != 0) d.push_back(lead); all.push_back({ k.src, s, 0 }); o.kick.push_back(all.size() - 1);
    }
    while (j < o.hits.size()) all.push_back(o.hits[j++]);
    o.hits.swap(all); if (d.size() >= 12) { std::sort(d.begin(), d.end()); o.kickLag = d[d.size() / 2]; }
    for (const LowHit& k : kicks) { const int f = (int)(k.src / o.envHop + 0.5); for (int q = -1; q <= 1; ++q) if (f + q >= 0 && f + q < (int)o.env.size()) o.env[f + q] = std::max(o.env[f + q], (q ? 0.5f : 1.0f) * (0.5f + 0.5f * k.strength)); }
}

// --- Taktslagen: tempo med autokorrelation, sedan den bästa jämna vägen genom slagen (dynamisk programmering) ---
inline std::vector<double> trackBeats(const std::vector<float>& env, double period0, const std::vector<double>* local)
{
    const int n = (int)env.size();
    std::vector<double> C(n); std::vector<int> P(n, -1);
    const double tight = local ? 400.0 : 120.0;
    double best = -1e18; int bi = n - 1;
    for (int t = 0; t < n; ++t) {
        const double per = local ? (*local)[t] : period0;
        double m = 0; int mi = -1;
        for (int q = t - (int)(1.6 * per); q <= t - (int)(0.6 * per); ++q) {
            if (q < 0) continue;
            const double g = std::log((t - q) / per), s = C[q] - tight * g * g * 0.1;
            if (mi < 0 || s > m) { m = s; mi = q; }
        }
        C[t] = env[t] + (mi >= 0 ? std::max(0.0, m) : 0.0); P[t] = mi >= 0 && m > 0 ? mi : -1;
        if (t > n - (int)(1.5 * period0) && C[t] > best) { best = C[t]; bi = t; }
    }
    std::vector<double> b; for (int t = bi; t >= 0; t = P[t]) b.push_back(t);
    std::reverse(b.begin(), b.end());
    return b;
}

// hint = projektets tempo i värden: finns en tydlig puls inom 6 % av det väljs den (rätt tempo, inte hälften eller dubbelt)
inline double estimatePeriod(const std::vector<float>& env, double hop, double hint = 0, bool* usedHint = nullptr)   // i env-rutor
{
    const int n = (int)env.size(); const double fr = kRate / hop;
    double mean = 0; for (float v : env) mean += v; mean /= std::max(1, n);
    const int maxLag = std::min(n - 1, (int)(4 * 60.0 / 50 * fr) + 2);
    std::vector<double> ac(maxLag + 2, 0.0);
    for (int l = 1; l <= maxLag; ++l) { double s = 0; for (int i = l; i < n; ++i) s += (env[i] - mean) * (env[i - l] - mean); ac[l] = std::max(0.0, s / n); }
    auto at = [&](double l) { const int i = (int)l; if (i < 1 || i + 1 > maxLag) return 0.0; double m = 0; const int w = std::max(1, (int)(l * 0.012)); for (int k = i - w; k <= i + 1 + w; ++k) if (k >= 1 && k <= maxLag) m = std::max(m, ac[k]); return m; };
    double best = -1, bl = 0.5 * fr, raw = 0, hs = -1, hl = 0;
    for (double bpm = 50; bpm <= 230; bpm *= 1.003) {
        const double l = 60.0 / bpm * fr, pr = std::log(bpm / 112.0) / std::log(2.0) / 0.75;
        const double r = at(l) + 0.6 * at(2 * l) + 0.5 * at(4 * l) + 0.2 * at(3 * l), s = r * std::exp(-0.5 * pr * pr);
        raw = std::max(raw, r); if (s > best) { best = s; bl = l; }
        if (hint > 0 && std::fabs(bpm / hint - 1) < 0.06 && r > hs) { hs = r; hl = l; }
    }
    if (usedHint) *usedHint = false;
    if (hs > 0.45 * raw) { if (usedHint) *usedHint = true; return hl; }
    return bl;
}

// Slagen som inte hittats (kEstimated) läggs jämnt mellan de säkra, och griden fylls ut till filens början och slut
inline void fillGrid(Grid& g)
{
    std::vector<Beat>& b = g.beats;
    int a = -1, firstSafe = -1, lastSafe = -1;
    for (int i = 0; i < (int)b.size(); ++i) if (b[i].kind != kEstimated) {
        if (a >= 0) for (int k = a + 1; k < i; ++k) b[k].src = b[a].src + (b[i].src - b[a].src) * (k - a) / (i - a);
        if (firstSafe < 0) firstSafe = i;
        a = lastSafe = i;
    }
    if (firstSafe < 0 || lastSafe - firstSafe < 1) return;
    const int q = std::min(8, lastSafe - firstSafe);
    const double p0 = (b[firstSafe + q].src - b[firstSafe].src) / q, p1 = (b[lastSafe].src - b[lastSafe - q].src) / q;
    if (!(p0 > 100) || !(p1 > 100)) return;
    b.resize(lastSafe + 1);
    while (b.back().src < g.length) b.push_back({ b.back().src + p1, kEstimated });
    b.erase(b.begin(), b.begin() + firstSafe); g.one -= firstSafe;
    std::vector<Beat> pre; for (double s = b[0].src - p0; ; s -= p0) { pre.push_back({ s, kEstimated }); if (s <= 0) break; }
    std::reverse(pre.begin(), pre.end());
    b.insert(b.begin(), pre.begin(), pre.end()); g.one += (int)pre.size();
}

inline Grid gridFromBeats(const Onsets& o, std::vector<double> bt, long long length, int bar)
{
    Grid g; g.length = length; g.hits = o.hits; g.guards = o.guards;
    std::vector<char> isKick(o.hits.size(), 0); for (size_t k : o.kick) isKick[k] = 1;
    if (o.hits.size() < 4 || bt.size() < 4) return g;
    const double first = o.hits.front().src, last = o.hits.back().src;
    std::vector<double> st; std::vector<char> kb;
    for (double t : bt) {
        const double c = t * o.envHop;
        const double w = 0.055 * kRate; int bi = -1; double bs = 0;
        auto it = std::lower_bound(o.hits.begin(), o.hits.end(), c - w, [](const Hit& h, double v) { return h.src < v; });
        for (; it != o.hits.end() && it->src <= c + w; ++it) { const double d = (it->src - c) / (0.025 * kRate), s = it->strength * std::exp(-0.5 * d * d); if (s > bs) { bs = s; bi = (int)(it - o.hits.begin()); } }
        if (c < first - w || c > last + w) continue;
        if (bi >= 0 && bs > 0.05 && (g.beats.empty() || o.hits[bi].src > g.beats.back().src + 0.1 * kRate)) { g.beats.push_back({ o.hits[bi].src, kFound }); st.push_back(o.hits[bi].strength); kb.push_back(isKick[bi]); }
        else { g.beats.push_back({ c, kEstimated }); st.push_back(0); kb.push_back(0); }
    }
    // Bär kicken takten? Då läggs virvelslag utan kick lika långt före eller efter griden som när de spelas ihop med kicken
    { int f = 0, k = 0; for (size_t i = 0; i < kb.size(); ++i) { f += g.beats[i].kind == kFound; k += kb[i]; } if (o.kickLag != 0 && k * 2 > f) for (size_t i = 0; i < kb.size(); ++i) if (g.beats[i].kind == kFound && !kb[i] && st[i] > 0.5) g.beats[i].src += o.kickLag; }
    // Ett svagt slag långt från grannarnas mitt är troligen ett mellanslag: räkna ut läget i stället
    std::vector<Beat>& b = g.beats;
    for (int i = 1; i + 1 < (int)b.size(); ++i) if (b[i].kind == kFound && b[i - 1].kind == kFound && b[i + 1].kind == kFound) {
        const double dev = std::fabs(b[i].src - 0.5 * (b[i - 1].src + b[i + 1].src));
        if (dev > 0.035 * kRate && st[i] < 0.35) b[i].kind = kEstimated;
    }
    // Ettan: kicken är ofta starkast på 1 och 3, virveln på 2 och 4 (även när kicken spelar på alla fyra)
    const int nb = std::max(1, bar); std::vector<double> lo(nb, 0.0), hi(nb, 0.0); std::vector<int> cn(nb, 0);
    double ml = 1e-20, mh = 1e-20; for (float v : o.low) ml = std::max(ml, (double)v); for (float v : o.high) mh = std::max(mh, (double)v);
    for (int i = 0; i < (int)b.size(); ++i) if (b[i].kind == kFound) {
        const int f = (int)(b[i].src / o.envHop); double x = 0, y = 0; for (int k = std::max(0, f - 5); k < f + 14 && k < (int)o.low.size(); ++k) { if (k >= f) x = std::max(x, (double)o.low[k]); y += o.high[k] / 19.0; }
        lo[i % nb] += std::log10(x / ml + 1e-3) + 3; hi[i % nb] += std::log10(y / mh + 1e-4) + 4; ++cn[i % nb];
    }
    for (int p = 0; p < nb; ++p) if (cn[p]) { lo[p] /= cn[p]; hi[p] /= cn[p]; }
    int bo = 0; double bv = -1e9;
    for (int p = 0; p < nb; ++p) { double v = lo[p]; if (nb == 4) v += 0.6 * lo[(p + 2) % 4] + 0.8 * (hi[(p + 1) % 4] + hi[(p + 3) % 4] - 0.95 * hi[p] - hi[(p + 2) % 4]); if (v > bv + 1e-3) { bv = v; bo = p; } }
    g.one = bo;
    fillGrid(g);
    return g;
}

struct Analysis { Onsets onsets; Grid grid; double period = 0; };
inline Grid buildGrid(const Onsets& o, double periodFrames, long long length, int bar, std::vector<double>* outBeats = nullptr)
{
    std::vector<double> bt = trackBeats(o.env, periodFrames, nullptr);
    if (bt.size() >= 8) {      // andra varvet följer låtens eget tempo
        std::vector<double> loc(o.env.size(), periodFrames), iv; for (size_t i = 1; i < bt.size(); ++i) iv.push_back(bt[i] - bt[i - 1]);
        size_t k = 0;
        for (size_t t = 0; t < loc.size(); ++t) {
            while (k + 1 < iv.size() && bt[k + 1] <= (double)t) ++k;
            if (t > 0 && !(k > 0 && (size_t)bt[k] == t)) { loc[t] = loc[t - 1]; continue; }
            const int a = std::max(0, (int)k - 8), b = std::min((int)iv.size(), (int)k + 9); std::vector<double> q(iv.begin() + a, iv.begin() + b); std::sort(q.begin(), q.end());
            double s = 0; int c = 0; for (size_t i = q.size() / 4; i < q.size() - q.size() / 4; ++i) { s += q[i]; ++c; } loc[t] = clampd(c ? s / c : periodFrames, 0.8 * periodFrames, 1.25 * periodFrames);
        }
        bt = trackBeats(o.env, periodFrames, &loc);
    }
    if (outBeats) *outBeats = bt;
    return gridFromBeats(o, bt, length, bar);
}
inline Analysis analyze(const Audio& a, int bar, const Progress& prog, double hint = 0)
{
    Analysis r; r.onsets = findOnsets(a, prog); mergeKicks(r.onsets, findKicks(a));
    if (r.onsets.env.size() < 100 || r.onsets.hits.size() < 4) return r;
    bool hinted = false; r.period = estimatePeriod(r.onsets.env, r.onsets.envHop, hint, &hinted);
    std::vector<double> bt;
    r.grid = buildGrid(r.onsets, r.period, a.frames(), bar, &bt);
    if (!hinted && bt.size() >= 16) {
        const double bpm = 60.0 * kRate / r.onsets.envHop / r.period;
        auto level = [&](double f) { const long long c = (long long)(f * r.onsets.envHop); float m = 0; for (long long k = std::max(0LL, c - 900); k < c + 1800 && k < a.frames(); ++k) m = std::max(m, std::fabs(a.l[(size_t)k]) + std::fabs(a.right()[(size_t)k])); return std::log(m + 1e-4); };
        auto low = [&](double f) { double m = 0; for (int k = std::max(0, (int)f - 1); k < (int)f + 14 && k < (int)r.onsets.low.size(); ++k) m = std::max(m, (double)r.onsets.low[(size_t)k]); return 0.5 * std::log(m + 1e-9); };
        // Dubbelt för fort? Är vartannat taktslag mycket svagare (bara hi-hat) är det egentligen åttondelar
        double e[2] = { 0, 0 }, on = 0, mid = 0, onLow = 0, midLow = 0; int n[2] = { 0, 0 }, m = 0;
        for (size_t i = 0; i < bt.size(); ++i) { e[i & 1] += level(bt[i]); ++n[i & 1]; if (i + 1 < bt.size()) { const double h = 0.5 * (bt[i] + bt[i + 1]); on += level(bt[i]); mid += level(h); onLow += low(bt[i]) - level(bt[i]); midLow += low(h) - level(h); ++m; } }
        std::vector<double> h;
        if (bpm > 100 && std::fabs(e[0] / n[0] - e[1] / n[1]) > 0.6) { for (size_t i = e[0] / n[0] > e[1] / n[1] ? 0 : 1; i < bt.size(); i += 2) h.push_back(bt[i]); r.period *= 2; }
        // Hälften för långsamt? Kick på varje taktslag och virvel på varje mellanslag är egentligen 1-2-3-4 i dubbel fart
        else if (bpm < 115 && std::fabs(on - mid) / m < 0.5 && std::fabs(onLow - midLow) / m > 0.5) { r.period *= 0.5; r.grid = buildGrid(r.onsets, r.period, a.frames(), bar); }
        if (h.size() >= 4) r.grid = gridFromBeats(r.onsets, h, a.frames(), bar);
    }
    if (prog) prog(1.0f);
    return r;
}

struct Stats { double avg = 0, lo = 0, hi = 0, worstMs = 0; };
inline Stats stats(const Grid& g)
{
    Stats s; int a = -1, z = -1;
    for (int i = 0; i < (int)g.beats.size(); ++i) if (g.beats[i].kind != kEstimated) { if (a < 0) a = i; z = i; }
    if (a < 0 || z - a < 1) return s;
    const double per = (g.beats[z].src - g.beats[a].src) / (z - a); s.avg = 60 * kRate / per; s.lo = 1e9;
    for (int i = a; i + 4 <= z; ++i) { const double b = 60 * kRate * 4 / (g.beats[i + 4].src - g.beats[i].src); s.lo = std::min(s.lo, b); s.hi = std::max(s.hi, b); }
    if (s.hi == 0) s.lo = s.hi = s.avg;
    for (int i = a + 1; i <= z; ++i) if (g.beats[i].kind != kEstimated && g.beats[i - 1].kind != kEstimated) s.worstMs = std::max(s.worstMs, std::fabs(g.beats[i].src - g.beats[i - 1].src - per) / kRate * 1000);
    return s;
}

// Mellanslag: avstånd till närmaste 16-del inom sitt taktslag (i ms), eller false om det hör till själva taktslaget
inline bool offGrid(const Grid& g, const Hit& h, int& beat, double& f, double& q, double& ms)
{
    const std::vector<Beat>& b = g.beats;
    int i = (int)(std::upper_bound(b.begin(), b.end(), h.src, [](double v, const Beat& x) { return v < x.src; }) - b.begin()) - 1;
    if (i < 0 || i + 1 >= (int)b.size()) return false;
    const double len = b[i + 1].src - b[i].src; if (!(len > 1)) return false;
    beat = i; f = (h.src - b[i].src) / len; const double k = std::floor(f * 4 + 0.5); q = k / 4;
    ms = (f - q) * len / kRate * 1000;
    return k >= 1 && k <= 3;
}

// Gäller rättningen av slaget för ett spår som följer level?
inline bool follows(double q, int level) { return level >= 16 || (level == 8 && std::fabs(q - 0.5) < 0.01); }
// Dit ett rättat slag ska, i originalets tid
inline double hitTarget(const Grid& g, const Hit& h) { int b; double f, q, ms; if (!h.fix || !offGrid(g, h, b, f, q, ms)) return h.src; return h.fix == 2 ? h.src + h.move : g.beats[b].src + q * (g.beats[b + 1].src - g.beats[b].src); }

// Taktslaget (index i beats) som får tiden 0: den sista ettan som ligger före, eller högst 5 ms efter, filens början
inline double refBeat(const Grid& g, const Settings& s)
{
    const int bar = std::max(1, s.beatsPerBar), n = (int)g.beats.size(), phase = ((g.one % bar) + bar) % bar; if (n < 2) return 0;
    int i0 = 0; while (i0 + 1 < n && g.beats[i0 + 1].src <= 0) ++i0; i0 = std::min(i0, n - 2);
    const double startBeat = i0 + (0.0 - g.beats[i0].src) / (g.beats[i0 + 1].src - g.beats[i0].src);
    return phase + bar * std::floor((startBeat + 0.005 * s.bpm / 60 - phase) / bar);
}
// Tiden (i samplingar) för ett taktslag räknat från filens början, med tempolinjen. Tempot är linjärt i taktslag mellan punkterna; en kurva är 128 korta raka bitar.
struct TempoMap
{
    struct P { double beat, bpm, t; }; std::vector<P> p; double base;
    static double span(double beats, double v0, double v1) { return beats <= 0 ? 0 : (std::fabs(v1 - v0) < 1e-6 ? beats * 60 / v0 : 60 * beats / (v1 - v0) * std::log(v1 / v0)); }
    TempoMap(const Grid& g, const Settings& s) : base(s.bpm)
    {
        const double o = g.one - refBeat(g, s); double b = 0, v = base, t = 0;
        auto add = [&](double x, double w) { x = std::max(x, b); t += span(x - b, v, w); b = x; v = w; p.push_back({ b, v, t }); };
        for (size_t i = 0; i < g.tempo.size(); ++i) {
            const TempoPoint& q = g.tempo[i]; const double w = q.value(base);
            if (i) { const TempoPoint& l = g.tempo[i - 1]; const double v0 = l.value(base); if (l.curve != 0 && q.at > l.at && std::fabs(w - v0) > 1e-6) for (int k = 1; k < 128; ++k) add(l.at + (q.at - l.at) * k / 128 + o, v0 + (w - v0) * curveShape(k / 128.0, l.curve)); }
            add(q.at + o, w);
        }
    }
    double at(double beat) const
    {
        double b = 0, v = base, t = 0; if (beat <= 0) return beat * 60 / base * kRate;
        const size_t i = (size_t)(std::upper_bound(p.begin(), p.end(), beat, [](double x, const P& q) { return x < q.beat; }) - p.begin()); if (i) { b = p[i - 1].beat; v = p[i - 1].bpm; t = p[i - 1].t; }
        if (i < p.size()) { const double w = v + (p[i].bpm - v) * (beat - b) / (p[i].beat - b); return (t + span(beat - b, v, w)) * kRate; }
        return (t + (beat - b) * 60 / v) * kRate;
    }
};

// Förslag: partier på minst fyra takter där trummisens tempo klart och varaktigt avviker minst 2 BPM, och sedan går tillbaka
struct Suggestion { double from, to, bpm; };             // taktslag räknat från ettan
inline std::vector<Suggestion> suggestTempo(const Grid& g, int bar)
{
    std::vector<Suggestion> out; const std::vector<Beat>& b = g.beats; int a = -1, z = -1; for (int i = 0; i < (int)b.size(); ++i) if (b[i].kind != kEstimated) { if (a < 0) a = i; z = i; }
    if (a < 0 || bar < 1) return out; while ((((a - g.one) % bar) + bar) % bar) ++a;
    std::vector<double> v; for (int i = a; i + bar <= z; i += bar) v.push_back(60 * kRate * bar / (b[i + bar].src - b[i].src)); const int n = (int)v.size(); if (n < 16) return out;
    std::vector<double> d; for (int i = 1; i < n; ++i) d.push_back(std::fabs(v[i] - v[i - 1])); std::nth_element(d.begin(), d.begin() + d.size() / 2, d.end()); const double sg = std::max(0.15, d[d.size() / 2] / 0.6745 / std::sqrt(2.0)), pen = 18 * sg * sg;
    std::vector<double> c(n + 1, 0.0), c2(n + 1, 0.0), F(n + 1, 1e18); std::vector<int> P(n + 1, 0); for (int i = 0; i < n; ++i) { c[i + 1] = c[i] + v[i]; c2[i + 1] = c2[i] + v[i] * v[i]; } F[0] = 0;
    for (int j = 4; j <= n; ++j) for (int i = 0; i + 4 <= j; ++i) if (F[i] < 1e17) { const double m = c[j] - c[i], e = c2[j] - c2[i] - m * m / (j - i) + pen + F[i]; if (e < F[j]) { F[j] = e; P[j] = i; } }
    struct S { int i, j; double v; }; std::vector<S> sg_; for (int j = n; j > 0; j = P[j]) { sg_.push_back({ P[j], j, 60 * kRate * bar * (j - P[j]) / (b[a + bar * j].src - b[a + bar * P[j]].src) }); if (P[j] == 0) break; } std::reverse(sg_.begin(), sg_.end());
    std::vector<double> all; for (const S& q : sg_) all.insert(all.end(), q.j - q.i, q.v); std::sort(all.begin(), all.end()); const double mid = all[all.size() / 2];
    for (size_t k = 1; k + 1 < sg_.size(); ++k) {
        const S& q = sg_[k]; int est = 0; for (int i = a + bar * q.i; i < a + bar * q.j; ++i) est += b[i].kind == kEstimated;
        if (std::fabs(q.v - mid) >= 2.0 && std::fabs(q.v - sg_[k - 1].v) >= 2.0 && std::fabs(q.v - sg_[k + 1].v) >= 2.0 && est * 3 < bar * (q.j - q.i)) out.push_back({ (double)(a + bar * q.i - g.one), (double)(a + bar * q.j - g.one), std::floor(q.v * 5 + 0.5) / 5 });
    }
    return out;
}

// --- Tidskartan: varje slag i originalet och var det ska ligga ---
inline std::vector<Anchor> makeAnchors(const Grid& g, const Settings& s)
{
    std::vector<Anchor> out; if (!g.valid()) return out;
    const int n = (int)g.beats.size(); const double ref = refBeat(g, s); const TempoMap tm(g, s);
    // Filen börjar alltid på en taktstart: ettorna hamnar på hela takter räknat från filens början
    std::vector<double> t(n);
    for (int i = 0; i < n; ++i) { t[i] = tm.at(i - ref); double h = humanOffsetMs((long long)(i - (long long)ref), s.humanizeMs) * 1e-3 * kRate; if (t[i] + h < 0 && t[i] >= 0) h = 0; t[i] += h; }
    size_t h = 0;
    for (int i = 0; i < n; ++i) {
        out.push_back({ g.beats[i].src, t[i], true });
        if (i + 1 >= n) break;
        const double a = g.beats[i].src, len = g.beats[i + 1].src - a, dl = t[i + 1] - t[i], lim = (1.0 - clampd(s.tighten, 0, 1)) / 8.0;
        while (h < g.hits.size() && g.hits[h].src <= a) ++h; bool moved = false;      // slaget före är rättat för hand
        for (size_t k = h; k < g.hits.size() && g.hits[k].src < a + len; ++k) {
            const Hit& hh = g.hits[k]; int bi; double f, q, ms;
            if (hh.src - out.back().src < 0.030 * kRate || a + len - hh.src < 0.030 * kRate) continue;       // flams följer med slaget före
            const bool mid = offGrid(g, hh, bi, f, q, ms); if (!mid) f = (hh.src - a) / len;
            const bool on = mid && follows(q, s.level), own = on && hh.fix; double ft = f; if (own && hh.fix == 2) ft = clampd((hh.src + hh.move - a) / len, 0.02, 0.98); else if (on) { const double L = hh.fix ? 0.0 : lim; if (std::fabs(f - q) > L) ft = q + (f > q ? L : -L); }
            const double d = t[i] + ft * dl, rr = (d - out.back().dst) / (hh.src - out.back().src), rn = (t[i + 1] - d) / (a + len - hh.src), base = dl / len;
            const bool loose = own || moved; if (rr < (loose ? 0.2 : 0.5) * base || (rr > 2.0 * base && !loose) || rn < (loose ? 0.2 : 0.4) * base) continue;
            out.push_back({ hh.src, d, false }); moved = own;
        }
    }
    return out;
}

inline double mapSrcToDst(const std::vector<Anchor>& a, double s)
{
    size_t i = std::upper_bound(a.begin(), a.end(), s, [](double v, const Anchor& x) { return v < x.src; }) - a.begin();
    i = std::min(std::max((size_t)1, i), a.size() - 1);
    return a[i - 1].dst + (s - a[i - 1].src) * (a[i].dst - a[i - 1].dst) / (a[i].src - a[i - 1].src);
}
inline double mapDstToSrc(const std::vector<Anchor>& a, double d)
{
    size_t i = std::upper_bound(a.begin(), a.end(), d, [](double v, const Anchor& x) { return v < x.dst; }) - a.begin();
    i = std::min(std::max((size_t)1, i), a.size() - 1);
    return a[i - 1].src + (d - a[i - 1].dst) * (a[i].src - a[i - 1].src) / (a[i].dst - a[i - 1].dst);
}

// --- Skarvpunkterna, valda där trumspåret låter mest lika på båda sidor ---
inline Plan makePlan(const Grid& g, const Settings& s, const Audio* drums)
{
    Plan p; p.anchors = makeAnchors(g, s);
    const std::vector<Anchor>& A = p.anchors; if (A.size() < 2) return p;
    const long long n = drums ? drums->frames() : 0;
    const float* L = drums ? drums->l.data() : nullptr; const float* R = drums ? drums->right().data() : nullptr;
    auto diff = [&](long long i, long long j) { const float a = i >= 0 && i < n ? L[i] : 0, b = j >= 0 && j < n ? L[j] : 0, c = i >= 0 && i < n ? R[i] : 0, d = j >= 0 && j < n ? R[j] : 0; return (a - b) * (a - b) + (c - d) * (c - d); };
    int off = (int)std::floor(A[0].dst - A[0].src + 0.5); p.startOffset = off;
    // Träffar skarven något anslag (3 ms före till 10 ms efter), i ljudet före eller efter hoppet?
    auto touches = [&](double x0, double x1) { const auto it = std::lower_bound(g.guards.begin(), g.guards.end(), x0 - 440); return it != g.guards.end() && *it < x1 + 130; };
    const int ms = 44;
    size_t i = 0;
    while (i + 1 < A.size()) {
        size_t j = i + 1; int want = (int)std::floor(A[j].dst - A[j].src + 0.5);
        // mellanslag får ligga högst 0,7 ms fel; taktslagen är alltid exakta
        if (!A[j].beat && std::abs(want - off) <= 31) { ++i; continue; }
        if (want == off) { ++i; continue; }
        const long long s0 = (long long)A[i].src, s1 = (long long)A[j].src; const int total = want - off;
        const double len = (double)(s1 - s0);
        int parts = std::max(1, (int)std::ceil(std::abs(total) / (4.0 * ms))); parts = std::min(parts, std::max(1, (int)(len / (45.0 * ms))));
        for (int k = 0; k < parts; ++k) {
            const int to = off + (int)std::floor((double)(want - off) / (parts - k) + (want > off ? 0.999 : 0.0)); const int jump = to - off;
            const long long a = s0 + (long long)(len * k / parts) + off, b = s0 + (long long)(len * (k + 1) / parts) + off;   // i ut-tid
            const int up = std::max(jump, 0), down = std::max(-jump, 0);
            long long lo = a + up + (k == 0 ? 12 * ms : 2 * ms), hi = b - down - (k == parts - 1 ? 3 * ms : 1 * ms);
            int F = 10 * ms;
            if (hi - lo < F) { lo = a + up + 2 * ms; hi = b - down - ms; F = (int)clampd((double)(hi - lo), 32, F); }
            if (hi - lo < F) { lo = std::max(a, b - down - F); hi = lo + F; }
            long long best = lo + (hi - lo - F) / 2;
            if (drums) { double bc = 1e30; for (long long c = lo; c + F <= hi; c += 48) { double e = 0; for (int q = 0; q < F; q += 3) { const double w = std::sin(kPi * q / F); e += w * diff(c + q - off, c + q - to); } e *= 1.0 + 0.15 * (double)(hi - F - c) / std::max(1LL, hi - lo); if (touches((double)(c - std::max(off, to)), (double)(c + F - std::min(off, to)))) e = e * 50 + 1; if (e < bc) { bc = e; best = c; } } }
            p.splices.push_back({ best, F, off, to }); off = to;
        }
        ++i;
    }
    return p;
}

inline long long outLength(const Plan& p, long long n) { return std::max(1LL, (long long)std::ceil(mapSrcToDst(p.anchors, (double)n))); }

inline AudioPtr renderSplice(const Audio& in, const Plan& p)
{
    auto out = std::make_shared<Audio>(); out->channels = in.channels;
    const long long n = in.frames(), m = outLength(p, n);
    for (int c = 0; c < in.channels; ++c) {
        const std::vector<float>& x = c ? in.r : in.l; std::vector<float>& y = c ? out->r : out->l; y.assign((size_t)m, 0.0f);
        auto X = [&](long long i) { return i >= 0 && i < n ? x[(size_t)i] : 0.0f; };
        long long at = 0; int off = p.startOffset;
        auto copy = [&](long long to) { to = std::min(to, m); for (; at < to; ++at) y[(size_t)at] = X(at - off); };
        for (const Splice& s : p.splices) {
            copy(s.dst);
            for (int q = (int)std::max(0LL, at - s.dst); q < s.fade && at < m; ++q, ++at) { const float w = (float)(0.5 - 0.5 * std::cos(kPi * (q + 0.5) / s.fade)); y[(size_t)at] = (1 - w) * X(at - s.from) + w * X(at - s.to); }
            off = s.to;
        }
        copy(m);
    }
    return out;
}

// --- SMOOTH: fasvokoder, faserna låsta kring varje deltonstopp, lika vridning i vänster och höger ---
inline AudioPtr renderSmooth(const Audio& in, const Plan& p, const Progress& prog)
{
    const int N = 4096, H = N / 8, K = N / 2;
    const long long n = in.frames(), m = outLength(p, n); const bool st = in.channels > 1;
    auto out = std::make_shared<Audio>(); out->channels = in.channels; out->l.assign((size_t)m, 0.0f); if (st) out->r.assign((size_t)m, 0.0f);
    const Fft fft(N);
    std::vector<float> win(N); for (int i = 0; i < N; ++i) win[i] = (float)(0.5 - 0.5 * std::cos(2 * kPi * i / N));
    typedef std::vector<cf> V; V x(N), Al(K + 1), Ar(K + 1), Bl(K + 1), Br(K + 1), Yl(K + 1), Yr(K + 1), y(N); std::vector<float> mag(K + 1); std::vector<int> pk;
    auto grab = [&](long long c, V& l, V& r) {
        for (int i = 0; i < N; ++i) { const long long k = c - N / 2 + i; const bool ok = k >= 0 && k < n; x[(i + N / 2) & (N - 1)] = ok ? cf(in.l[(size_t)k] * win[i], st ? in.r[(size_t)k] * win[i] : 0.0f) : cf(0, 0); }
        fft.run(x.data());
        for (int k = 0; k <= K; ++k) { const cf a = x[k], b = std::conj(x[(N - k) & (N - 1)]); l[k] = 0.5f * (a + b); const cf d = 0.5f * (a - b); r[k] = cf(d.imag(), -d.real()); }
    };
    bool first = true; long long prevS = 0;
    const long long frames = m / H + 2;
    for (long long f = 0; f < frames; ++f) {
        const long long t = f * H, s = (long long)std::floor(mapDstToSrc(p.anchors, (double)t) + 0.5);
        if (!first && s - prevS == H) { Bl.swap(Al); Br.swap(Ar); }        // samma läge som förra rutan: räkna inte om
        else grab(s - H, Bl, Br);
        grab(s, Al, Ar); prevS = s;
        float mx = 0; for (int k = 0; k <= K; ++k) { mag[k] = std::norm(Al[k]) + std::norm(Ar[k]); mx = std::max(mx, mag[k]); }
        if (first || mx < 1e-10f) { Yl = Al; Yr = Ar; first = false; }
        else {
            pk.clear();
            for (int k = 0; k <= K; ++k) { bool top = true; for (int d = -2; d <= 2 && top; ++d) if (d && k + d >= 0 && k + d <= K && (mag[k + d] > mag[k] || (mag[k + d] == mag[k] && d < 0))) top = false; if (top) pk.push_back(k); }
            int lo = 0;
            for (size_t i = 0; i < pk.size(); ++i) {
                int hi = K; if (i + 1 < pk.size()) { hi = pk[i]; for (int k = pk[i]; k < pk[i + 1]; ++k) if (mag[k] < mag[hi]) hi = k; }
                const int c = pk[i]; const float before = std::norm(Bl[c]) + std::norm(Br[c]);
                cf rot = cmul(Yl[c], std::conj(Bl[c])) + cmul(Yr[c], std::conj(Br[c])); const float q = std::abs(rot);
                rot = (mag[c] > 16.0f * before || q < 1e-20f) ? cf(1, 0) : rot / q;   // nytt anslag: originalets fas
                for (int k = lo; k <= hi; ++k) { Yl[k] = cmul(Al[k], rot); Yr[k] = cmul(Ar[k], rot); }
                lo = hi + 1;
            }
        }
        for (int k = 0; k <= K; ++k) { const cf a = Yl[k], b = Yr[k]; const cf z(a.real() - b.imag(), a.imag() + b.real()); const cf w(a.real() + b.imag(), -a.imag() + b.real()); y[k] = std::conj(z); if (k > 0 && k < K) y[N - k] = std::conj(w); }
        fft.run(y.data());
        const float g = 1.0f / (3.0f * N);
        for (int i = 0; i < N; ++i) { const long long k = t - N / 2 + i; if (k < 0 || k >= m) continue; const cf v = y[(i + N / 2) & (N - 1)]; const float w = win[i] * g; out->l[(size_t)k] += v.real() * w; if (st) out->r[(size_t)k] -= v.imag() * w; }
        if (prog && (f & 63) == 0 && !prog((float)f / frames)) return nullptr;
    }
    // de första 40 ms saknar överlappande rutor före filens början: korrigera nivån
    for (int i = 0; i < N / 2 && i < m; ++i) { double w = 0; for (int f = 0; f * H - N / 2 <= i; ++f) { const int q = i - (f * H - N / 2); if (q >= 0 && q < N) w += (double)win[q] * win[q]; } const float c = (float)(3.0 / std::max(0.75, w)); out->l[i] *= c; if (st) out->r[i] *= c; }
    return out;
}

// AUTO: SPLICE om spåret är tyst eller likadant på båda sidor vid skarvarna (slagverk), annars SMOOTH
inline bool wantsSmooth(const Audio& a, const Plan& p)
{
    const long long n = a.frames(); const std::vector<float>&L = a.l, &R = a.right();
    double all = 0; for (long long i = 0; i < n; ++i) all += (double)L[i] * L[i] + (double)R[i] * R[i]; all /= std::max(1LL, n);
    if (all < 1e-12 || p.splices.empty()) return false;
    double e = 0, d = 0; long long c = 0;
    for (const Splice& s : p.splices) for (int q = 0; q < s.fade; ++q) {
        const long long i = s.dst + q - s.from, j = s.dst + q - s.to; if (i < 0 || j < 0 || i >= n || j >= n) continue;
        e += 0.5 * ((double)L[i] * L[i] + (double)R[i] * R[i] + (double)L[j] * L[j] + (double)R[j] * R[j]); d += 0.5 * ((L[i] - L[j]) * (L[i] - L[j]) + (R[i] - R[j]) * (R[i] - R[j])); ++c;
    }
    return c > 0 && e / c > 0.5 * all && d > 0.01 * e;
}

} // namespace truesync
