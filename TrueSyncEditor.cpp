// TrueSyncEditor.cpp - fönstret (Windows, GDI+), gemensamt för VST2 och VST3. Samma stil som TrueTrigg och TrueComp.
#include "TrueSyncCore.h"
#include "Manual.h"

#include <cstdio>
#include <cstring>
#include <cwchar>
#include <new>
#include <windows.h>
#include <algorithm>
#include <memory>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>
#include <shlobj.h>
#include <commdlg.h>
#include <string>
#include <vector>

using namespace truesync;

static HINSTANCE g_instance = nullptr;
static ULONG_PTR g_gdiplusToken = 0;
static int g_gdiplusUsers = 0;
static bool g_classRegistered = false;
static const wchar_t* kWindowClass = L"TrueSyncEditorWindow";
namespace truesync { int g_textHint = 4; }
#include "SelawikFont.h"
static bool g_rendering = false;

namespace {

using namespace Gdiplus;

const Color kBgTop(255, 46, 49, 54), kBgBottom(255, 22, 24, 27), kPanel(255, 14, 15, 17), kPanelEdge(255, 70, 74, 80);
const Color kCyan(255, 0, 220, 255), kOrange(255, 255, 160, 40), kText(255, 225, 230, 235), kTextDim(255, 140, 146, 152);
const Color kGrid(255, 45, 49, 54), kBoxFill(255, 8, 9, 10), kGraphBg(255, 12, 13, 15), kTrack(255, 110, 115, 122);


constexpr float kW = (float)kEditorWidth, kH = (float)kEditorHeight;
constexpr float kPR = 960.0f;                                   // mallens namn, SAVE och LOAD
constexpr float kGY = 83.0f, kGH = 352.0f;                      // GRID
constexpr float kX0 = 38.0f, kX1 = 1242.0f, kVW = kX1 - kX0;
constexpr float kOY = kGY + 48.0f, kOH = 54.0f;                 // hela låten
constexpr float kDY = kOY + kOH + 8.0f, kDH = 194.0f;           // detaljbilden
constexpr float kLY = kDY + 16.0f, kWY = kDY + 28.0f;            // raden för loopen, och där vågformen börjar
constexpr float kEY = kGY + kGH - 36.0f;                        // redigeringsknapparna
constexpr float kBY = kGY + kGH + 12.0f, kBH = 262.0f;          // TIMING och TRACKS
constexpr float kTX = 458.0f, kTW = 802.0f, kRowY = kBY + 48.0f, kRowH = 25.0f; constexpr int kRows = 8;

struct RectDef { float x, y, w, h; bool hit(int px, int py) const { return w > 0.0f && px >= x && px <= x + w && py >= y && py <= y + h; } };

int g_lang = -1, g_info = -1;
std::wstring settingsFolder()
{
    wchar_t docs[MAX_PATH];
    if (SHGetFolderPathW(nullptr, CSIDL_PERSONAL | CSIDL_FLAG_CREATE, nullptr, 0, docs) != S_OK) return std::wstring();
    std::wstring dir = std::wstring(docs) + L"\\TrueSync";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}
std::string readSmallFile(const wchar_t* name)
{
    const std::wstring dir = settingsFolder();
    if (dir.empty()) return std::string();
    FILE* f = _wfopen((dir + L"\\" + name).c_str(), L"rb");
    if (!f) return std::string();
    char buf[8] = { 0 };
    const size_t n = std::fread(buf, 1, 7, f);
    std::fclose(f);
    return std::string(buf, n);
}
void writeSmallFile(const wchar_t* name, const char* text)
{
    const std::wstring dir = settingsFolder();
    if (dir.empty()) return;
    FILE* f = _wfopen((dir + L"\\" + name).c_str(), L"wb");
    if (!f) return;
    std::fputs(text, f);
    std::fclose(f);
}
int language()
{
    if (g_lang < 0) g_lang = readSmallFile(L"language.txt").compare(0, 3, "SWE") == 0 ? kLangSwe : kLangEng;
    return g_lang;
}
void setLanguage(int l) { g_lang = l == kLangSwe ? kLangSwe : kLangEng; writeSmallFile(L"language.txt", g_lang == kLangSwe ? "SWE" : "ENG"); }
bool infoOn()
{
    if (g_info < 0) g_info = readSmallFile(L"info.txt").compare(0, 3, "OFF") == 0 ? 0 : 1;
    return g_info != 0;
}
void setInfoOn(bool on) { g_info = on ? 1 : 0; writeSmallFile(L"info.txt", on ? "ON" : "OFF"); }


const float kManX = 40.0f, kManW = kW - 102.0f, kManTop = 224.0f, kManBottom = kH - 37.0f;
const float kThumbX = kW - 48.0f, kThumbW = 6.0f;


struct Knob { int param; float cx, cy, r; const wchar_t* label; int tip; bool bipolar; };
enum Action { kActNone = 0, kActSave, kActLoad, kActBegin, kActLast, kActPlay, kActStop, kActOrig, kActSync, kActClick, kActSong, kAct8, kAct2, kActOne, kActDouble, kActHalf, kActShift, kActFind, kActUndo, kActRedo, kActReset, kActAverage, kActBarDn, kActBarUp,
              kActDrums, kActTracks, kActApply, kActFolder };
struct Button { RectDef r; const wchar_t* label; int act; int tip; };

struct Editor
{
    Core* plugin = nullptr; HWND hwnd = nullptr;
    std::vector<Knob> knobs; std::vector<Button> buttons; struct Area { RectDef r; int tip; }; std::vector<Area> areas;
    int dragKnob = -1, dragStartY = 0; double dragStartValue = 0.0;
    bool showBack = false; float logoRight = 230.0f, scroll = 0.0f, contentH = 0.0f;
    bool dragThumb = false; int dragThumbY = 0; float dragScroll0 = 0.0f;
    RectDef btnBack = { kW - 140.0f, 114.0f, 100.0f, 34.0f }, langEng = { 0, 0, 0, 0 }, langSwe = { 0, 0, 0, 0 }, infoBox = { 0, 0, 0, 0 };
    bool overLogo(int x, int y) const { return x >= 15 && x <= logoRight && y >= 4 && y <= 52; }
    std::unique_ptr<Gdiplus::Bitmap> frame; uint64_t sig = 0;
    int tipId = 0; HWND prevFocus = nullptr; bool tracking = false; int hoverX = -1, hoverY = -1;
    // Griden
    double from = 0, perPx = 0; int selBeat = -1; double selSrc = 0; int dragBeat = -1; bool dragMoved = false, pan = false, panOver = false; int panX = 0; double panFrom = 0; int rowTop = 0;
    int selTempo = -1, dragTempo = -1, hovTempo = -1; bool dragLine = false, dragBend = false, hovLine = false; int dragX0 = 0, dragY0 = 0; double dragBpm0 = 0, dragBpm1 = 0, dragAt0 = 0, dragU = 0.5, dragPpb = 18; bool dragV = false, dragH = false;      // tempolinjen: punkter, eller linjen efter en punkt (-1 = före den första)
    int dragLoop = 0; double dragL0 = 0, dragLa = 0, dragLb = 0; bool dragLoopOn = false, quiet = false;      // 1 = ny loop, 2/3 = kanterna, 4 = hela. quiet = klicket flyttar inte PLAY
    int selHit = -1, dragHit = -1, hovHit = -1; double dragHit0 = 0; DWORD fixedAt = 0; int fixedHit = -1; bool newFix = false;      // småslagen
    bool keepStart = false; HHOOK hook = nullptr;
    double seenFrom = -1, seenPx = -1;
    std::vector<Anchor> map; uint64_t mapKey = 0; bool synced = false; double mapLen = 1; bool wantPlay = false; bool dragPlay = false; double dragPlayAt = 0; bool follow = true;
};

float pv(const Editor* ed, int i) { return ed->plugin->params[i].load(); }
typedef std::lock_guard<std::recursive_mutex> Lock;

void layout(Editor* ed)
{
    ed->knobs.clear(); ed->buttons.clear(); ed->areas.clear();
    auto act = [&](float x, float y, float w, const wchar_t* l, int a, int tip) { ed->buttons.push_back({ { x, y, w, 24.0f }, l, a, tip }); };
    act(kPR + 200.0f, 45.0f, 48.0f, L"SAVE", kActSave, kTipSave); act(kPR + 252.0f, 45.0f, 48.0f, L"LOAD", kActLoad, kTipLoad);
    ed->areas.push_back({ { kPR, 45.0f, 194.0f, 24.0f }, kTipGridName });
    const float ty = kGY + 12.0f;
    act(120.0f, ty, 32.0f, L" ", kActBegin, kTipBegin); act(160.0f, ty, 32.0f, L" ", kActLast, kTipLast); act(200.0f, ty, 56.0f, L"PLAY", kActPlay, kTipPlay); act(264.0f, ty, 56.0f, L"STOP", kActStop, kTipStop);
    act(344.0f, ty, 76.0f, L"ORIGINAL", kActOrig, kTipOrig); act(428.0f, ty, 64.0f, L"SYNCED", kActSync, kTipSync); act(516.0f, ty, 52.0f, L"CLICK", kActClick, kTipClick);
    act(592.0f, ty, 52.0f, L"SONG", kActSong, kTipZoom); act(652.0f, ty, 52.0f, L"8 BARS", kAct8, kTipZoom); act(712.0f, ty, 52.0f, L"2 BARS", kAct2, kTipZoom);
    ed->areas.push_back({ { kX0, kOY, kVW, kOH }, kTipSong }); ed->areas.push_back({ { kX0, kDY, kVW, kDH }, kTipWave });
    float x = kX0; auto e = [&](float w, const wchar_t* l, int a, int tip, float gap = 8.0f) { act(x, kEY, w, l, a, tip); x += w + gap; };
    e(52, L"SET 1", kActOne, kTipOne, 24); e(32, L"x2", kActDouble, kTipDouble); e(32, L"/2", kActHalf, kTipDouble); e(52, L"SHIFT", kActShift, kTipShift, 24); e(84, L"FIND BEATS", kActFind, kTipFind); e(52, L"UNDO", kActUndo, kTipUndo); e(52, L"REDO", kActRedo, kTipRedo, 24); e(84, L"RESET HITS", kActReset, kTipReset);
    const float ky = kBY + 98.0f; auto knob = [&](int p, float cx, const wchar_t* l, int tip) { ed->knobs.push_back({ p, cx, ky, 20.0f, l, tip, false }); };
    knob(kParamBpm, 86.0f, L"BPM", kTipBpm); knob(kParamTighten, 262.0f, L"TIGHTEN", kTipTighten); knob(kParamHumanize, 350.0f, L"HUMANIZE", kTipHumanize);
    act(134.0f, ky - 12.0f, 72.0f, L"AVERAGE", kActAverage, kTipAverage);
    act(336.0f, kBY + 12.0f, 24.0f, L"<", kActBarDn, kTipBar); act(400.0f, kBY + 12.0f, 24.0f, L">", kActBarUp, kTipBar); ed->areas.push_back({ { 230.0f, kBY + 12.0f, 164.0f, 24.0f }, kTipBar });
    ed->areas.push_back({ { kX0, kBY + 154.0f, 390.0f, 96.0f }, kTipStats });
    const float R = kTX + kTW - 18.0f; act(R - 72.0f, kBY + 12.0f, 72.0f, L"FOLDER", kActFolder, kTipFolder); act(R - 160.0f, kBY + 12.0f, 80.0f, ed->plugin->busy.load() ? L"STOP" : L"EXPORT", kActApply, kTipApply);
    act(kTX + 90.0f, kBY + 12.0f, 96.0f, L"LOAD MASTER", kActDrums, kTipDrums); act(kTX + 194.0f, kBY + 12.0f, 96.0f, L"LOAD SLAVE", kActTracks, kTipTracks);
}
RectDef bpmBox() { return { 56.0f, kBY + 126.0f, 60.0f, 20.0f }; }
int knobAt(const Editor* ed, int x, int y)
{
    for (size_t i = 0; i < ed->knobs.size(); ++i) { const Knob& k = ed->knobs[i]; const float dx = x - k.cx, dy = y - k.cy, rr = k.r + 10.0f; if (dx * dx + dy * dy <= rr * rr) return (int)i; if (x >= k.cx - 40.0f && x <= k.cx + 40.0f && y >= k.cy - 46.0f && y < k.cy - rr) return (int)i; }
    return -1;
}
int buttonAt(const Editor* ed, int x, int y) { for (size_t i = 0; i < ed->buttons.size(); ++i) if (ed->buttons[i].r.hit(x, y)) return (int)i; return -1; }
enum { kColRow = 0, kColLevel, kColMode, kColRemove, kColSolo, kColMute };
int rowAt(const Editor* ed, int x, int y, int& col)
{
    const float L = kTX + 18.0f, R = kTX + kTW - 18.0f; if (x < L || x > R || y < kRowY || y >= kRowY + kRows * kRowH) return -1;
    const int i = ed->rowTop + (int)((y - kRowY) / kRowH); if (i >= (int)ed->plugin->tracks.size()) return -1;
    col = x >= R - 26 ? kColRemove : (x >= L + 360 && x <= L + 460 ? kColMode : x >= L + 468 && x <= L + 508 && i != ed->plugin->drumIndex ? kColLevel : (x >= L + 292 && x <= L + 316 ? kColSolo : (x >= L + 322 && x <= L + 346 ? kColMute : kColRow))); return i;
}
void roundedRect(GraphicsPath& path, float x, float y, float w, float h, float r)
{
    const float d = r * 2;
    path.AddArc(x, y, d, d, 180, 90);
    path.AddArc(x + w - d, y, d, d, 270, 90);
    path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    path.AddArc(x, y + h - d, d, d, 90, 90);
    path.CloseFigure();
}

void drawPanel(Graphics& g, float x, float y, float w, float h)
{
    GraphicsPath path;
    roundedRect(path, x, y, w, h, 12);
    SolidBrush fill(kPanel);
    g.FillPath(&fill, &path);
    Pen edge(kPanelEdge, 1.0f);
    g.DrawPath(&edge, &path);
}

// --- Inbyggt typsnitt ---
static PrivateFontCollection* g_fontColl = nullptr;
static FontFamily* g_fontFam = nullptr;
static FontFamily* g_logoFam = nullptr;
static PrivateFontCollection* g_logoColl = nullptr;   // loggan i en egen samling (en enda familj)

void loadEmbeddedFont()
{
    if (g_fontColl) return;
    g_fontColl = new PrivateFontCollection();
    if (!g_fontColl) return;
    bool ok = g_fontColl->AddMemoryFont(kSelawikRegular, (INT)sizeof(kSelawikRegular)) == Ok;
    ok = ok && g_fontColl->AddMemoryFont(kSelawikBold, (INT)sizeof(kSelawikBold)) == Ok;
    ok = ok && g_fontColl->AddMemoryFont(kSelawikItalic, (INT)sizeof(kSelawikItalic)) == Ok;
    INT found = 0;
    const INT count = ok ? g_fontColl->GetFamilyCount() : 0;
    if (count >= 1 && count <= 4) {
        FontFamily* fams = new FontFamily[4];
        if (fams && g_fontColl->GetFamilies(count, fams, &found) == Ok) {
            for (INT i = 0; i < found; ++i) {
                WCHAR nm[LF_FACESIZE] = {};
                fams[i].GetFamilyName(nm);
                if (wcscmp(nm, L"Selawik") == 0 && fams[i].IsStyleAvailable(FontStyleBold) && fams[i].IsStyleAvailable(FontStyleItalic))
                    g_fontFam = fams[i].Clone();
            }
        }
        delete[] fams;
    }
    if (g_fontFam) {
        g_logoColl = new PrivateFontCollection();
        INT n1 = 0;
        if (g_logoColl && g_logoColl->AddMemoryFont(kSelawikBoldItalic, (INT)sizeof(kSelawikBoldItalic)) == Ok && g_logoColl->GetFamilyCount() == 1) {
            FontFamily lf;
            if (g_logoColl->GetFamilies(1, &lf, &n1) == Ok && n1 == 1 && lf.IsStyleAvailable(FontStyleRegular)) g_logoFam = lf.Clone();
        }
    }
}

void unloadEmbeddedFont()
{
    delete g_fontFam; g_fontFam = nullptr;
    delete g_logoFam; g_logoFam = nullptr;
    delete g_logoColl; g_logoColl = nullptr;
    delete g_fontColl; g_fontColl = nullptr;
}

const FontFamily* embeddedFamily() { return g_fontFam; }

void drawText(Graphics& g, const wchar_t* text, const FontFamily& ff, float size, int style,
              const Color& color, float x, float y, float w, StringAlignment align)
{
    Font font(&ff, size, style, UnitPixel);
    SolidBrush brush(color);
    StringFormat fmt;
    fmt.SetAlignment(align);
    RectF r(x, y, w, size * 1.6f);
    g.DrawString(text, -1, &font, r, &fmt, &brush);
}

float textWidthPx(Graphics& g, const FontFamily& ff, float size, int style, const wchar_t* text)
{
    Font font(&ff, size, style, UnitPixel);
    RectF box;
    g.MeasureString(text, -1, &font, PointF(0.0f, 0.0f), StringFormat::GenericTypographic(), &box);
    return box.Width;
}

void drawButtonRect(Graphics& g, const FontFamily& ff, const RectDef& r, const wchar_t* label, bool active, const Color& activeColor, float fontSize)
{
    GraphicsPath path;
    roundedRect(path, r.x, r.y, r.w, r.h, 6);
    SolidBrush fill(active ? Color(255, 10, 60, 80) : Color(255, 30, 33, 37));
    g.FillPath(&fill, &path);
    Pen edge(active ? activeColor : kPanelEdge, active ? 2.0f : 1.0f);
    g.DrawPath(&edge, &path);
    if (label && label[0]) {
        const float size = fontSize > 0.0f ? fontSize : 13.0f;
        const bool arrow = label[0] != 0 && label[1] == 0 && (label[0] == L'<' || label[0] == L'>');
        drawText(g, label, ff, size, FontStyleBold, active ? activeColor : kTextDim, r.x, r.y + (r.h - size * 1.35f) / 2.0f + (arrow ? -1.5f : 0.0f), r.w, StringAlignmentCenter);
    }
}

void drawBox(Graphics& g, float x, float y, float w, float h, BYTE fillAlpha = 255)
{
    GraphicsPath box;
    roundedRect(box, x, y, w, h, 6);
    SolidBrush boxFill(Color(fillAlpha, 8, 9, 10));
    g.FillPath(&boxFill, &box);
    Pen boxEdge(kPanelEdge, 1.0f);
    g.DrawPath(&boxEdge, &box);
}

void fillSquare(Graphics& g, float x, float y, const Color& c)
{
    g.SetSmoothingMode(SmoothingModeNone);
    const PixelOffsetMode pom = g.GetPixelOffsetMode();
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    SolidBrush sq(c);
    g.FillRectangle(&sq, (INT)x, (INT)y, 7, 7);
    g.SetPixelOffsetMode(pom);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
}

// Ratt med kuggkant (som i TrueSub): jämn blågrå yta, mörk ring runt kepsen och vit visare mitt på en kugge.
// Cyan båge för värdet. Små rattar (r < 30) har tunnare båge och 14 kuggar. dim = halvmörk.
void drawKnob(Graphics& g, float cx, float cy, float r, float v, bool dim = false, bool bipolar = false)
{
    const float start = 135.0f, sweep = 270.0f;
    const bool isSmall = r < 30.0f;
    const float arcW = isSmall ? 4.0f : 6.0f;
    const float ar = r + (isSmall ? 6.0f : 9.0f);
    Pen track(Color(255, 40, 43, 47), arcW);
    g.DrawArc(&track, cx - ar, cy - ar, ar * 2, ar * 2, start, sweep);
    Pen arc(dim ? Color(255, 70, 90, 98) : kCyan, arcW);
    if (bipolar) {
        const float d = v - 0.5f;
        if (std::fabs(d) > 0.001f) g.DrawArc(&arc, cx - ar, cy - ar, ar * 2, ar * 2, 270.0f, sweep * d);
    } else if (v > 0.001f) g.DrawArc(&arc, cx - ar, cy - ar, ar * 2, ar * 2, start, sweep * v);

    const float kPiF = 3.14159265f;
    const float angle = (start + sweep * v) * kPiF / 180.0f;
    for (int i = 0; i < 4; ++i) {
        const float rr = r + 2.5f - i * 1.0f;
        SolidBrush sh(Color((BYTE)(40 + i * 25), 0, 0, 0));
        g.FillEllipse(&sh, cx - rr + 1.5f, cy - rr + 3.0f, rr * 2, rr * 2);
    }
    const float kRefR = 36.0f;
    const float kDepth = (0.99f - 0.90f) * kRefR;
    const float tipRef = kRefR * (0.99f - 2.5f / 82.0f);
    const float kPitch = 2.0f * kPiF * tipRef / 20.0f;
    const float kGap = tipRef - kDepth - (0.66f * kRefR + kRefR * 4.4f / 82.0f);
    const float tip = r * (0.99f - 2.5f / 82.0f);
    const float root = tip - kDepth * (isSmall ? 0.72f : 1.0f);
    int n = isSmall ? 14 : (int)std::floor(2.0f * kPiF * tip / kPitch + 0.5f);
    if (n < 8) n = 8;
    const float ringOut = root - (isSmall ? kGap - 1.4f : kGap);
    const float ringIn = ringOut - 3.0f;
    const Color dark(255, 14, 14, 16);
    const Color rim  = dim ? Color(255, 72, 80, 88)  : Color(255, 115, 127, 139);
    const Color ring = Color(255, 26, 34, 43);
    const Color cap  = dim ? Color(255, 68, 76, 84)  : Color(255, 109, 122, 134);
    const Color ptr  = dim ? Color(255, 140, 146, 152) : Color(255, 250, 250, 250);
    SolidBrush darkB(dark);
    g.FillEllipse(&darkB, cx - r, cy - r, r * 2, r * 2);
    const int steps = n * 24;
    static PointF pts[64 * 24];
    const int m = steps <= 64 * 24 ? steps : 64 * 24;
    const float rot = angle - kPiF / n;
    for (int i = 0; i < m; ++i) {
        const float a = 2.0f * kPiF * i / m;
        float u = (a - rot) * n / (2.0f * kPiF);
        u -= std::floor(u);
        const float x = std::fabs(u - 0.5f) * 2.0f;
        float t = (x - 0.25f) / 0.5f;
        t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
        t = t * t * (3.0f - 2.0f * t);
        const float rr = tip - (tip - root) * t;
        pts[i] = PointF(cx + rr * std::cos(a), cy + rr * std::sin(a));
    }
    SolidBrush rimB(rim);
    g.FillPolygon(&rimB, pts, m);
    SolidBrush ringB(ring), capB(cap);
    g.FillEllipse(&ringB, cx - ringOut, cy - ringOut, ringOut * 2, ringOut * 2);
    g.FillEllipse(&capB, cx - ringIn, cy - ringIn, ringIn * 2, ringIn * 2);
    float w = r * 2.2f / 82.0f * 1.6f;
    if (w < 1.8f) w = 1.8f;
    Pen pointer(ptr, w);
    const float r0 = ringOut + r * 0.4f / 82.0f, r1 = tip - r * 3.6f / 82.0f;
    g.DrawLine(&pointer, cx + std::cos(angle) * r0, cy + std::sin(angle) * r0, cx + std::cos(angle) * r1, cy + std::sin(angle) * r1);
}


void manualFont(int kind, float& size, int& style, Color& color)
{
    if (kind == kManHead) { size = 14.0f; style = FontStyleBold; color = kCyan; }
    else if (kind == kManNote) { size = 12.0f; style = FontStyleItalic; color = kText; }
    else { size = 13.0f; style = FontStyleRegular; color = kText; }
}

float layoutManual(Graphics& g, const FontFamily& ff, float y0, bool draw)
{
    float y = y0;
    StringFormat fmt;
    fmt.SetAlignment(StringAlignmentNear);
    int count = 0;
    const ManualPara* man = manualFor(language(), count);
    for (int i = 0; i < count; ++i) {
        const ManualPara& mp = man[i];
        float size; int style; Color color;
        manualFont(mp.kind, size, style, color);
        if (mp.kind == kManHead && i > 0) y += 14.0f;
        Font font(&ff, size, style, UnitPixel);
        RectF box;
        g.MeasureString(mp.text, -1, &font, RectF(0.0f, 0.0f, kManW, 10000.0f), &fmt, &box);
        if (draw && y + box.Height > kManTop - 20.0f && y < kManBottom + 20.0f) {
            SolidBrush brush(color);
            g.DrawString(mp.text, -1, &font, RectF(kManX, y, kManW, box.Height + 2.0f), &fmt, &brush);
        }
        y += box.Height + (mp.kind == kManHead ? 3.0f : 7.0f);
    }
    return y - y0;
}

float manualMaxScroll(const Editor* ed) { return std::max(0.0f, ed->contentH - (kManBottom - kManTop)); }

void paintBack(Editor* ed, Graphics& g, const FontFamily& ff)
{
    drawPanel(g, 20.0f, 83.0f, kW - 40.0f, 92.0f);
    drawText(g, L"TrueSync v1.5", ff, 22, FontStyleBold, kText, 38.0f, 92.0f, 400.0f, StringAlignmentNear);
    drawText(g, L"Tempo Correction · VST2 / VST3 · Windows 7 and later", ff, 13, FontStyleItalic, kText,
             38.0f, 123.0f, 600.0f, StringAlignmentNear);
    drawText(g, L"Fredrik Frigren | Copyright © 2F Productions 2026 | info@2f.se", ff, 13, FontStyleRegular, kTextDim,
             38.0f, 147.0f, 600.0f, StringAlignmentNear);
    drawButtonRect(g, ff, ed->btnBack, L"BACK", false, kCyan, 15.0f);

    drawPanel(g, 20.0f, 185.0f, kW - 40.0f, kH - 206.0f);
    drawText(g, L"MANUAL", ff, 14, FontStyleBold, kTextDim, 38.0f, 192.0f, 200.0f, StringAlignmentNear);
    {
        // ENG | SWE | INFO BOX [ ] efter ordet MANUAL (valt språk i cyan)
        const bool sv = language() == kLangSwe;
        auto textW = [&](const wchar_t* str, float size) {
            Font f(&ff, size, FontStyleBold, UnitPixel);
            RectF box;
            StringFormat typo(StringFormat::GenericTypographic());
            g.MeasureString(str, -1, &f, PointF(0.0f, 0.0f), &typo, &box);
            return box.Width;
        };
        float lx = 38.0f + textW(L"MANUAL", 14.0f) + 16.0f;
        const float ly = 193.0f;
        const float wEng = textW(L"ENG", 12.0f), wSwe = textW(L"SWE", 12.0f), wBar = textW(L"|", 12.0f);
        drawText(g, L"ENG", ff, 12, FontStyleBold, sv ? kTextDim : kCyan, lx - 2.0f, ly, 60.0f, StringAlignmentNear);
        ed->langEng = { lx - 3.0f, ly - 2.0f, wEng + 6.0f, 20.0f };
        lx += wEng + 8.0f;
        drawText(g, L"|", ff, 12, FontStyleBold, kTextDim, lx - 2.0f, ly, 20.0f, StringAlignmentNear);
        lx += wBar + 8.0f;
        drawText(g, L"SWE", ff, 12, FontStyleBold, sv ? kCyan : kTextDim, lx - 2.0f, ly, 60.0f, StringAlignmentNear);
        ed->langSwe = { lx - 3.0f, ly - 2.0f, wSwe + 6.0f, 20.0f };
        lx += wSwe + 8.0f;
        drawText(g, L"|", ff, 12, FontStyleBold, kTextDim, lx - 2.0f, ly, 20.0f, StringAlignmentNear);
        lx += wBar + 8.0f;
        const wchar_t* infoLabel = sv ? L"INFORUTA" : L"INFO BOX";
        drawText(g, infoLabel, ff, 12, FontStyleBold, kTextDim, lx - 2.0f, ly, 120.0f, StringAlignmentNear);
        const float sx = std::floor(lx + textW(infoLabel, 12.0f) + 6.0f), sy = std::floor(ly + 4.0f);
        g.SetSmoothingMode(SmoothingModeNone);
        const PixelOffsetMode pom = g.GetPixelOffsetMode();
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        SolidBrush edge(Color(255, 122, 127, 132));
        g.FillRectangle(&edge, (INT)sx, (INT)sy, 9, 1);
        g.FillRectangle(&edge, (INT)sx, (INT)sy + 8, 9, 1);
        g.FillRectangle(&edge, (INT)sx, (INT)sy + 1, 1, 7);
        g.FillRectangle(&edge, (INT)sx + 8, (INT)sy + 1, 1, 7);
        if (infoOn()) { SolidBrush on(Color(255, 2, 190, 220)); g.FillRectangle(&on, (INT)sx + 2, (INT)sy + 2, 5, 5); }
        g.SetPixelOffsetMode(pom);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        ed->infoBox = { lx - 3.0f, ly - 2.0f, (sx + 9.0f) - lx + 6.0f, 20.0f };
    }
    drawText(g, language() == kLangSwe ? L"rulla med mushjulet · klicka på loggan eller BACK för att gå tillbaka"
                                       : L"scroll with the mouse wheel · click the logo or BACK to return",
             ff, 11, FontStyleRegular, kTextDim, kW - 520.0f, 195.0f, 478.0f, StringAlignmentFar);
    if (ed->contentH <= 0.0f) ed->contentH = layoutManual(g, ff, 0.0f, false);
    const float maxScroll = manualMaxScroll(ed);
    if (ed->scroll > maxScroll) ed->scroll = maxScroll;
    if (ed->scroll < 0.0f) ed->scroll = 0.0f;
    g.SetClip(RectF(kManX - 4.0f, kManTop, kManW + 8.0f, kManBottom - kManTop));
    layoutManual(g, ff, kManTop - ed->scroll, true);
    g.ResetClip();
    const float viewH = kManBottom - kManTop;
    SolidBrush track(Color(255, 30, 33, 37));
    g.FillRectangle(&track, kThumbX, kManTop, kThumbW, viewH);
    if (maxScroll > 0.0f) {
        const float th = std::max(30.0f, viewH * viewH / ed->contentH);
        const float ty = kManTop + (viewH - th) * (ed->scroll / maxScroll);
        SolidBrush thumb(ed->dragThumb ? kCyan : Color(255, 90, 96, 104));
        g.FillRectangle(&thumb, kThumbX, ty, kThumbW, th);
    }
}

void drawTip(Editor* ed, Graphics& g, const FontFamily& ff)
{
    if (!infoOn()) return;
    const float bx = 300.0f, by = 20.0f, bw = 528.0f, bh = 50.0f;
    GraphicsPath path;
    roundedRect(path, bx, by, bw, bh, 12.0f);
    SolidBrush fill(kBoxFill);
    g.FillPath(&fill, &path);
    Pen edge(kPanelEdge, 1.0f);
    g.DrawPath(&edge, &path);
    const wchar_t* text = tipText(ed->tipId, language());
    if (!text[0]) return;
    Font f(&ff, 13.0f, FontStyleRegular, UnitPixel);
    SolidBrush brush(Color(255, 150, 153, 157));
    const StringFormat* typo = StringFormat::GenericTypographic();
    const float tw = bw - 22.0f;
    std::wstring line, word;
    std::vector<std::wstring> lines;
    const std::wstring all(text);
    size_t i = 0;
    while (i <= all.size()) {
        const size_t sp = all.find(L' ', i);
        word = all.substr(i, sp == std::wstring::npos ? std::wstring::npos : sp - i);
        const std::wstring test = line.empty() ? word : line + L" " + word;
        RectF box;
        g.MeasureString(test.c_str(), -1, &f, PointF(0.0f, 0.0f), typo, &box);
        if (box.Width > tw && !line.empty()) { lines.push_back(line); line = word; }
        else line = test;
        if (sp == std::wstring::npos) break;
        i = sp + 1;
    }
    if (!line.empty()) lines.push_back(line);
    for (size_t k = 0; k < lines.size() && k < 2; ++k)
        g.DrawString(lines[k].c_str(), -1, &f, PointF(bx + 11.0f, by + 7.0f + 18.0f * (float)k), typo, &brush);
}



void drawKnobWithText(Graphics& g, const FontFamily& ff, const Knob& k, float v, bool dim)
{
    const Color& tc = dim ? kTextDim : kText;
    drawText(g, k.label, ff, 12, FontStyleBold, tc, k.cx - 60.0f, k.cy - 46.0f, 120.0f, StringAlignmentCenter);
    drawKnob(g, k.cx, k.cy, k.r, v, dim, k.bipolar);
    char b[48]; paramDisplayText(k.param, v, b, sizeof b);
    drawText(g, utf8w(b).c_str(), ff, 13, FontStyleRegular, tc, k.cx - 52.0f, k.cy + 27.0f, 104.0f, StringAlignmentCenter);
}
void fillPx(Graphics& g, const Color& c, float x, float y, float w, float h) { SolidBrush b(c); g.FillRectangle(&b, x, y, w, h); }
struct Crisp   // hela pixlar
{
    Graphics& g; Crisp(Graphics& gg) : g(gg) { g.SetSmoothingMode(SmoothingModeNone); g.SetPixelOffsetMode(PixelOffsetModeHalf); }
    ~Crisp() { g.SetPixelOffsetMode(PixelOffsetModeDefault); g.SetSmoothingMode(SmoothingModeAntiAlias); }
};
void framePx(Graphics& g, float x, float y, float w, float h) { Crisp k(g); fillPx(g, kPanelEdge, x, y, w, 1); fillPx(g, kPanelEdge, x, y + h - 1, w, 1); fillPx(g, kPanelEdge, x, y, 1, h); fillPx(g, kPanelEdge, x + w - 1, y, 1, h); }

void drawNameBox(Graphics& g, const FontFamily& ff, float x, float y, float w, const std::wstring& name, const Color& col)
{
    drawBox(g, x, y, w, 24.0f);
    Font font(&ff, 11.0f, FontStyleBold, UnitPixel);
    SolidBrush b(col);
    StringFormat fmt; fmt.SetAlignment(StringAlignmentCenter); fmt.SetTrimming(StringTrimmingEllipsisCharacter); fmt.SetFormatFlags(StringFormatFlagsNoWrap);
    g.DrawString(name.c_str(), -1, &font, RectF(x + 4.0f, y + 4.0f, w - 8.0f, 18.0f), &fmt, &b);
}


// --- Vyn ---
struct View { bool valid; bool synced; double len; };
View updateView(Editor* ed)       // med låset taget
{
    Core* p = ed->plugin; const bool valid = p->grid.valid(), sy = valid && switchOn(pv(ed, kParamSynced));
    if (valid) { const uint64_t k = p->key(); if (k != ed->mapKey || ed->map.empty()) { ed->map = makeAnchors(p->grid, p->settings()); ed->mapKey = k; } }
    const double len = p->grid.length > 0 ? (double)p->grid.length : (p->drums ? (double)p->drums->frames() : 0.0);
    if (sy != ed->synced && valid && ed->perPx > 0) { const double mid = ed->from + ed->perPx * kVW * 0.5; ed->from = (sy ? mapSrcToDst(ed->map, mid) : mapDstToSrc(ed->map, mid)) - ed->perPx * kVW * 0.5; }
    ed->synced = sy; ed->mapLen = std::max(1.0, sy ? mapSrcToDst(ed->map, len) : len);
    const double all = ed->mapLen / kVW; if (ed->perPx <= 0 || ed->perPx > all) ed->perPx = all;
    ed->perPx = std::max(ed->perPx, 2.0); ed->from = clampd(ed->from, 0.0, std::max(0.0, ed->mapLen - ed->perPx * kVW));
    return { valid, sy, len };
}
double toSrc(const Editor* ed, double d) { return ed->synced ? mapDstToSrc(ed->map, d) : d; }
double toView(const Editor* ed, double s) { return ed->synced ? mapSrcToDst(ed->map, s) : s; }
float viewX(const Editor* ed, double v) { return kX0 + (float)((v - ed->from) / ed->perPx); }
double viewAt(const Editor* ed, double x) { return ed->from + (x - kX0) * ed->perPx; }
double beatPixels(const Editor* ed) { const std::vector<Beat>& b = ed->plugin->grid.beats; return b.size() < 2 ? 0 : (b.back().src - b.front().src) / (double)(b.size() - 1) / ed->perPx; }
int phaseOf(const Core* p, int i) { const int b = barOf(p->params[kParamBar].load()); return (((i - p->grid.one) % b) + b) % b; }
// Taktnummer: takt 1 är filens första takt efter rättningen
int barNumber(const Editor* ed, int i) { const Settings t = ed->plugin->settings(); return (int)std::floor((i - refBeat(ed->plugin->grid, t)) / t.beatsPerBar + 1e-6) + 1; }

// --- TEMPO: linjen i vågformen ---
double beatView(const Editor* ed, double rel) { return toView(ed, ed->plugin->srcOfBeat(ed->plugin->grid, rel)); }
double beatAtX(const Editor* ed, int x) { return ed->plugin->beatOfSrc(ed->plugin->grid, toSrc(ed, viewAt(ed, x))); }
struct TempoScale { double hi, ppb; float y(double v) const { return std::floor(kDY + 46.0f + (float)((hi - v) * ppb)) + 0.5f; } };
TempoScale tempoScale(const Editor* ed)      // 18 px per BPM, tätare om ändringarna är stora
{
    const Core* p = ed->plugin; const double base = p->settings().bpm; double lo = base, hi = base; for (int k = 0; k < (int)p->grid.tempo.size(); ++k) { const double v = p->tempoBpm(k); lo = std::min(lo, v); hi = std::max(hi, v); }
    return { hi + 1.4, std::min(18.0, 119.0 / (hi - lo + 3.6)) };
}
float tempoX(const Editor* ed, double at) { const float x = std::floor(viewX(ed, beatView(ed, at)) + 0.5f) + 0.5f; return std::max(-20000.0f, std::min(20000.0f, x)); }
// Linjen från punkt k till nästa (-1 = före den första), i skärmpunkter
void tempoPath(const Editor* ed, const TempoScale& sc, int k, std::vector<PointF>& o)
{
    const Core* p = ed->plugin; const std::vector<TempoPoint>& t = p->grid.tempo; const int n = (int)t.size(); const float y = sc.y(p->lineBpm(k, k >= 0 ? t[(size_t)k].at : 0));
    const float x0 = k < 0 ? kX0 - 4.0f : tempoX(ed, t[(size_t)k].at), x1 = k + 1 < n ? tempoX(ed, t[(size_t)k + 1].at) : kX1 + 4.0f; if (x1 < x0) return; o.push_back(PointF(x0, y));
    if (k >= 0 && k + 1 < n) {
        const TempoPoint &a = t[(size_t)k], &z = t[(size_t)k + 1]; const double v0 = p->tempoBpm(k), v1 = p->tempoBpm(k + 1); if (a.curve != 0 && z.at > a.at && v0 != v1) { const int m = 64; for (int i = 1; i < m; ++i) { const double u = i / (double)m; o.push_back(PointF(std::max(-20000.0f, std::min(20000.0f, viewX(ed, beatView(ed, a.at + u * (z.at - a.at))) + 0.5f)), (float)(kDY + 46.5 + (sc.hi - (v0 + (v1 - v0) * curveShape(u, a.curve))) * sc.ppb))); } }
        o.push_back(PointF(x1, sc.y(v1)));
    } else o.push_back(PointF(x1, y));
}
// Rutorna med BPM: låtens längst till höger, och punktens vid punkten
RectDef songTag(const Editor* ed, const TempoScale& sc) { return { kX1 - 56.0f, sc.y(ed->plugin->settings().bpm) - 10.0f, 52.0f, 20.0f }; }
RectDef tagFor(float x, float y) { if (x < kX0 || x > kX1) return { 0, 0, 0, 0 }; return { std::floor(std::max(kX0 + 30.0f, std::min(kX1 - 54.0f, x - 26.0f))), y + 29.0f > kDY + kDH - 16.0f ? y - 29.0f : y + 10.0f, 52.0f, 20.0f }; }
RectDef pointTag(const Editor* ed, const TempoScale& sc, int k) { return ed->plugin->tempoOk(k) ? tagFor(tempoX(ed, ed->plugin->grid.tempo[(size_t)k].at), sc.y(ed->plugin->tempoBpm(k))) : RectDef{ 0, 0, 0, 0 }; }
int tagAt(const Editor* ed, int x, int y) { const TempoScale sc = tempoScale(ed); return ed->selTempo > 0 && pointTag(ed, sc, ed->selTempo).hit(x, y) ? 2 : (songTag(ed, sc).hit(x, y) ? 1 : 0); }
// Vad som ligger under musen: punkt k, eller linjen efter punkt k
bool tempoAt(const Editor* ed, int x, int y, int& k, bool& line)
{
    const Core* p = ed->plugin; const std::vector<TempoPoint>& t = p->grid.tempo; if (y < kWY) return false; const TempoScale sc = tempoScale(ed); double bd = 82, ld = 37; bool hit = false; line = false; int lk = -2;
    for (int j = 0; j < (int)t.size(); ++j) { const double dx = tempoX(ed, t[(size_t)j].at) - x, dy = sc.y(p->tempoBpm(j)) - y, d = dx * dx + dy * dy; if (d < bd || (d == bd && j)) { bd = d; k = j; hit = true; } }
    if (hit) return true; if (tagAt(ed, x, y)) return false;
    std::vector<PointF> o; for (int j = -1; j < (int)t.size(); ++j) { o.clear(); tempoPath(ed, sc, j, o); for (size_t i = 1; i < o.size(); ++i) { const double vx = o[i].X - o[i - 1].X, vy = o[i].Y - o[i - 1].Y, n = vx * vx + vy * vy, u = n > 0 ? clampd(((x - o[i - 1].X) * vx + (y - o[i - 1].Y) * vy) / n, 0, 1) : 0, ex = o[i - 1].X + u * vx - x, ey = o[i - 1].Y + u * vy - y; if (ex * ex + ey * ey < ld) { ld = ex * ex + ey * ey; lk = j; } } }
    if (lk > -2) { k = lk; line = true; }
    return lk > -2;
}
// Kan man dra i linjen efter punkt k? Böja den (olika BPM), eller flytta punkterna
bool lineBends(const Core* p, int k) { return p->tempoOk(k) && p->tempoOk(k + 1) && std::fabs(p->tempoBpm(k) - p->tempoBpm(k + 1)) > 1e-6 && p->grid.tempo[(size_t)k + 1].at > p->grid.tempo[(size_t)k].at; }
// Rättade småslag: var slaget hamnar i vyn, och den korta linjen
const float kHY = kDY + 114.0f;
double hitView(const Editor* ed, int i) { const Grid& g = ed->plugin->grid; const Hit& h = g.hits[(size_t)i]; return ed->synced ? toView(ed, h.src) : hitTarget(g, h); }
double hitSrcAt(const Editor* ed, int i, double v)      // det omvända: ett ställe i vyn till originalets tid, inom slagets taktslag
{
    const Grid& g = ed->plugin->grid; int b; double f, q, ms; if (!ed->synced || !offGrid(g, g.hits[(size_t)i], b, f, q, ms)) return v;
    const double s0 = g.beats[(size_t)b].src, s1 = g.beats[(size_t)b + 1].src, a = toView(ed, s0), z = toView(ed, s1); return s0 + (v - a) / std::max(1.0, z - a) * (s1 - s0);
}
int fixedAt(const Editor* ed, int x, int y)      // rättat slag vars linje eller cyan triangel ligger under musen
{
    if (y < kHY || y >= kDY + kDH || beatPixels(ed) < 14) return -1; const Grid& g = ed->plugin->grid; int bi = -1; double bd = 6.5; for (int i = 0; i < (int)g.hits.size(); ++i) { if (!g.hits[(size_t)i].fix) continue; int b; double f, q, ms; const double d = std::fabs(viewX(ed, hitView(ed, i)) - x); if (d < bd && offGrid(g, g.hits[(size_t)i], b, f, q, ms)) { bd = d; bi = i; } } return bi;
}
bool lineMoves(const Core* p, int k) { return p->tempoFree(k) || (k >= 0 && p->tempoFree(k + 1)); }
// Läget som i musikprogrammet: takt.slag.16-del
std::wstring tempoPlace(const Editor* ed, double rel)
{
    const Settings t = ed->plugin->settings(); const double b = rel + ed->plugin->grid.one - refBeat(ed->plugin->grid, t) + 1e-6; const double bar = std::floor(b / t.beatsPerBar), beat = std::floor(b - bar * t.beatsPerBar), q = (b - bar * t.beatsPerBar - beat) * 4; const bool even = std::fabs(q - std::floor(q + 0.5)) < 0.01;
    wchar_t w[40]; if (even) swprintf(w, 40, L"%d.%d.%d", (int)bar + 1, (int)beat + 1, (int)std::floor(q + 0.5) + 1); else swprintf(w, 40, L"%d.%d.%.2f", (int)bar + 1, (int)beat + 1, q + 1); return w;
}
bool suggestionFree(const Editor* ed, const Suggestion& s) { const Core* p = ed->plugin; const double b = p->settings().bpm; for (double u = 0.1; u < 1; u += 0.2) { const double at = s.from + u * (s.to - s.from); if (std::fabs(p->lineBpm(p->tempoBefore(at), at) - b) > 0.5) return false; } return true; }      // inget eget tempo där än
void selectTempo(Editor* ed, int k) { ed->selTempo = k; if (k >= 0) ed->selBeat = ed->selHit = -1; }
// Loopen: ettan närmast musen, i taktslag från ettan. way: -1 = före, 1 = efter, 0 = närmast
double barAtX(const Editor* ed, int x, int way)
{
    const Core* p = ed->plugin; const int bar = barOf(p->params[kParamBar].load()); const double lo = std::ceil(p->firstAt() / bar), hi = std::floor(p->lastAt() / bar), b = beatAtX(ed, x) / bar;
    return bar * clampd(way < 0 ? std::floor(b + 0.05) : (way > 0 ? std::ceil(b - 0.05) : std::floor(b + 0.5)), lo, hi);
}
int loopAt(const Editor* ed, int x)        // 0 = utanför, 2 = början, 3 = slutet, 4 = mitten
{
    const Core::Loop& l = ed->plugin->loop; if (!l.set()) return 0; const float a = viewX(ed, beatView(ed, l.a)), z = viewX(ed, beatView(ed, l.b)), t = std::min(6.0f, (z - a) / 4);
    if (x >= a - 5 && x <= a + t) return 2; if (x >= z - t && x <= z + 5) return 3; return x > a && x < z ? 4 : 0;
}

void drawWave(Editor* ed, Graphics& g, float y, float h, double from, double perPx, const Color& c)
{
    const PeaksPtr pk = ed->plugin->peaks; if (!pk || !pk->a) return;
    static thread_local std::vector<RectF> rc; rc.clear(); const float mid = std::floor(y + h / 2), amp = h / 2 - 2; double s0 = toSrc(ed, from);
    float norm = 0; for (size_t i = 0; i < pk->lo[2].size(); ++i) norm = std::max(norm, std::max(-pk->lo[2][i], pk->hi[2][i])); norm = norm > 1e-6f ? 1.0f / norm : 1.0f;
    for (int i = 0; i < (int)kVW; ++i) { const double s1 = toSrc(ed, from + (i + 1) * perPx); float lo, hi; pk->range(s0, s1, lo, hi); s0 = s1; const float a = std::floor(mid - hi * norm * amp + 0.5f), b = std::floor(mid - lo * norm * amp + 0.5f); if (b > a || hi != 0) rc.push_back(RectF(kX0 + i, a, 1.0f, std::max(1.0f, b - a))); }
    SolidBrush b(c); if (!rc.empty()) g.FillRectangles(&b, rc.data(), (INT)rc.size());
}

void paintLoop(Editor* ed, Graphics& g)
{
    const Core::Loop& l = ed->plugin->loop; if (!l.set()) return; const float a = std::max(kX0 - 10.0f, (float)std::floor(viewX(ed, beatView(ed, l.a)) + 0.5f)), z = std::min(kX1 + 10.0f, (float)std::floor(viewX(ed, beatView(ed, l.b)) + 0.5f)); if (z <= a) return;
    Crisp k(g); const float w = std::max(3.0f, z - a); fillPx(g, l.on ? Color(255, 0, 120, 140) : Color(255, 48, 52, 58), a, kLY + 1, w, 10); const Color e = l.on ? kCyan : Color(255, 110, 115, 122); if (w > 12) { fillPx(g, e, a, kLY + 1, 3, 10); fillPx(g, e, a + w - 3, kLY + 1, 3, 10); }
    if (l.on) fillPx(g, Color(14, 255, 255, 255), a, kWY, w, kDH - 42);
}
void paintTempo(Editor* ed, Graphics& g, const FontFamily& ff)
{
    Core* p = ed->plugin; const std::vector<TempoPoint>& t = p->grid.tempo; const int n = (int)t.size();
    const TempoScale sc = tempoScale(ed); const double base = p->settings().bpm; const float y0 = sc.y(base), top = kWY + 2.0f, bot = kDY + kDH - 16.0f; const int step = sc.ppb >= 9 ? 1 : (sc.ppb >= 4.5 ? 2 : (sc.ppb >= 1.8 ? 5 : 10));
    const int v0 = (int)std::ceil((sc.hi - (bot - kDY - 46.0f) / sc.ppb) / step) * step, v1 = (int)std::floor((sc.hi + 12.0 / sc.ppb) / step) * step; std::vector<PointF> pt; for (int k = -1; k < n; ++k) tempoPath(ed, sc, k, pt);
    {
        Crisp k(g); for (int v = v0; v <= v1; v += step) if (sc.y(v) > top && sc.y(v) < bot) fillPx(g, Color(n ? 46 : 26, 255, 255, 255), kX0 + 1, sc.y(v) - 0.5f, kVW - 2, 1);      // vågräta BPM-linjer
        for (int i = 0; i < n; ++i) {      // där tempot är ett annat än låtens
            const bool last = i + 1 >= n; if (t[(size_t)i].bpm <= 0 && (last || t[(size_t)i + 1].bpm <= 0)) continue; const double c0 = t[(size_t)i].at, c1 = last ? p->lastAt() : t[(size_t)i + 1].at; const float a = std::max(kX0, tempoX(ed, c0)), z = last ? kX1 : std::min(kX1, tempoX(ed, c1)); if (z <= a) continue;
            fillPx(g, Color(16, 0, 220, 255), a, kWY, z - a, kDH - 42.0f); for (float x = a - std::fmod(a - kX0, 8.0f); x < z; x += 8) if (x > kX0) fillPx(g, kCyan, x, y0 - 0.5f, 4, 1);
            if ((tempoX(ed, c1) - tempoX(ed, c0)) / std::max(0.5, c1 - c0) >= 16) for (double b = std::floor(c0) + 0.5; b < c1; b += 1) if (b > c0) { const float x = std::floor(viewX(ed, beatView(ed, b)) + 0.5f); if (x > kX0 && x < kX1) fillPx(g, Color(70, 255, 255, 255), x, kWY, 1, kDH - 42); }      // åttondelar
        }
    }
    const bool hotLine = ed->hovLine || (ed->dragTempo >= 0 && ed->dragLine);
    Pen shadow(Color(170, 8, 9, 10), 5.0f), ln(Color(255, 250, 250, 250), 2.0f); ln.SetLineJoin(LineJoinRound); g.DrawLines(&shadow, pt.data(), (INT)pt.size()); g.DrawLines(&ln, pt.data(), (INT)pt.size());
    if (hotLine) { std::vector<PointF> q; tempoPath(ed, sc, ed->dragTempo >= 0 ? ed->dragTempo : ed->hovTempo, q); const bool flat = ed->dragBend && ed->dragMoved && p->tempoOk(ed->dragTempo) && t[(size_t)ed->dragTempo].curve == 0; Pen c(flat ? kOrange : kCyan, flat ? 3.0f : 2.0f); if (q.size() > 1) g.DrawLines(&c, q.data(), (INT)q.size()); }
    { Crisp k(g); fillPx(g, Color(225, 12, 13, 15), kX0 + 1.0f, kWY, 26.0f, kDH - 42.0f); }
    for (int v = v0; v <= v1; v += step) if (sc.y(v) > top + 6 && sc.y(v) < bot - 4) { wchar_t w[8]; swprintf(w, 8, L"%d", v); drawText(g, w, ff, 10, FontStyleRegular, n ? kText : kTextDim, kX0 + 3.0f, sc.y(v) - 8.0f, 30.0f, StringAlignmentNear); }
    for (int k = 0; k < n; ++k) { const float x = tempoX(ed, t[(size_t)k].at), y = sc.y(p->tempoBpm(k)); if (x < kX0 - 8 || x > kX1 + 8) continue; const bool hot = k == ed->hovTempo && !ed->hovLine; const float rr = hot ? 5.0f : 4.0f; SolidBrush o(Color(255, 8, 9, 10)), c(hot ? Color(255, 255, 255, 255) : (k == ed->selTempo ? kCyan : Color(255, 200, 205, 210))); g.FillEllipse(&o, x - 6, y - 6, 12.0f, 12.0f); g.FillEllipse(&c, x - rr, y - rr, rr * 2, rr * 2); }
    auto tag = [&](const RectDef& r, double v) { if (r.w <= 0) return; wchar_t w[16]; swprintf(w, 16, L"%.2f", v); drawBox(g, r.x, r.y, r.w, r.h); drawText(g, w, ff, 11, FontStyleBold, kCyan, r.x, r.y + 2.0f, r.w, StringAlignmentCenter); };
    tag(songTag(ed, sc), base);
    // BPM vid den valda punkten och den man pekar på eller drar i. Linjen: båda punkterna när de flyttas, vid musen när den böjs
    auto point = [&](int k) { if (p->tempoOk(k)) tag(pointTag(ed, sc, k), p->tempoBpm(k)); };
    if (ed->dragTempo >= 0 && ed->dragLine && ed->dragBend) { const int k = ed->dragTempo; if (lineBends(p, k)) { const double b = t[(size_t)k].at + ed->dragU * (t[(size_t)k + 1].at - t[(size_t)k].at), v = p->lineBpm(k, b); tag(tagFor(tempoX(ed, b), sc.y(v)), v); } }
    else if (ed->dragTempo >= 0) { point(ed->dragTempo); if (ed->dragLine) point(ed->dragTempo + 1); }
    else { if (ed->hovTempo >= 0 && !ed->hovLine && ed->hovTempo != ed->selTempo) point(ed->hovTempo); if (ed->selTempo > 0 || (ed->selTempo == 0 && ed->hovTempo == 0 && !ed->hovLine)) point(ed->selTempo); }
}

// De rättade småslagen: en kort linje dit slaget flyttas. Den grå triangeln visar var det spelades
void paintHits(Editor* ed, Graphics& g, const FontFamily& ff)
{
    const Grid& gr = ed->plugin->grid; const float bot = kDY + kDH - 13.0f, yb = kDY + kDH - 3.0f; const int show = ed->dragHit >= 0 ? ed->dragHit : (ed->hovHit >= 0 ? ed->hovHit : ed->selHit); float tx = -1; double tv = 0;
    for (int i = 0; i < (int)gr.hits.size(); ++i) {
        const Hit& h = gr.hits[(size_t)i]; int b; double f, q, ms; if (!h.fix || !offGrid(gr, h, b, f, q, ms)) continue; const float z = std::floor(viewX(ed, hitView(ed, i)) + 0.5f); if (z < kX0 - 8 || z > kX1 + 8) continue; const float a = ed->synced ? z : std::floor(viewX(ed, h.src) + 0.5f);
        { Crisp k(g); if (i == ed->selHit || i == ed->dragHit) fillPx(g, Color(50, 0, 220, 255), z - 4, kHY, 9, bot - kHY); fillPx(g, kCyan, z, kHY, 1, bot - kHY); fillPx(g, kCyan, z - 3, kHY, 7, 1); if (a != z) fillPx(g, kCyan, std::min(a, z), yb - 4, std::fabs(a - z), 1); }
        SolidBrush c(kCyan); const PointF t[3] = { PointF(z + 0.5f - 4.5f, yb), PointF(z + 0.5f + 4.5f, yb), PointF(z + 0.5f, yb - 8) }; g.FillPolygon(&c, t, 3); if (i == show) { tx = z; tv = (hitTarget(gr, h) - h.src) / kRate * 1000; }
    }
    if (tx < kX0 || tx > kX1) return; wchar_t w[24]; swprintf(w, 24, L"%+.0f ms", tv); const float bx = tx + 62 > kX1 ? tx - 62 : tx + 8; drawBox(g, bx, kHY + 2, 54, 20); drawText(g, w, ff, 11, FontStyleBold, kCyan, bx, kHY + 4, 54, StringAlignmentCenter);
}

void paintGrid(Editor* ed, Graphics& g, const FontFamily& ff)
{
    Core* p = ed->plugin; const View v = updateView(ed);
    drawPanel(g, 20.0f, kGY, 1240.0f, kGH); drawText(g, L"GRID", ff, 14, FontStyleBold, kTextDim, 35.0f, kGY + 14.0f, 80.0f, StringAlignmentNear);
    {
        const wchar_t* nm[4] = { L"BEAT", L"MOVED", L"ESTIMATED", L"HIT OFF GRID" }; const Color cl[4] = { kCyan, Color(255, 250, 250, 250), Color(255, 110, 115, 122), kOrange }; float w[4], inner = 0;
        for (int i = 0; i < 4; ++i) { w[i] = textWidthPx(g, ff, 10, FontStyleBold, nm[i]); inner += 25.0f + w[i]; }
        const float bw = std::floor(inner + 8.0f), lx = kX1 - bw; drawBox(g, lx, kGY + 12.0f, bw, 24.0f); float x = std::floor(lx + 10.0f);
        for (int i = 0; i < 4; ++i) { fillSquare(g, x, kGY + 21.0f, cl[i]); drawText(g, nm[i], ff, 10, FontStyleBold, kText, x + 11.0f, kGY + 16.0f, 110.0f, StringAlignmentNear); x += 25.0f + w[i]; }
    }
    { Crisp k(g); fillPx(g, kGraphBg, kX0, kOY, kVW, kOH); fillPx(g, kGraphBg, kX0, kDY, kVW, kDH); fillPx(g, Color(255, 26, 29, 33), kX0, kDY, kVW, 16); fillPx(g, Color(255, 18, 20, 23), kX0, kLY, kVW, 12); }
    if (ed->mapLen > 1) {
        const double all = ed->mapLen / kVW;
        { Crisp k(g); drawWave(ed, g, kOY, kOH, 0, all, Color(255, 66, 70, 76)); drawWave(ed, g, kDY + 16.0f, kDH - 32.0f, ed->from, ed->perPx, kTrack);
          fillPx(g, Color(38, 255, 255, 255), kX0 + (float)std::floor(ed->from / all), kOY, std::max(3.0f, (float)std::floor(ed->perPx * kVW / all)), kOH); }
        if (v.valid) {
            std::vector<double> pos; for (const Anchor& a : ed->map) if (a.beat) pos.push_back(ed->synced ? a.dst : a.src);
            const std::vector<Beat>& b = p->grid.beats; const int n = (int)std::min(pos.size(), b.size());
            // Tempokurvan genom hela låten (snitt över fyra slag)
            if (n > 6) {
                const double avg = ed->synced ? p->settings().bpm : stats(p->grid).avg; double span = 0.02 * avg; std::vector<std::pair<double, double>> cv;
                for (int i = 0; i + 4 < n; ++i) { if (pos[i] < 0 || pos[i + 4] > ed->mapLen) continue; const double t = 4 * 60 * kRate / (pos[i + 4] - pos[i]); cv.push_back({ pos[i + 2], t }); span = std::max(span, std::fabs(t - avg)); }
                std::vector<PointF> pt; for (auto& q : cv) pt.push_back(PointF(kX0 + (float)(q.first / all), kOY + kOH / 2 - (float)((q.second - avg) / span) * (kOH / 2 - 5)));
                Pen line(kCyan, 1.5f); if (pt.size() > 1) g.DrawLines(&line, pt.data(), (INT)pt.size());
                wchar_t t[48]; swprintf(t, 48, L"\u00B1%.1f BPM", span); { SolidBrush q(Color(200, 12, 13, 15)); g.FillRectangle(&q, kX0 + 2.0f, kOY + 2.0f, 58.0f, 15.0f); } drawText(g, t, ff, 10, FontStyleRegular, kText, kX0 + 4.0f, kOY + 2.0f, 100.0f, StringAlignmentNear);
            }
            g.SetClip(RectF(kX0, kDY, kVW, kDH));
            const double beatPx = n > 1 ? (pos[n - 1] - pos[0]) / (n - 1) / ed->perPx : 0; const int bar = barOf(pv(ed, kParamBar)); int num = 1;
            { int k = 0; while (phaseOf(p, k) != 0) ++k; num = barNumber(ed, k); num -= k / bar; }
            int firstOne = 0; while (firstOne < n && phaseOf(p, firstOne) != 0) ++firstOne; num += firstOne / bar; const double barPx = beatPx * bar; const int every = barPx >= 26 ? 1 : (barPx >= 13 ? 2 : (barPx >= 6.5 ? 4 : (barPx > 3.2 ? 8 : 16)));
            for (int i = 0; i < n; ++i) {
                const float x = std::floor(viewX(ed, pos[i]) + 0.5f); if (x < kX0 - 40 || x > kX1 + 2) continue; const int ph = phaseOf(p, i); const int barNo = num + (int)std::floor((double)(i - firstOne) / bar);
                const bool show = ph == 0 ? (barPx >= 5 || (barNo - 1) % every == 0) : beatPx >= 7; if (!show) continue;
                const bool sel = i == ed->selBeat; Color c = b[i].kind == kUser ? Color(255, 250, 250, 250) : (b[i].kind == kEstimated ? Color(255, 110, 115, 122) : kCyan); if (ph != 0 && !sel) c = Color(130, c.GetR(), c.GetG(), c.GetB());
                { Crisp k(g); if (b[i].kind == kEstimated) { for (float yy = kWY; yy < kDY + kDH - 14; yy += 6) fillPx(g, c, x, yy, 1, 3); } else fillPx(g, c, x, kWY, 1, kDH - 42); if (sel) { fillPx(g, Color(46, 0, 220, 255), x - 5, kDY, 11, kDH); } }
                if (beatPx >= 14 || ph == 0) { SolidBrush br(c); const float s = ph == 0 ? 5.0f : 3.5f; const PointF t[3] = { PointF(x + 0.5f - s, kWY), PointF(x + 0.5f + s, kWY), PointF(x + 0.5f, kWY + s * 1.5f) }; g.FillPolygon(&br, t, 3); }
                if (ph == 0 && barNo >= 1 && (barNo - 1) % every == 0) { wchar_t t[16]; swprintf(t, 16, L"%d", barNo); drawText(g, t, ff, 10, FontStyleBold, kText, x + 3.0f, kDY, 44.0f, StringAlignmentNear); }
            }
            // Mellanslagen
            if (beatPx >= 14) for (const Hit& h : p->grid.hits) {
                const double d = toView(ed, h.src); const float x = std::floor(viewX(ed, d) + 0.5f) + 0.5f; if (x < kX0 - 6 || x > kX1 + 6) continue; int bi; double f, q, ms; if (!offGrid(p->grid, h, bi, f, q, ms)) continue;
                if (ed->synced) { const double a = pos[(size_t)bi], z = pos[(size_t)bi + 1]; ms = (d - (a + q * (z - a))) / kRate * 1000; }
                const bool late = std::fabs(ms) > 15; const Color c = h.fix ? (ed->synced ? kCyan : Color(255, 110, 115, 122)) : (late ? kOrange : Color(255, 110, 115, 122)); SolidBrush br(c); const float yb = kDY + kDH - 3.0f; const PointF t[3] = { PointF(x - 4.5f, yb), PointF(x + 4.5f, yb), PointF(x, yb - 8.0f) }; g.FillPolygon(&br, t, 3);
                if (!h.fix && late && beatPx > 90) { wchar_t w[16]; swprintf(w, 16, L"%+.0f", ms); drawText(g, w, ff, 9, FontStyleRegular, kOrange, x + 5.0f, kDY + kDH - 15.0f, 40.0f, StringAlignmentNear); }
            }
            paintLoop(ed, g); paintTempo(ed, g, ff); if (beatPx >= 14) paintHits(ed, g, ff);
            g.ResetClip();
            // Översikten: eget tempo och loopen tydligt, förslag svagt med trummisens BPM
            { Crisp k(g); auto OX = [&](double at) { return kX0 + (float)std::floor(beatView(ed, at) / all); }; const std::vector<TempoPoint>& t = p->grid.tempo;
              for (size_t i = 0; i < t.size(); ++i) { const bool last = i + 1 >= t.size(); if (t[i].bpm <= 0 && (last || t[i + 1].bpm <= 0)) continue; const float a = OX(t[i].at), z = last ? kX1 - 1.0f : OX(t[i + 1].at); fillPx(g, Color(70, 0, 220, 255), a, kOY + 1.0f, std::max(1.0f, z - a), kOH - 2.0f); }
              if (p->loop.set()) { const float a = std::max(kX0 + 1, OX(p->loop.a)), z = OX(p->loop.b); fillPx(g, p->loop.on ? kCyan : Color(255, 110, 115, 122), a, kOY + 1.0f, std::max(2.0f, z - a), 3.0f); } }
            for (const Suggestion& q : p->suggestions) if (suggestionFree(ed, q)) { const float a = kX0 + (float)std::floor(beatView(ed, q.from) / all), z = kX0 + (float)std::floor(beatView(ed, q.to) / all); { Crisp k(g); fillPx(g, Color(24, 0, 220, 255), a, kOY + 1.0f, z - a, kOH - 2.0f); fillPx(g, Color(150, 0, 220, 255), a, kOY + kOH - 4.0f, z - a, 2.0f); } if (z - a > 28) { wchar_t w[16]; swprintf(w, 16, L"%.1f", q.bpm); const float m = std::floor((a + z) / 2); { SolidBrush bk(Color(225, 12, 13, 15)); g.FillRectangle(&bk, m - 17.0f, kOY + 3.0f, 34.0f, 14.0f); } drawText(g, w, ff, 10, FontStyleBold, kCyan, m - 30.0f, kOY + 3.0f, 60.0f, StringAlignmentCenter); } }
        }
    }
    else drawText(g, p->busy.load() ? L"" : L"Drop the drum track here, or press LOAD MASTER", ff, 13, FontStyleRegular, kTextDim, kX0, kDY + kDH / 2 - 10.0f, kVW, StringAlignmentCenter);
    framePx(g, kX0, kOY, kVW, kOH); framePx(g, kX0, kDY, kVW, kDH);
    const bool onTempo = ed->selTempo >= 0 || ed->hovLine || ed->hovTempo >= 0; const wchar_t* hint = !v.valid ? L"" : (ed->selHit >= 0 || ed->hovHit >= 0) ? L"Drag the short line = move that hit \u00B7 double-click it = as played" : (onTempo ? L"Tempo line: double-click = new point \u00B7 double-click a point = remove \u00B7 drag between two points = curve" : (ed->synced ? L"Corrected time. Choose ORIGINAL to edit the grid." : L"Drag a beat to move it \u00B7 double-click the white line = tempo point \u00B7 wheel = zoom"));
    drawText(g, hint, ff, 11, FontStyleRegular, kTextDim, kX1 - 640.0f, kEY + 5.0f, 640.0f, StringAlignmentFar);
}

void paintTiming(Editor* ed, Graphics& g, const FontFamily& ff)
{
    Core* p = ed->plugin; const bool valid = p->grid.valid(); drawPanel(g, 20.0f, kBY, 426.0f, kBH); drawText(g, L"TIMING", ff, 14, FontStyleBold, kTextDim, 35.0f, kBY + 14.0f, 80.0f, StringAlignmentNear);
    drawText(g, L"BEATS PER BAR", ff, 10, FontStyleBold, kText, 224.0f, kBY + 17.0f, 104.0f, StringAlignmentFar); drawBox(g, 366.0f, kBY + 12.0f, 28.0f, 24.0f); wchar_t w[160]; swprintf(w, 160, L"%d", barOf(pv(ed, kParamBar))); drawText(g, w, ff, 11, FontStyleBold, kCyan, 366.0f, kBY + 16.0f, 28.0f, StringAlignmentCenter);
    { Crisp k(g); fillPx(g, Color(255, 32, 35, 39), kX0, kBY + 150.0f, 390.0f, 1.0f); }
    const Stats s = stats(p->grid); int est = 0, fnd = 0, mov = 0, off = 0, fix = 0;
    if (valid) { for (const Beat& b : p->grid.beats) if (b.src >= 0 && b.src < p->grid.length) { est += b.kind == kEstimated; fnd += b.kind == kFound; mov += b.kind == kUser; } for (const Hit& h : p->grid.hits) { int bi; double f, q, ms; if (offGrid(p->grid, h, bi, f, q, ms)) { off += std::fabs(ms) > 15; } fix += h.fix != 0; } }
    auto row = [&](int i, const wchar_t* l, const wchar_t* t) { const float y = kBY + 160.0f + i * 22.0f; drawText(g, l, ff, 10, FontStyleBold, kTextDim, kX0 - 2.0f, y + 2.0f, 110.0f, StringAlignmentNear); drawText(g, t, ff, 12, FontStyleRegular, valid ? kText : kTextDim, 146.0f, y, 290.0f, StringAlignmentNear); };
    if (valid) swprintf(w, 160, L"%.2f BPM  (%.1f - %.1f)", s.avg, s.lo, s.hi); else wcscpy(w, L"-"); row(0, L"MASTER", w);
    if (valid) swprintf(w, 160, L"%d found, %d moved, %d estimated", fnd, mov, est); else wcscpy(w, L"-"); row(1, L"BEATS", w);
    if (valid) swprintf(w, 160, L"%d more than 15 ms off, %d fixed", off, fix); else wcscpy(w, L"-"); row(2, L"HITS BETWEEN", w);
    const int ti = ed->hovTempo >= 0 && !ed->hovLine && ed->dragTempo < 0 ? ed->hovTempo : ed->selTempo;
    if (valid && p->tempoOk(ti)) { swprintf(w, 160, L"%ls, %.2f BPM", tempoPlace(ed, p->grid.tempo[(size_t)ti].at).c_str(), p->tempoBpm(ti)); row(3, L"TEMPO POINT", w); return; }
    if (const int hi = ed->selHit; valid && hi >= 0 && hi < (int)p->grid.hits.size() && p->grid.hits[(size_t)hi].fix) { const Hit& h = p->grid.hits[(size_t)hi]; const double to = hitTarget(p->grid, h); swprintf(w, 160, L"%ls, %+.0f ms", tempoPlace(ed, p->beatOfSrc(p->grid, to)).c_str(), (to - h.src) / kRate * 1000); row(3, L"HIT", w); return; }
    const int sb = ed->selBeat; if (valid && sb >= 0 && sb + 1 < (int)p->grid.beats.size()) { const double d = p->grid.beats[(size_t)sb + 1].src - p->grid.beats[(size_t)sb].src; swprintf(w, 160, L"bar %d beat %d, %.1f BPM to the next", barNumber(ed, sb), phaseOf(p, sb) + 1, 60 * kRate / d); } else wcscpy(w, L"-"); row(3, L"SELECTED", w);
}

void paintTracks(Editor* ed, Graphics& g, const FontFamily& ff)
{
    Core* p = ed->plugin; drawPanel(g, kTX, kBY, kTW, kBH); drawText(g, L"TRACKS", ff, 14, FontStyleBold, kTextDim, kTX + 15.0f, kBY + 14.0f, 80.0f, StringAlignmentNear);
    const float L = kTX + 18.0f, R = kTX + kTW - 18.0f; const bool busy = p->busy.load();
    { Font f(&ff, 11.0f, FontStyleRegular, UnitPixel); SolidBrush b(kText); StringFormat sf; sf.SetTrimming(StringTrimmingEllipsisCharacter); sf.SetFormatFlags(StringFormatFlagsNoWrap); g.DrawString(utf8w(p->status).c_str(), -1, &f, RectF(kTX + 298.0f, kBY + (busy ? 11.0f : 16.0f), 318.0f, 18.0f), &sf, &b); }
    if (busy) { Crisp k(g); fillPx(g, Color(255, 40, 43, 47), kTX + 300.0f, kBY + 30.0f, 310.0f, 4.0f); fillPx(g, kCyan, kTX + 300.0f, kBY + 30.0f, std::floor(310.0f * (float)clampd(p->progress.load(), 0, 1)), 4.0f); }
    const Core::Keys ks = p->keys(); const int n = (int)p->tracks.size(); ed->rowTop = std::max(0, std::min(ed->rowTop, n - kRows));
    { Crisp k(g); fillPx(g, kGraphBg, L, kRowY, R - L, kRows * kRowH); }
    for (int i = 0; i < kRows && ed->rowTop + i < n; ++i) {
        const int t = ed->rowTop + i; const Track& tr = p->tracks[(size_t)t]; const float y = kRowY + i * kRowH; const bool ms = t == p->drumIndex;
        { Crisp k(g); if (ms) fillPx(g, Color(255, 38, 29, 16), L, y, R - L, kRowH); fillPx(g, Color(255, 32, 35, 39), L, y + kRowH - 1, R - L, 1); }
        Font f(&ff, 12.0f, FontStyleRegular, UnitPixel); SolidBrush b(ms ? kOrange : kText); StringFormat sf; sf.SetTrimming(StringTrimmingEllipsisCharacter); sf.SetFormatFlags(StringFormatFlagsNoWrap);
        drawText(g, ms ? L"MASTER" : L"SLAVE", ff, 10, FontStyleBold, ms ? kOrange : kTextDim, L + 6.0f, y + 6.0f, 60.0f, StringAlignmentNear);
        g.DrawString(utf8w(stemOf(tr.path)).c_str(), -1, &f, RectF(L + 66.0f, y + 4.0f, 218.0f, 18.0f), &sf, &b);
        const RectDef so = { L + 292.0f, y + 2.0f, 24.0f, 20.0f }, mu = { L + 322.0f, y + 2.0f, 24.0f, 20.0f }; drawButtonRect(g, ff, so, L"S", tr.solo, kCyan, 10.0f); drawButtonRect(g, ff, mu, L"M", tr.mute, kOrange, 10.0f);
        const bool known = tr.mode == kModeAuto && tr.syncedMode == kModeAuto && tr.synced; const wchar_t* md = tr.mode == kModeSplice ? L"SPLICE" : (tr.mode == kModeSmooth ? L"SMOOTH" : (!known ? L"AUTO" : (tr.used == kModeSmooth ? L"AUTO: SMOOTH" : L"AUTO: SPLICE"))); const RectDef mr = { L + 360.0f, y + 2.0f, 100.0f, 20.0f }; drawButtonRect(g, ff, mr, md, tr.mode != kModeAuto, kCyan, 10.0f);
        if (!ms) drawButtonRect(g, ff, { L + 468.0f, y + 2.0f, 40.0f, 20.0f }, tr.level == 16 ? L"1/16" : (tr.level == 4 ? L"1/4" : L"1/8"), tr.level != 8, kCyan, 10.0f);
        std::string s; const bool cur = p->grid.valid() && Core::current(tr, ks.of(p->levelOf(tr))); const float pr = p->trackProgress(tr.id);
        if (tr.failed) s = tr.note; else if (!tr.raw) s = pr >= 0 || ms ? "loading" : "waiting"; else if (!p->grid.valid()) s = "waiting for the master"; else if (cur) s = "synced" + tr.note; else { s = "syncing"; if (pr > 0) s += " " + std::to_string((int)(pr * 100)) + " %"; }
        SolidBrush ib(tr.failed ? Color(255, 235, 90, 80) : (cur ? kCyan : kTextDim)); Font f2(&ff, 11.0f, FontStyleRegular, UnitPixel); g.DrawString(utf8w(s).c_str(), -1, &f2, RectF(L + 520.0f, y + 5.0f, R - L - 550.0f, 18.0f), &sf, &ib);
        if (t != p->drumIndex) { Pen x(kTextDim, 1.5f); g.DrawLine(&x, R - 17.0f, y + 9.0f, R - 10.0f, y + 16.0f); g.DrawLine(&x, R - 10.0f, y + 9.0f, R - 17.0f, y + 16.0f); }
    }
    if (n == 0) drawText(g, L"LOAD MASTER: the drum track. LOAD SLAVE: bass, vocals, organ ... Files can also be dropped here.", ff, 12, FontStyleRegular, kTextDim, L, kRowY + 90.0f, R - L, StringAlignmentCenter);
    if (n > kRows) { Crisp k(g); const float h = kRows * kRowH; fillPx(g, Color(255, 90, 96, 104), R - 3.0f, kRowY + std::floor(h * ed->rowTop / n), 3.0f, std::floor(h * kRows / n)); }
    framePx(g, L, kRowY, R - L, kRows * kRowH);
}

int dotState(const Core* p) { const float pk = p->outPeak.load(); return pk > 1.0f ? 2 : (pk > 0.0005f ? 1 : 0); }
bool buttonOn(const Editor* ed, int a)
{
    Core* p = ed->plugin;
    switch (a) {
    case kActPlay: return p->playing.load() || ed->wantPlay; case kActOrig: return !switchOn(pv(ed, kParamSynced)); case kActSync: return switchOn(pv(ed, kParamSynced)); case kActClick: return switchOn(pv(ed, kParamClick));
    case kActAverage: return p->grid.valid() && std::fabs(p->settings().bpm - stats(p->grid).avg) < 0.006; case kActApply: return p->busy.load() || p->exportWanted; default: return false;
    }
}
double playView(Editor* ed);
uint64_t signature(Editor* ed)
{
    uint64_t h = 1469598103934665603ull; auto mix = [&](uint64_t v) { h = (h ^ v) * 1099511628211ull; h ^= h >> 31; }; auto mf = [&](double d) { uint64_t u; std::memcpy(&u, &d, 8); mix(u); }; Core* p = ed->plugin;
    for (int i = 0; i < kNumParams; ++i) mf(pv(ed, i)); mix(p->revision); mix((uint64_t)dotState(p)); mix(p->busy.load()); mix((uint64_t)(p->progress.load() * 300)); mix(p->playing.load()); mix(ed->wantPlay); mix(ed->dragPlay); if (!p->playing.load() || ed->dragPlay) mf(playView(ed)); mf(ed->from); mf(ed->perPx); mix((uint64_t)(ed->selBeat + 5)); mix((uint64_t)(ed->selTempo + 5)); mix((uint64_t)(ed->hovTempo + 5)); mix(ed->hovLine); mf(p->loop.a); mf(p->loop.b); mix(p->loop.on); mix((uint64_t)ed->dragLoop); mix((uint64_t)(ed->selHit + 5)); mix((uint64_t)(ed->hovHit + 5)); mix((uint64_t)(ed->dragHit + 5)); mix((uint64_t)(ed->dragTempo + 5)); mix(p->suggestions.size()); mix((uint64_t)ed->tipId); mix((uint64_t)ed->rowTop); for (const Track& t : p->tracks) mix((uint64_t)(p->trackProgress(t.id) * 50 + 60)); mix(p->exportWanted); mix(ed->showBack); mf(ed->scroll);
    return h;
}

float playX(Editor* ed) { if (ed->mapLen <= 1) return -1; const float x = std::floor(viewX(ed, playView(ed))); return x >= kX0 && x < kX1 ? x : -1; }

void paintFrame(Editor* ed, int width, int height)
{
    Core* p = ed->plugin; Lock lk(p->lock);
    if (!ed->frame || (int)ed->frame->GetWidth() != width || (int)ed->frame->GetHeight() != height) ed->frame.reset(new Bitmap(width, height, PixelFormat32bppPARGB));
    Graphics g(ed->frame.get()); g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetTextRenderingHint(embeddedFamily() ? (TextRenderingHint)g_textHint : TextRenderingHintAntiAliasGridFit);
    FontFamily segoe(L"Segoe UI"), arial(L"Arial"); const FontFamily* fam = embeddedFamily(); const FontFamily& ff = fam ? *fam : (segoe.IsAvailable() ? segoe : arial);
    LinearGradientBrush bg(Point(0, 0), Point(0, height), kBgTop, kBgBottom); g.FillRectangle(&bg, 0, 0, width, height);
    Pen hair(Color(10, 255, 255, 255), 1.0f); for (int y = 0; y < height; y += 3) g.DrawLine(&hair, 0, y, width, y);
    layout(ed);
    {
        Font lf(g_logoFam ? g_logoFam : &ff, 38, g_logoFam ? FontStyleRegular : FontStyleBoldItalic, UnitPixel); const StringFormat* typo = StringFormat::GenericTypographic(); RectF a, b;
        g.MeasureString(L"True", -1, &lf, PointF(0, 0), typo, &a); g.MeasureString(L"Sync", -1, &lf, PointF(0, 0), typo, &b); SolidBrush w(kText), cy(kCyan);
        g.DrawString(L"True", -1, &lf, PointF(21.0f, 7.0f), typo, &w); g.DrawString(L"Sync", -1, &lf, PointF(21.0f + a.Width, 7.0f), typo, &cy); ed->logoRight = 27.0f + a.Width + b.Width;
    }
    drawText(g, L"Tempo Correction", ff, 15, FontStyleItalic, kText, 21, 53, 320, StringAlignmentNear);
    drawText(g, L"TrueSync v1.5", ff, 13, FontStyleRegular, kText, kW - 345.0f, 16, 300, StringAlignmentFar);
    { const int ds = dotState(p); SolidBrush dot(ds == 2 ? Color(255, 235, 60, 50) : (ds == 1 ? kCyan : Color(255, 50, 54, 58))); g.FillEllipse(&dot, kW - 34.0f, 18.0f, 12.0f, 12.0f); }
    if (ed->showBack) paintBack(ed, g, ff);
    else {
        drawNameBox(g, ff, kPR, 45.0f, 194.0f, utf8w(p->gridName), p->grid.valid() ? kCyan : kTextDim);
        paintGrid(ed, g, ff); paintTiming(ed, g, ff); paintTracks(ed, g, ff);
        for (const Button& b : ed->buttons) { const bool arrow = b.label[1] == 0; drawButtonRect(g, ff, b.r, b.label, buttonOn(ed, b.act), kCyan, arrow ? 13.0f : 10.0f); if (b.act == kActDrums) drawText(g, b.label, ff, 10, FontStyleBold, kOrange, b.r.x, b.r.y + (b.r.h - 13.5f) / 2.0f, b.r.w, StringAlignmentCenter); }
        for (const Button& b : ed->buttons) if (b.act == kActBegin || b.act == kActLast) {      // streck med pil, och pil tillbaka
            SolidBrush ic(kTextDim); const float x = b.r.x + 9.0f, y = b.r.y + 6.0f;
            if (b.act == kActBegin) { { Crisp k(g); fillPx(g, kTextDim, x, y, 2, 12); } const PointF t[3] = { PointF(x + 14, y), PointF(x + 14, y + 12), PointF(x + 4, y + 6) }; g.FillPolygon(&ic, t, 3); }
            else { Pen q(kTextDim, 2.0f); g.DrawLine(&q, x + 4, y + 3.0f, x + 9, y + 3.0f); g.DrawArc(&q, x + 5, y + 3.0f, 8.0f, 8.0f, -90, 180); g.DrawLine(&q, x + 1, y + 11.0f, x + 9, y + 11.0f); const PointF t[3] = { PointF(x + 5.5f, y - 1.5f), PointF(x + 5.5f, y + 7.5f), PointF(x - 0.5f, y + 3.0f) }; g.FillPolygon(&ic, t, 3); }
        }
        for (const Knob& k : ed->knobs) drawKnobWithText(g, ff, k, pv(ed, k.param), false);
    }
    drawTip(ed, g, ff);
}
void paint(Editor* ed, HDC hdc, int width, int height)
{
    if (width <= 0 || height <= 0) return;
    const uint64_t s = signature(ed); if (!ed->frame || s != ed->sig || g_rendering) { paintFrame(ed, width, height); ed->sig = signature(ed); }
    Bitmap tmp(width, (INT)kDH, PixelFormat32bppPARGB); const float px = ed->showBack ? -1 : playX(ed); Graphics screen(hdc);
    if (px < 0) { screen.DrawImage(ed->frame.get(), 0, 0, width, height); return; }
    { Graphics t(&tmp); t.DrawImage(ed->frame.get(), RectF(0, 0, (float)width, kDH), 0, kDY, (float)width, kDH, UnitPixel); SolidBrush w(Color(255, 255, 255, 255)); t.FillRectangle(&w, px, 1.0f, 1.0f, kDH - 2); t.SetSmoothingMode(SmoothingModeAntiAlias); const PointF h[5] = { PointF(px - 5.5f, 1.0f), PointF(px + 6.5f, 1.0f), PointF(px + 6.5f, 8.0f), PointF(px + 0.5f, 15.0f), PointF(px - 5.5f, 8.0f) }; t.FillPolygon(&w, h, 5); }
    screen.DrawImage(ed->frame.get(), RectF(0, 0, (float)width, kDY), 0, 0, (float)width, kDY, UnitPixel);
    screen.DrawImage(&tmp, RectF(0, kDY, (float)width, kDH), 0, 0, (float)width, kDH, UnitPixel);
    screen.DrawImage(ed->frame.get(), RectF(0, kDY + kDH, (float)width, height - kDY - kDH), 0, kDY + kDH, (float)width, height - kDY - kDH, UnitPixel);
}

void hoverTempo(Editor* ed, int x, int y)
{
    int k = -1; bool ln = false; if (!ed->showBack && y >= kWY && y < kDY + kDH && x >= kX0 && x < kX1) { Lock lk(ed->plugin->lock); if (!ed->plugin->grid.valid() || ed->map.empty() || !tempoAt(ed, x, y, k, ln)) { k = -1; ln = false; } }
    int fh = -1; if (k < 0 && !ln && !ed->showBack && x >= kX0 && x < kX1) { Lock lk(ed->plugin->lock); if (ed->plugin->grid.valid() && !ed->map.empty()) fh = fixedAt(ed, x, y); } if (fh != ed->hovHit) { ed->hovHit = fh; if (ed->hwnd) InvalidateRect(ed->hwnd, nullptr, FALSE); }
    if (k != ed->hovTempo || ln != ed->hovLine) { ed->hovTempo = k; ed->hovLine = ln; if (ed->hwnd) InvalidateRect(ed->hwnd, nullptr, FALSE); }
}
int tipAt(Editor* ed, int x, int y)
{
    if (ed->overLogo(x, y)) return kTipLogo;
    if (x >= kW - 36 && x <= kW - 20 && y >= 16 && y <= 32) return kTipSignal;
    if (ed->showBack) { if (ed->btnBack.hit(x, y)) return kTipBack; if (ed->langEng.hit(x, y) || ed->langSwe.hit(x, y)) return kTipLang; if (ed->infoBox.hit(x, y)) return kTipInfoBox; return kTipNone; }
    const int b = buttonAt(ed, x, y); if (b >= 0) return ed->buttons[(size_t)b].tip;
    if (bpmBox().hit(x, y)) return kTipBpmType;
    const int k = knobAt(ed, x, y); if (k >= 0) return ed->knobs[(size_t)k].tip;
    if (y >= kDY && y < kDY + kDH && x >= kX0 && x < kX1) { if (y < kLY) return kTipPlayRow; if (y < kWY) return kTipLoop; Lock lk(ed->plugin->lock); const Core* p = ed->plugin; int k; bool ln; if (p->grid.valid() && !ed->map.empty()) { if (tempoAt(ed, x, y, k, ln)) return ln ? (lineBends(p, k) ? kTipTempoCurve : kTipTempoLine) : (k ? kTipTempoPoint : kTipTempoFirst); if (tagAt(ed, x, y)) return kTipTagType; if (fixedAt(ed, x, y) >= 0) return kTipHitLine; if (y >= kDY + kDH - 14 && beatPixels(ed) >= 14) return kTipHit; } }
    for (const auto& a : ed->areas) if (a.r.hit(x, y)) return a.tip;
    { Lock lk(ed->plugin->lock); int col = 0; if (rowAt(ed, x, y, col) >= 0) return col == kColLevel ? kTipLevel : col == kColMode ? kTipMode : (col == kColRemove ? kTipRemove : (col == kColSolo ? kTipSolo : (col == kColMute ? kTipMute : kTipRow))); }
    if (x >= kTX && y >= kBY) return kTipTracks;
    if (x >= kW - 160 && x <= kW - 45 && y >= 14 && y <= 34) return kTipVersion;
    return kTipNone;
}

// --- Handlingar ---
void redraw(Editor* ed) { if (ed->hwnd) InvalidateRect(ed->hwnd, nullptr, FALSE); }
void setParamUI(Editor* ed, int p, float v) { ed->plugin->setParamFromEditor(p, std::max(0.0f, std::min(1.0f, v))); redraw(ed); }
void setParamOnce(Editor* ed, int p, float v) { ed->plugin->hostBeginEdit(p); setParamUI(ed, p, v); ed->plugin->hostEndEdit(p); }
void warn(Editor* ed, const wchar_t* t) { MessageBoxW(ed->hwnd, t, L"TrueSync", MB_OK | MB_ICONWARNING); }
std::wstring rememberedFolder() { std::vector<unsigned char> d; return readFile(wutf8(settingsFolder()) + "\\folder.txt", d, 8192) ? utf8w(std::string(d.begin(), d.end())) : std::wstring(); }
void rememberFolder(const std::string& path) { const std::string f = folderOf(path); writeFile(wutf8(settingsFolder()) + "\\folder.txt", (const unsigned char*)f.data(), f.size()); }
std::vector<std::string> chooseFiles(Editor* ed, bool save, bool many, const wchar_t* filter, const std::wstring& dir, const wchar_t* title, const wchar_t* ext, const std::wstring& name)
{
    std::vector<wchar_t> file(65536, 0); for (size_t i = 0; i < name.size() && i < 4000; ++i) file[i] = name[i];
    OPENFILENAMEW o = {}; o.lStructSize = sizeof o; o.hwndOwner = ed->hwnd; o.lpstrFilter = filter; o.lpstrFile = file.data(); o.nMaxFile = (DWORD)file.size(); o.lpstrInitialDir = dir.empty() ? nullptr : dir.c_str(); o.lpstrTitle = title; o.lpstrDefExt = ext;
    o.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST) | (many ? OFN_ALLOWMULTISELECT | OFN_EXPLORER : 0);
    std::vector<std::string> out; if (!(save ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o))) return out;
    const std::wstring first = file.data(); const wchar_t* q = file.data() + first.size() + 1; if (!many || !*q) { out.push_back(wutf8(first)); return out; }
    for (; *q; q += wcslen(q) + 1) out.push_back(wutf8(first + (first.back() == L'\\' ? L"" : L"\\") + q));
    return out;
}
const wchar_t* const kAudioFilter = L"WAV and AIFF\0*.wav;*.aif;*.aiff;*.aifc\0All files (*.*)\0*.*\0";
const wchar_t* const kGridFilter = L"TrueSync grid (*.grid)\0*.grid\0";
void resetView(Editor* ed) { ed->perPx = 0; ed->from = 0; ed->selBeat = ed->selTempo = ed->selHit = -1; }
void zoomBars(Editor* ed, int bars)
{
    Lock lk(ed->plugin->lock); updateView(ed); if (!bars) { ed->perPx = 0; ed->from = 0; updateView(ed); return; }
    const double bpm = ed->synced || !ed->plugin->grid.valid() ? ed->plugin->settings().bpm : stats(ed->plugin->grid).avg; const double pp = bars * barOf(pv(ed, kParamBar)) * 60 / bpm * kRate / kVW;
    const double w = pp * kVW, q = playView(ed); const bool seen = q >= ed->from && q <= ed->from + ed->perPx * kVW; const double c = ed->from + ed->perPx * kVW * 0.5;
    ed->perPx = pp; ed->from = c - w * 0.5; if (seen && (q < ed->from || q > ed->from + w)) ed->from = q - w * 0.2;      // mitt i det som syns, men PLAY-strecket får vara kvar
}
void showPlay(Editor* ed) { const double q = playView(ed), w = ed->perPx * kVW; if (q < ed->from || q > ed->from + w * 0.98) ed->from = q - w * 0.05; }
// Play: läget i det som visas, oavsett om originalet eller det rättade är laddat
double playView(Editor* ed) { if (ed->dragPlay) return ed->dragPlayAt; const double q = ed->plugin->playSrc(); return clampd(ed->synced && !ed->map.empty() ? mapSrcToDst(ed->map, q) : q, 0.0, ed->mapLen); }
void seekView(Editor* ed, double v) { v = clampd(v, 0, ed->mapLen); ed->plugin->seekSrc(ed->synced && !ed->map.empty() ? mapDstToSrc(ed->map, v) : v); }
// Raden med taktnumren: play snäpper på taktslagen (6 px), ALT = fritt
double playSnap(Editor* ed, int x) { const double v = clampd(viewAt(ed, x), 0, ed->mapLen); if (GetKeyState(VK_MENU) < 0) return v; double bd = 6.5, bv = v; const std::vector<Beat>& b = ed->plugin->grid.beats; const bool dense = beatPixels(ed) < 14; for (int i = 0; i < (int)b.size(); ++i) { if (dense && phaseOf(ed->plugin, i)) continue; const double q = toView(ed, b[(size_t)i].src), d = std::fabs(viewX(ed, q) - x); if (q >= 0 && d < bd) { bd = d; bv = q; } } return bv; }
void goTo(Editor* ed, double src) { Lock lk(ed->plugin->lock); updateView(ed); ed->plugin->seekSrc(src); showPlay(ed); }      // Beginning och Last start
int beatAt(Editor* ed, int x, double tolPx) { if (beatPixels(ed) < 12) return -1;   // för tätt för att välja: klicket flyttar play
    const std::vector<Beat>& b = ed->plugin->grid.beats; int bi = -1; double bd = tolPx; for (int i = 0; i < (int)b.size(); ++i) { const double d = std::fabs(viewX(ed, toView(ed, b[(size_t)i].src)) - x); if (d <= bd) { bd = d; bi = i; } } return bi; }
int hitAt(Editor* ed, int x, int y)
{
    if (y < kDY + kDH - 14 || beatPixels(ed) < 14) return -1; const Grid& g = ed->plugin->grid; int bi = -1; double bd = 6; for (int i = 0; i < (int)g.hits.size(); ++i) { int b; double f, q, ms; const double d = std::fabs(viewX(ed, toView(ed, g.hits[(size_t)i].src)) - x); if (d <= bd && offGrid(g, g.hits[(size_t)i], b, f, q, ms)) { bd = d; bi = i; } } return bi;
}
bool isDrumName(const std::string& p) { std::string s = stemOf(p); for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c + 32); return s.find("drum") != std::string::npos || s.find("trum") != std::string::npos; }
void loadDrumFile(Editor* ed, const std::string& f) { ed->wantPlay = false; ed->plugin->playing.store(false); rememberFolder(f); if (ed->plugin->loadDrums(f)) resetView(ed); redraw(ed); }

void pressButton(Editor* ed, int a)
{
    Core* p = ed->plugin; const bool busy = p->busy.load(); const int sel = ed->selBeat;
    const bool edit = !busy || (a != kActOne && a != kActDouble && a != kActHalf && a != kActShift && a != kActUndo && a != kActRedo && a != kActReset && a != kActFind && a != kActSave && a != kActLoad && a != kActDrums); if (!edit) return;
    switch (a) {
    case kActSave: { if (!p->grid.valid()) break; const auto f = chooseFiles(ed, true, false, kGridFilter, rememberedFolder(), L"Save grid", L"grid", utf8w(p->gridName)); if (!f.empty() && !p->saveGridFile(f[0])) warn(ed, L"The grid could not be saved."); break; }
    case kActLoad: { const auto f = chooseFiles(ed, false, false, kGridFilter, rememberedFolder(), L"Load grid", L"grid", L""); if (!f.empty()) { if (!p->loadGridFile(f[0])) warn(ed, L"This file is not a TrueSync grid."); else resetView(ed); } break; }
    case kActBegin: case kActLast: goTo(ed, a == kActBegin ? 0 : p->lastStart); if (!p->playing.load() && !p->tracks.empty()) { ed->wantPlay = true; ed->keepStart = a == kActBegin; } break;
    case kActPlay: if (!p->playing.load() && !p->tracks.empty()) { ed->wantPlay = true; ed->keepStart = false; } break; case kActStop: p->playing.store(false); ed->wantPlay = false; break;
    case kActOrig: setParamOnce(ed, kParamSynced, 0); break; case kActSync: setParamOnce(ed, kParamSynced, 1); break; case kActClick: setParamOnce(ed, kParamClick, switchOn(pv(ed, kParamClick)) ? 0.0f : 1.0f); break;
    case kActSong: zoomBars(ed, 0); break; case kAct8: zoomBars(ed, 8); break; case kAct2: zoomBars(ed, 2); break;
    case kActOne: if (sel >= 0) p->setOne(sel); break;
    case kActDouble: case kActHalf: case kActShift: p->reshape(a == kActDouble ? Core::kOpDouble : (a == kActHalf ? Core::kOpHalf : Core::kOpShift)); ed->selBeat = ed->selTempo = ed->selHit = -1; break;
    case kActFind: if (p->reanalyze()) ed->selBeat = ed->selTempo = ed->selHit = -1; break; case kActUndo: p->undoEdit(); ed->selBeat = ed->selTempo = ed->selHit = -1; break; case kActRedo: p->redoEdit(); ed->selBeat = ed->selTempo = ed->selHit = -1; break; case kActReset: p->resetHits(); ed->selHit = -1; break;
    case kActAverage: if (p->grid.valid()) setParamOnce(ed, kParamBpm, bpmNorm(stats(p->grid).avg)); break;
    case kActBarDn: setParamOnce(ed, kParamBar, barNorm(barOf(pv(ed, kParamBar)) - 1)); break; case kActBarUp: setParamOnce(ed, kParamBar, barNorm(barOf(pv(ed, kParamBar)) + 1)); break;
    case kActDrums: { const auto f = chooseFiles(ed, false, false, kAudioFilter, rememberedFolder(), L"Load the master track (drums)", nullptr, L""); if (!f.empty()) loadDrumFile(ed, f[0]); break; }
    case kActTracks: { const auto f = chooseFiles(ed, false, true, kAudioFilter, rememberedFolder(), L"Load slave tracks", nullptr, L""); if (!f.empty()) { rememberFolder(f[0]); p->addTracks(f); } break; }
    case kActApply: if (busy) p->cancel.store(true); else if (p->exportWanted) { p->exportWanted = false; p->say("Export cancelled."); } else p->exportAll(); break;
    case kActFolder: if (!p->outFolder.empty() && fileExists(p->outFolder)) ShellExecuteW(nullptr, L"open", utf8w(p->outFolder).c_str(), nullptr, nullptr, SW_SHOWNORMAL); else p->say("Nothing has been exported yet."); break;
    default: break;
    }
    redraw(ed);
}
void dropFiles(Editor* ed, const std::vector<std::string>& in, int x, int y)
{
    std::vector<std::string> f; for (const std::string& s : in) { const size_t d = s.find_last_of('.'); std::string e = d == std::string::npos ? "" : s.substr(d); for (char& c : e) if (c >= 'A' && c <= 'Z') c = (char)(c + 32); if (e == ".grid") { if (ed->plugin->loadGridFile(s)) resetView(ed); return; } if (e == ".wav" || e == ".aif" || e == ".aiff" || e == ".aifc") f.push_back(s); }
    if (f.empty()) return; const bool tracks = x >= kTX && y >= kBY; int di = -1; if (!tracks) di = 0; else if (!ed->plugin->grid.valid()) di = -1;
    if (ed->plugin->drumIndex < 0 && !ed->plugin->grid.valid()) for (size_t i = 0; i < f.size() && (di <= 0); ++i) if (isDrumName(f[i])) { di = (int)i; break; }
    std::vector<std::string> rest; for (int i = 0; i < (int)f.size(); ++i) if (i != di) rest.push_back(f[(size_t)i]);
    if (!rest.empty()) { rememberFolder(rest[0]); ed->plugin->addTracks(rest); } if (di >= 0) loadDrumFile(ed, f[(size_t)di]); redraw(ed);
}
void dragValue(Editor* ed, int my, bool fine)
{
    const int prm = ed->knobs[(size_t)ed->dragKnob].param; const int d = ed->dragStartY - my;
    if (prm == kParamBpm) { const double b = fine ? ed->dragStartValue + d * 0.01 : std::floor(ed->dragStartValue + d * 0.25 + 0.5); setParamUI(ed, prm, bpmNorm(d ? b : ed->dragStartValue)); }
    else setParamUI(ed, prm, (float)(ed->dragStartValue + d / (fine ? 1000.0 : 250.0)));
}
void tick(Editor* ed)
{
    Core* p = ed->plugin; double nb = 0; { Lock lk(p->lock); nb = p->newBpm; p->newBpm = 0; p->updateSuggestions(); const int nh = (int)p->grid.hits.size(); if (ed->selHit >= nh || (ed->selHit >= 0 && !p->grid.hits[(size_t)ed->selHit].fix)) ed->selHit = -1; if (ed->hovHit >= nh) ed->hovHit = -1; if (ed->selTempo >= (int)p->grid.tempo.size()) ed->selTempo = -1; if (ed->hovTempo >= (int)p->grid.tempo.size()) { ed->hovTempo = -1; ed->hovLine = false; } }
    if (nb > 0) { setParamOnce(ed, kParamBpm, bpmNorm(nb)); }
    if (p->notifyHost.exchange(false)) { p->hostStateChanged(); resetView(ed); }
    p->reloadDrums();
    const bool hold = ed->dragKnob >= 0 || ed->dragBeat >= 0 || ed->dragTempo >= 0 || ed->dragLoop || ed->dragHit >= 0;      // räkna om när musen släpps
    p->pumpSync(hold); if (!hold) p->updatePlay();
    if (ed->wantPlay && p->canPlay()) { ed->wantPlay = false; if (ed->keepStart) p->playing.store(true); else p->startPlay(); ed->keepStart = false; }      // Beginning ändrar inte Last start
    // Vyn följer PLAY-strecket bara om det syns i den vy man själv har valt
    if (!ed->showBack && ed->perPx > 0) {
        Lock lk(p->lock); const double q = playView(ed), w = ed->perPx * kVW; const bool seen = q >= ed->from && q <= ed->from + w, moved = ed->from != ed->seenFrom || ed->perPx != ed->seenPx, hand = ed->dragBeat >= 0 || ed->pan || ed->panOver || ed->dragTempo >= 0 || ed->dragPlay || ed->dragLoop || ed->dragHit >= 0;
        if (seen) ed->follow = true; else if (moved || hand || !p->playing.load()) ed->follow = false; else if (ed->follow) { ed->from = q - w * 0.05; updateView(ed); }
        ed->seenFrom = ed->from; ed->seenPx = ed->perPx;
    }
}

// Skriv in ett BPM i en ruta. Egen meddelandeslinga, så att värdprogrammet inte tar tangenterna. Det gamla talet är markerat och ersätts när man skriver.
bool typeNumber(Editor* ed, const RectDef& b, double now, double lo, double hi, double& out)
{
    const HWND own = ed->hwnd; char t[32]; bpmText(now, t, sizeof t);
    HWND e = CreateWindowExW(0, L"EDIT", utf8w(t).c_str(), WS_CHILD | WS_VISIBLE | WS_BORDER | ES_CENTER | ES_AUTOHSCROLL, (int)b.x, (int)b.y, (int)b.w, (int)b.h, own, (HMENU)77, g_instance, nullptr); if (!e) return false;
    HFONT f = CreateFontW(-13, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); SendMessageW(e, WM_SETFONT, (WPARAM)f, TRUE); SendMessageW(e, EM_LIMITTEXT, 8, 0); SetFocus(e); SendMessageW(e, EM_SETSEL, 0, -1);
    bool done = false, use = true, down = false; wchar_t w[32] = {}; MSG m; const DWORD t0 = GetTickCount();
    while (!done && IsWindow(e) && GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (m.message == WM_KEYDOWN && (m.wParam == VK_RETURN || m.wParam == VK_ESCAPE || m.wParam == VK_TAB)) { use = m.wParam != VK_ESCAPE; done = true; break; }
        const bool press = m.message == WM_LBUTTONDOWN || m.message == WM_LBUTTONDBLCLK;
        if (m.hwnd == e && (press || (m.message == WM_LBUTTONUP && !down))) { if (!press || GetTickCount() - t0 < GetDoubleClickTime()) continue; down = true; }      // resten av ett dubbelklick får inte ta bort markeringen
        if ((press || m.message == WM_RBUTTONDOWN || m.message == WM_NCLBUTTONDOWN) && m.hwnd != e) { GetWindowTextW(e, w, 32); done = true; DestroyWindow(e); e = nullptr; }
        TranslateMessage(&m); DispatchMessageW(&m); if (e && IsWindow(e) && GetFocus() != e) done = true;
    }
    if (m.message == WM_QUIT) { PostQuitMessage((int)m.wParam); use = false; }
    if (e && IsWindow(e)) { GetWindowTextW(e, w, 32); DestroyWindow(e); } DeleteObject(f);
    if (!IsWindow(own) || !GetWindowLongPtrW(own, GWLP_USERDATA)) return false;       // fönstret stängdes under tiden
    SetFocus(own); redraw(ed); if (!use) return false;
    for (wchar_t* c = w; *c; ++c) if (*c == L',') *c = L'.'; wchar_t* z = w; out = std::floor(std::wcstod(w, &z) * 100 + 0.5) / 100; while (*z == L' ') ++z;
    if (z != w && !*z && out >= lo && out <= hi) return true;
    char q[96], a[24], y[24]; bpmText(lo, a, sizeof a); bpmText(hi, y, sizeof y); std::snprintf(q, sizeof q, "Type a BPM from %s to %s, for example 138.50.", a, y); ed->plugin->say(q); return false;
}
void typeBpm(Editor* ed, const RectDef& b) { double v = 0; if (typeNumber(ed, b, bpmOf(pv(ed, kParamBpm)), kBpmMin, kBpmMax, v)) setParamOnce(ed, kParamBpm, bpmNorm(v)); }
void typePoint(Editor* ed, const RectDef& b, int k, double now, double at)
{
    Core* p = ed->plugin; double v = 0; if (!typeNumber(ed, b, now, p->limitTempo(0), p->limitTempo(1e6), v)) return;
    Lock lk(p->lock); if (!p->tempoFree(k) || p->grid.tempo[(size_t)k].at != at || p->busy.load() || std::fabs(v - now) < 0.001) return; p->remember(); p->setTempoBpm(k, v); redraw(ed);
}

// Ctrl+Z och Ctrl+Y: tas här innan värdprogrammet hinner använda dem själv, men bara när TrueSyncs eget fönster har tangentbordet
const UINT kMsgKey = WM_APP + 7;
int keyAction(WPARAM k) { if (GetKeyState(VK_CONTROL) >= 0 || GetKeyState(VK_MENU) < 0) return 0; if (k == 'Y') return kActRedo; return k == 'Z' ? (GetKeyState(VK_SHIFT) < 0 ? kActRedo : kActUndo) : 0; }
LRESULT CALLBACK keyHook(int code, WPARAM w, LPARAM l)
{
    MSG* m = reinterpret_cast<MSG*>(l);
    if (code == HC_ACTION && w == PM_REMOVE && m && m->message == WM_KEYDOWN && m->hwnd) { wchar_t c[32] = {}; if (GetClassNameW(m->hwnd, c, 32) && !wcscmp(c, kWindowClass)) if (const int a = keyAction(m->wParam)) { PostMessageW(m->hwnd, kMsgKey, 0, a); m->message = WM_NULL; } }
    return CallNextHookEx(nullptr, code, w, l);
}

LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    Editor* ed = reinterpret_cast<Editor*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE:
        ed = static_cast<Editor*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)ed); ed->hwnd = hwnd; SetTimer(hwnd, 1, 30, nullptr); DragAcceptFiles(hwnd, TRUE); ed->hook = SetWindowsHookExW(WH_GETMESSAGE, keyHook, nullptr, GetCurrentThreadId()); return 0;
    case WM_TIMER:
        if (ed) { tick(ed); if (signature(ed) != ed->sig) redraw(ed); else if (ed->plugin->playing.load() && !ed->showBack) { RECT r = { (LONG)kX0, (LONG)kDY, (LONG)kX1, (LONG)(kDY + kDH) }; InvalidateRect(hwnd, &r, FALSE); } }
        return 0;
    case WM_DROPFILES:
        if (ed) { HDROP h = (HDROP)wParam; POINT pt = { 0, 0 }; DragQueryPoint(h, &pt); std::vector<std::string> f; const UINT n = DragQueryFileW(h, 0xFFFFFFFF, nullptr, 0); for (UINT i = 0; i < n && i < 64; ++i) { std::wstring w(DragQueryFileW(h, i, nullptr, 0) + 1, 0); DragQueryFileW(h, i, &w[0], (UINT)w.size()); w.resize(wcslen(w.c_str())); f.push_back(wutf8(w)); } DragFinish(h); dropFiles(ed, f, pt.x, pt.y); }
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_CTLCOLOREDIT: SetTextColor((HDC)wParam, RGB(0, 220, 255)); SetBkColor((HDC)wParam, RGB(8, 9, 10)); return (LRESULT)GetStockObject(BLACK_BRUSH);
    case WM_PAINT: { PAINTSTRUCT ps; HDC hdc = BeginPaint(hwnd, &ps); if (ed) { RECT rc; GetClientRect(hwnd, &rc); paint(ed, hdc, rc.right - rc.left, rc.bottom - rc.top); } EndPaint(hwnd, &ps); return 0; }
    case WM_SETCURSOR:
        if (ed && LOWORD(lParam) == HTCLIENT) {
            POINT pt; GetCursorPos(&pt); ScreenToClient(hwnd, &pt); LPCTSTR cur = nullptr; const RectDef wave = { kX0, kDY, kVW - 1, kDH - 1 }; int col = 0;
            if (ed->overLogo(pt.x, pt.y) || (ed->showBack && (ed->btnBack.hit(pt.x, pt.y) || ed->langEng.hit(pt.x, pt.y) || ed->langSwe.hit(pt.x, pt.y) || ed->infoBox.hit(pt.x, pt.y)))) cur = IDC_HAND;
            else if (ed->showBack) break;
            else if (ed->dragKnob >= 0) cur = IDC_SIZENS; else if (ed->dragPlay || (wave.hit(pt.x, pt.y) && pt.y < kLY)) cur = IDC_HAND; else if (ed->dragLoop) cur = ed->dragLoop == 4 ? IDC_HAND : IDC_SIZEWE; else if (ed->dragBeat >= 0 || ed->dragHit >= 0) cur = IDC_SIZEWE; else if (ed->dragTempo >= 0) cur = ed->dragLine ? IDC_SIZENS : (ed->dragTempo ? IDC_SIZEALL : IDC_SIZEWE);
            else if (buttonAt(ed, pt.x, pt.y) >= 0) cur = IDC_HAND;
            else if (wave.hit(pt.x, pt.y)) { Lock lk(ed->plugin->lock); if (ed->plugin->grid.valid() && !ed->map.empty()) { int tk; bool ln; if (pt.y < kWY) { const int l = loopAt(ed, pt.x); cur = l == 2 || l == 3 ? IDC_SIZEWE : IDC_HAND; } else if (tempoAt(ed, pt.x, pt.y, tk, ln)) cur = ln ? (lineBends(ed->plugin, tk) || lineMoves(ed->plugin, tk) ? IDC_SIZENS : IDC_HAND) : (tk ? IDC_SIZEALL : IDC_SIZEWE); else if (tagAt(ed, pt.x, pt.y)) cur = IDC_IBEAM; else if (fixedAt(ed, pt.x, pt.y) >= 0) cur = IDC_SIZEWE; else if (hitAt(ed, pt.x, pt.y) >= 0) cur = IDC_HAND; else if (!ed->synced && beatAt(ed, pt.x, 5) >= 0) cur = IDC_SIZEWE; } }
            else if (bpmBox().hit(pt.x, pt.y)) cur = IDC_IBEAM;
            else if (knobAt(ed, pt.x, pt.y) >= 0) cur = IDC_SIZENS;
            else { Lock lk(ed->plugin->lock); if (rowAt(ed, pt.x, pt.y, col) >= 0 && col != kColRow) cur = IDC_HAND; }
            if (cur) { SetCursor(LoadCursor(nullptr, cur)); return TRUE; }
        }
        break;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        if (!ed) return 0;
        const int x = (short)LOWORD(lParam), y = (short)HIWORD(lParam); const bool dbl = msg == WM_LBUTTONDBLCLK; Core* p = ed->plugin; if (GetFocus() != hwnd && !GetDlgItem(hwnd, 77)) SetFocus(hwnd);
        if (ed->overLogo(x, y) || (ed->showBack && ed->btnBack.hit(x, y))) { ed->showBack = !ed->showBack; ed->scroll = 0.0f; redraw(ed); return 0; }
        if (ed->showBack) {
            if (ed->infoBox.hit(x, y)) setInfoOn(!infoOn());
            else if (ed->langEng.hit(x, y) || ed->langSwe.hit(x, y)) { setLanguage(ed->langSwe.hit(x, y) ? kLangSwe : kLangEng); ed->contentH = 0.0f; ed->scroll = 0.0f; }
            else if (x >= kThumbX - 6 && x <= kThumbX + kThumbW + 6 && y >= kManTop && y <= kManBottom && manualMaxScroll(ed) > 0.0f) {
                const float viewH = kManBottom - kManTop, ms = manualMaxScroll(ed), th = std::max(30.0f, viewH * viewH / ed->contentH), ty = kManTop + (viewH - th) * (ed->scroll / ms);
                if (y < ty) ed->scroll -= viewH * 0.9f; else if (y > ty + th) ed->scroll += viewH * 0.9f; else { ed->dragThumb = true; ed->dragThumbY = y; ed->dragScroll0 = ed->scroll; SetCapture(hwnd); }
            }
            ed->sig = 0; redraw(ed); return 0;
        }
        const int b = buttonAt(ed, x, y); if (b >= 0) { pressButton(ed, ed->buttons[(size_t)b].act); return 0; }
        const RectDef over = { kX0, kOY, kVW - 1, kOH - 1 }, wave = { kX0, kDY, kVW - 1, kDH - 1 };
        if (over.hit(x, y)) { ed->panOver = true; const double at = (x - kX0) / kVW * ed->mapLen; ed->from = at - ed->perPx * kVW * 0.5; seekView(ed, at); SetCapture(hwnd); redraw(ed); return 0; }
        if (wave.hit(x, y) && y >= kWY) {      // BPM-rutorna i vågformen (utan lås medan man skriver)
            int tag = 0, k = -1; bool ln = false; RectDef r = { 0, 0, 0, 0 }; double now = 0, at = 0; { Lock lk(p->lock); if (p->grid.valid() && !ed->map.empty() && !(tempoAt(ed, x, y, k, ln) && !ln)) tag = tagAt(ed, x, y); if (tag) { const TempoScale sc = tempoScale(ed); k = ed->selTempo; r = tag == 1 ? songTag(ed, sc) : pointTag(ed, sc, k); if (tag == 2) { now = p->tempoBpm(k); at = p->grid.tempo[(size_t)k].at; } } }
            if (tag) { if (dbl && !p->busy.load()) { if (tag == 1) typeBpm(ed, r); else typePoint(ed, r, k, now, at); } return 0; }
        }
        if (wave.hit(x, y)) {
            Lock lk(p->lock); if (!p->grid.valid() || ed->map.empty()) return 0; const bool busy = p->busy.load();
            if (y < kLY) { if (dbl) { seekView(ed, playSnap(ed, x)); if (p->playing.load()) p->startPlay(); else if (!p->tracks.empty()) ed->wantPlay = true; } else { ed->dragPlayAt = playSnap(ed, x); ed->dragPlay = true; SetCapture(hwnd); } redraw(ed); return 0; }
            if (y < kWY) {      // loopraden
                const int l = loopAt(ed, x); if (dbl) { if (l) p->setLoop(0, 0, false); redraw(ed); return 0; }
                ed->dragLoop = l ? l : 1; ed->dragX0 = x; ed->dragMoved = false; ed->dragLa = p->loop.a; ed->dragLb = p->loop.b; ed->dragLoopOn = p->loop.on; ed->dragL0 = beatAtX(ed, x); SetCapture(hwnd); return 0;
            }
            int tk = -1; bool ln = false; const bool onTempo = tempoAt(ed, x, y, tk, ln); ed->quiet = onTempo;
            if (onTempo && dbl) {      // punkt: ta bort. Linje: ny punkt där
                if (busy) return 0;
                if (!ln) { p->removeTempoPoint(tk); ed->selTempo = ed->hovTempo = -1; }
                else {
                    const std::vector<TempoPoint>& t = p->grid.tempo; const double lo = tk >= 0 ? t[(size_t)tk].at : p->firstAt() - 1, hi = tk + 1 < (int)t.size() ? t[(size_t)tk + 1].at : p->lastAt() + 1, want = beatAtX(ed, x); double at = want;
                    if (GetKeyState(VK_MENU) >= 0) { at = std::floor(want * 2 + 0.5) / 2; if (at <= lo) at += 0.5; if (at >= hi) at -= 0.5; if (at <= lo || at >= hi) { p->say("There is no room for another point here."); redraw(ed); return 0; } }      // aldrig ovanpå en annan punkt
                    const int nk = p->addTempoPoint(tk, at); if (nk >= 0) { selectTempo(ed, nk); ed->hovTempo = nk; ed->hovLine = false; }
                }
                redraw(ed); return 0;
            }
            if (onTempo && !ln) { selectTempo(ed, tk); redraw(ed); }
            if (onTempo && !busy && (!ln || lineBends(p, tk) || lineMoves(p, tk))) {
                ed->dragTempo = tk; ed->dragLine = ln; ed->dragBend = ln && lineBends(p, tk); ed->dragX0 = x; ed->dragY0 = y; ed->dragPpb = tempoScale(ed).ppb; ed->dragMoved = ed->dragV = ed->dragH = false; ed->dragBpm0 = p->tempoBpm(tk); ed->dragBpm1 = ln && p->tempoOk(tk + 1) ? p->tempoBpm(tk + 1) : 0; ed->dragAt0 = ln ? 0 : p->grid.tempo[(size_t)tk].at - beatAtX(ed, x);
                if (ed->dragBend) { const TempoPoint &a = p->grid.tempo[(size_t)tk], &z = p->grid.tempo[(size_t)tk + 1]; ed->dragU = clampd((beatAtX(ed, x) - a.at) / (z.at - a.at), 0.05, 0.95); ed->dragAt0 = p->lineBpm(tk, a.at + ed->dragU * (z.at - a.at)); }
                SetCapture(hwnd); redraw(ed); return 0;
            }
            // Småslagen: klick på triangeln rättar slaget, sedan kan linjen dras. Dubbelklick på linjen = som det spelades
            int h = fixedAt(ed, x, y); const bool foot = y >= kDY + kDH - 14 && beatPixels(ed) >= 14;
            if (dbl && h >= 0 && !(ed->fixedHit == h && GetTickCount() - ed->fixedAt < 2 * GetDoubleClickTime())) { if (!busy) { p->toggleHit(h); ed->selHit = ed->hovHit = -1; } redraw(ed); return 0; }
            ed->newFix = false; if (h < 0) { h = hitAt(ed, x, y); if (h >= 0 && !busy && !p->grid.hits[(size_t)h].fix) { p->toggleHit(h); ed->fixedHit = h; ed->fixedAt = GetTickCount(); ed->newFix = true; } }
            if (h >= 0) { if (p->grid.hits[(size_t)h].fix) { ed->selHit = ed->hovHit = h; ed->selBeat = ed->selTempo = -1; if (!busy) { ed->dragHit = h; ed->dragMoved = false; ed->panX = x; ed->dragHit0 = hitView(ed, h); SetCapture(hwnd); } } redraw(ed); return 0; }
            if (foot) {      // ett slag utan triangel
                if (dbl && !busy) { const int r = p->addHit(toSrc(ed, viewAt(ed, x)), 10 * (toSrc(ed, viewAt(ed, x + 1)) - toSrc(ed, viewAt(ed, x)))); p->say(r >= 0 ? "Triangle added. Click it to correct the hit." : (r == -1 ? "This hit already has a triangle." : "Only hits between the beats can have a triangle.")); redraw(ed); return 0; }
                ed->quiet = true;
            }
            const int bt = beatAt(ed, x, 5);
            if (bt >= 0 && !foot) { ed->selBeat = bt; ed->selTempo = ed->selHit = -1; if (!ed->synced && !busy && !dbl) { ed->dragBeat = bt; ed->dragMoved = false; ed->panX = x; ed->selSrc = p->grid.beats[(size_t)bt].src; SetCapture(hwnd); } redraw(ed); return 0; }
            ed->pan = true; ed->dragMoved = false; ed->panX = x; ed->panFrom = ed->from; SetCapture(hwnd); return 0;
        }
        if (bpmBox().hit(x, y)) { if (!dbl) typeBpm(ed, bpmBox()); return 0; }
        const int k = knobAt(ed, x, y);
        if (k >= 0) {
            const int prm = ed->knobs[(size_t)k].param; if (dbl) { double d = defaultParam(prm); if (prm == kParamBpm && p->grid.valid()) d = bpmNorm(std::floor(stats(p->grid).avg + 0.5)); setParamOnce(ed, prm, (float)d); return 0; }
            ed->dragKnob = k; ed->dragStartY = y; ed->dragStartValue = prm == kParamBpm ? bpmOf(pv(ed, prm)) : pv(ed, prm); p->hostBeginEdit(prm); SetCapture(hwnd); return 0;
        }
        int col = 0, row; { Lock lk(p->lock); row = rowAt(ed, x, y, col); }
        if (row >= 0) { if (col == kColRemove && row != p->drumIndex) p->removeTrack(row); else if (col == kColMode) p->cycleMode(row); else if (col == kColLevel) p->cycleLevel(row); else if (col == kColSolo) p->toggleSolo(row); else if (col == kColMute) p->toggleMute(row); redraw(ed); }
        return 0;
    }
    case WM_MOUSELEAVE:
        if (ed) { ed->tipId = kTipNone; ed->hovTempo = ed->hovHit = -1; ed->hovLine = false; ed->tracking = false; if (GetFocus() == hwnd && ed->prevFocus && IsWindow(ed->prevFocus)) SetFocus(ed->prevFocus); ed->prevFocus = nullptr; }
        return 0;
    case WM_MOUSEMOVE: {
        if (!ed) return 0;
        if (!ed->tracking && !GetDlgItem(hwnd, 77)) {   // Windows 7 skickar mushjulet till fönstret som har fokus: ta fokus medan musen är här
            HWND f = GetFocus(); if (f != hwnd) { ed->prevFocus = f; SetFocus(hwnd); }
            TRACKMOUSEEVENT t = {}; t.cbSize = sizeof t; t.dwFlags = TME_LEAVE; t.hwndTrack = hwnd; if (TrackMouseEvent(&t)) ed->tracking = true;
        }
        const int mx = (short)LOWORD(lParam), my = (short)HIWORD(lParam); const bool fine = (wParam & MK_SHIFT) != 0; Core* p = ed->plugin;
        if (ed->dragThumb) { const float viewH = kManBottom - kManTop, ms = manualMaxScroll(ed), th = std::max(30.0f, viewH * viewH / std::max(ed->contentH, 1.0f)); if (viewH - th > 1.0f) ed->scroll = ed->dragScroll0 + (my - ed->dragThumbY) * ms / (viewH - th); redraw(ed); return 0; }
        if (ed->panOver) { const double at = clampd((mx - kX0) / kVW, 0, 1) * ed->mapLen; ed->from = at - ed->perPx * kVW * 0.5; seekView(ed, at); redraw(ed); return 0; }
        if (ed->dragPlay) { Lock lk(p->lock); ed->dragPlayAt = playSnap(ed, mx); redraw(ed); return 0; }
        if (ed->pan) { if (std::abs(mx - ed->panX) > 3) ed->dragMoved = true; if (ed->dragMoved) ed->from = ed->panFrom - (mx - ed->panX) * ed->perPx; redraw(ed); return 0; }
        if (ed->dragLoop) {
            if (!ed->dragMoved && std::abs(mx - ed->dragX0) < 4) return 0; ed->dragMoved = true; Lock lk(p->lock); if (!p->grid.valid() || ed->map.empty()) return 0; const int bar = barOf(pv(ed, kParamBar)); double a = ed->dragLa, z = ed->dragLb;
            if (ed->dragLoop == 1) { a = barAtX(ed, std::min(mx, ed->dragX0), -1); z = barAtX(ed, std::max(mx, ed->dragX0), 1); if (z <= a) return 0; }
            else if (ed->dragLoop == 2) a = std::min(z - bar, barAtX(ed, mx, 0)); else if (ed->dragLoop == 3) z = std::max(a + bar, barAtX(ed, mx, 0));
            else { const double d = bar * clampd(std::floor((beatAtX(ed, mx) - ed->dragL0) / bar + 0.5), std::ceil((p->firstAt() - a) / bar), std::floor((p->lastAt() - z) / bar)); a += d; z += d; }
            p->setLoop(a, z, ed->dragLoop == 1 || ed->dragLoopOn); redraw(ed); return 0;
        }
        if (ed->dragTempo >= 0) {
            const int dx = mx - ed->dragX0, dy = my - ed->dragY0, tk = ed->dragTempo; Lock lk(p->lock); if (!p->tempoOk(tk)) return 0;
            if (std::abs(dy) > 3) ed->dragV = true; if (std::abs(dx) > 3 && !ed->dragLine) ed->dragH = true; if (!ed->dragV && !ed->dragH) return 0;
            if (!ed->dragLine && tk == 0) { if (std::abs(dy) > 12 && std::abs(dx) < 4) { const char* m = "The first point stays on the BPM. Add one more and drag that."; if (p->status != m) p->say(m); redraw(ed); } if (!ed->dragH) return 0; ed->dragV = false; }
            if (!ed->dragMoved) { p->remember(); ed->dragMoved = true; }
            const double base = p->settings().bpm, dv = -dy / ed->dragPpb * (fine ? 0.1 : 1.0); auto snap = [&](double b) { return fine ? b : (std::fabs(b - base) < 0.11 ? base : std::floor(b * 5 + 0.5) / 5); };
            if (ed->dragBend) {      // linjen följer musen. Nästan rak = rak
                const double v0 = p->tempoBpm(tk), v1 = p->tempoBpm(tk + 1); if (std::fabs(v1 - v0) < 1e-6) return 0; double c = curveThrough(ed->dragU, (ed->dragAt0 + dv - v0) / (v1 - v0)); if (!fine && std::fabs(curveShape(ed->dragU, c) - ed->dragU) * std::fabs(v1 - v0) * ed->dragPpb < 6) c = 0; p->setTempoCurve(tk, c);
            }
            else if (ed->dragLine) { const bool a = p->tempoFree(tk), z = p->tempoFree(tk + 1); const double r0 = a ? ed->dragBpm0 : ed->dragBpm1, mv = snap(r0 + dv) - r0; if (a) p->setTempoBpm(tk, ed->dragBpm0 + mv); if (z) p->setTempoBpm(tk + 1, ed->dragBpm1 + mv); }
            else { if (ed->dragV) p->setTempoBpm(tk, snap(ed->dragBpm0 + dv)); if (ed->dragH) { double at = beatAtX(ed, mx) + ed->dragAt0; if (GetKeyState(VK_MENU) >= 0) at = std::floor(at * 2 + 0.5) / 2; p->moveTempoPoint(tk, at); } }
            redraw(ed); return 0;
        }
        if (ed->dragHit >= 0) {
            // Klick och drag i ett svep är ett enda steg för UNDO
            if (!ed->dragMoved && std::abs(mx - ed->panX) < 3) return 0; Lock lk(p->lock); const int h = ed->dragHit; if (h >= (int)p->grid.hits.size()) return 0; if (!ed->dragMoved) { if (!ed->newFix) p->remember(); ed->dragMoved = true; }
            const Hit& H = p->grid.hits[(size_t)h]; double v = ed->dragHit0 + (mx - ed->panX) * ed->perPx * (fine ? 0.1 : 1.0), to = hitSrcAt(ed, h, v); int b; double f, q, ms; bool exact = false;
            if (!fine && GetKeyState(VK_MENU) >= 0 && offGrid(p->grid, H, b, f, q, ms)) { const double s0 = p->grid.beats[(size_t)b].src, len = p->grid.beats[(size_t)b + 1].src - s0; for (int k = 1; k < 4; ++k) { const double t = s0 + len * k / 4; if (std::fabs(t - to) < 6 * ed->perPx) { to = t; exact = std::fabs(k / 4.0 - q) < 0.01; } } }
            p->moveHit(h, to, exact); redraw(ed); return 0;
        }
        if (ed->dragBeat >= 0) {
            if (!ed->dragMoved && std::abs(mx - ed->panX) < 3) return 0;
            Lock lk(p->lock); if (!ed->dragMoved) { p->remember(); ed->dragMoved = true; }
            double s = ed->selSrc + (mx - ed->panX) * ed->perPx * (fine ? 0.1 : 1.0); if (!fine && GetKeyState(VK_MENU) >= 0) { const int nh = p->hitNear(s, 7 * ed->perPx); if (nh >= 0) s = p->grid.hits[(size_t)nh].src; }
            if (p->moveBeat(ed->dragBeat, s)) { const int nb = p->beatNear(s, 0.4 * kRate); if (nb >= 0) ed->dragBeat = ed->selBeat = nb; } redraw(ed); return 0;
        }
        if (ed->dragKnob >= 0) { dragValue(ed, my, fine); return 0; }
        hoverTempo(ed, mx, my); const int t = tipAt(ed, mx, my); if (t != ed->tipId) { ed->tipId = t; redraw(ed); }
        return 0;
    }
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
        if (ed) {
            if (ed->dragPlay) { const double at = ed->dragPlayAt; ed->dragPlay = false; seekView(ed, at); if (msg == WM_LBUTTONUP) ReleaseCapture(); }
            const bool any = ed->dragThumb || ed->dragKnob >= 0 || ed->dragBeat >= 0 || ed->dragTempo >= 0 || ed->pan || ed->panOver || ed->dragLoop || ed->dragHit >= 0;
            if (ed->dragLoop && !ed->dragMoved && msg == WM_LBUTTONUP) { Lock lk(ed->plugin->lock); const Core::Loop l = ed->plugin->loop; if (ed->dragLoop > 1) ed->plugin->setLoop(l.a, l.b, !l.on); }      // klick: av eller på
            if (ed->dragHit >= 0 && ed->dragMoved) ed->fixedHit = -1;
            if (ed->dragKnob >= 0) ed->plugin->hostEndEdit(ed->knobs[(size_t)ed->dragKnob].param);
            if (ed->pan && !ed->dragMoved && msg == WM_LBUTTONUP) { if (!ed->quiet) seekView(ed, viewAt(ed, (short)LOWORD(lParam))); ed->selBeat = ed->selTempo = ed->selHit = -1; }    // klick: lyssna härifrån
            ed->dragThumb = ed->pan = ed->panOver = ed->dragLine = ed->dragBend = false; ed->dragLoop = 0; ed->dragKnob = ed->dragBeat = ed->dragTempo = ed->dragHit = -1; if (any && msg == WM_LBUTTONUP) ReleaseCapture(); redraw(ed);
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (ed) {
            POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) }; ScreenToClient(hwnd, &pt); const int d = GET_WHEEL_DELTA_WPARAM(wParam); const bool fine = (GET_KEYSTATE_WPARAM(wParam) & MK_SHIFT) != 0;
            if (ed->showBack) { ed->scroll -= (float)d / WHEEL_DELTA * 48.0f; redraw(ed); return 0; }
            // Zoom alltid runt markören, i översikten runt stället man pekar på
            if (pt.x >= kX0 && pt.x < kX1 && pt.y >= kOY && pt.y < kDY + kDH) { if (fine) ed->from -= (double)d / WHEEL_DELTA * 0.15 * ed->perPx * kVW; else { Lock lk(ed->plugin->lock); updateView(ed); double at = viewAt(ed, pt.x), f = (pt.x - kX0) / kVW; if (pt.y < kOY + kOH) { at = f * ed->mapLen; f = (at - ed->from) / (ed->perPx * kVW); if (f < 0 || f > 1) f = 0.5; } ed->perPx = clampd(ed->perPx * std::pow(1.3, -(double)d / WHEEL_DELTA), 2.0, ed->mapLen / kVW); ed->from = at - f * kVW * ed->perPx; updateView(ed); } redraw(ed); return 0; }
            if (pt.x >= kTX && pt.y >= kRowY) { ed->rowTop -= d / WHEEL_DELTA; redraw(ed); return 0; }
            const int k = knobAt(ed, pt.x, pt.y); if (k >= 0) { const int prm = ed->knobs[(size_t)k].param, c = d / WHEEL_DELTA; if (prm == kParamBpm) { const double b = bpmOf(pv(ed, prm)); setParamOnce(ed, prm, bpmNorm(fine ? b + c * 0.01 : std::floor(b + c + 0.5))); } else setParamOnce(ed, prm, pv(ed, prm) + (float)(c * (prm == kParamHumanize ? (fine ? 0.1 : 1.0) / kHumanizeMaxMs : (fine ? 0.002 : 0.01)))); }
        }
        return 0;
    case kMsgKey: case WM_KEYDOWN:
        if (ed && !ed->showBack && ed->dragTempo < 0 && ed->dragHit < 0 && ed->dragBeat < 0) { const int a = msg == kMsgKey ? (int)lParam : keyAction(wParam); if (a) { pressButton(ed, a); return 0; } }
        break;
    case WM_DESTROY: KillTimer(hwnd, 1); return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

namespace truesync {

void editorOpen(Core* p, void* parent)
{
    if (p->editor || !parent) return;
    if (!g_instance) {
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&windowProc), &g_instance);
    }
    if (g_gdiplusUsers++ == 0) {
        GdiplusStartupInput input;
        GdiplusStartup(&g_gdiplusToken, &input, nullptr);
        loadEmbeddedFont();
    }
    if (!g_classRegistered) {
        WNDCLASSW wc = {};
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = windowProc;
        wc.hInstance = g_instance;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpszClassName = kWindowClass;
        if (RegisterClassW(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) g_classRegistered = true;
    }
    Editor* ed = new (std::nothrow) Editor();
    if (!ed) return;
    ed->plugin = p;
    p->editor = ed;
    CreateWindowExW(0, kWindowClass, L"TrueSync", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, kEditorWidth, kEditorHeight,
                    static_cast<HWND>(parent), nullptr, g_instance, ed);
}

void editorClose(Core* p)
{
    Editor* ed = static_cast<Editor*>(p->editor);
    if (!ed) return;
    if (ed->hook) UnhookWindowsHookEx(ed->hook);
    if (ed->hwnd) { SetWindowLongPtrW(ed->hwnd, GWLP_USERDATA, 0); DestroyWindow(ed->hwnd); }
    delete ed;
    p->editor = nullptr;
    if (--g_gdiplusUsers == 0) {
        unloadEmbeddedFont();
        GdiplusShutdown(g_gdiplusToken);
        g_gdiplusToken = 0;
    }
}

bool editorRenderPng(Core* core, const wchar_t* path, const RenderView& v)
{
    const int hoverX = v.hoverX, hoverY = v.hoverY, backLang = v.backLang;
    if (backLang >= 0) { g_lang = backLang; g_info = 1; }
    else if (g_info < 0) g_info = 1;
    if (g_lang < 0) g_lang = kLangEng;
    GdiplusStartupInput input;
    ULONG_PTR token = 0;
    if (GdiplusStartup(&token, &input, nullptr) != Ok) return false;
    loadEmbeddedFont();
    bool ok = false;
    {
        Editor* ed = new Editor();
        ed->plugin = core;
        ed->showBack = backLang >= 0; ed->from = v.from; ed->perPx = v.perPixel; ed->selBeat = v.select; ed->selHit = v.hit; ed->selTempo = v.tempo; core->updateSuggestions();
        BITMAPINFO bi = {};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = kEditorWidth;
        bi.bmiHeader.biHeight = -kEditorHeight;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HDC screen = GetDC(nullptr);
        HDC mem = CreateCompatibleDC(screen);
        HBITMAP dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (mem && dib) {
            HGDIOBJ old = SelectObject(mem, dib);
            g_rendering = true;
            for (int i = 0; i < 2; ++i) paint(ed, mem, kEditorWidth, kEditorHeight);
            if (hoverX >= 0) { ed->hoverX = hoverX; ed->hoverY = hoverY; hoverTempo(ed, hoverX, hoverY); ed->tipId = tipAt(ed, hoverX, hoverY); paint(ed, mem, kEditorWidth, kEditorHeight); }
            g_rendering = false;
            GdiFlush();
            SelectObject(mem, old);
            Bitmap* bmp = Bitmap::FromHBITMAP(dib, nullptr);
            if (bmp) {
                UINT num = 0, size = 0;
                GetImageEncodersSize(&num, &size);
                std::vector<unsigned char> buf(size);
                ImageCodecInfo* codecs = reinterpret_cast<ImageCodecInfo*>(buf.data());
                GetImageEncoders(num, size, codecs);
                for (UINT i = 0; i < num; ++i) {
                    if (wcscmp(codecs[i].MimeType, L"image/png") == 0) {
                        ok = bmp->Save(path, &codecs[i].Clsid, nullptr) == Ok;
                        break;
                    }
                }
                delete bmp;
            }
        }
        if (dib) DeleteObject(dib);
        if (mem) DeleteDC(mem);
        ReleaseDC(nullptr, screen);
        ed->frame.reset(); delete ed;
    }
    unloadEmbeddedFont();
    GdiplusShutdown(token);
    return ok;
}

} // namespace truesync
