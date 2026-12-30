// The island: a see-through, always-on-top window drawn entirely by the app.
// It sits as a small pill and opens into the song finder.
#include "app.h"
#include "net.h"
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <objidl.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
using std::max; using std::min;
#include <gdiplus.h>
using namespace Gdiplus;

enum { T_ANIM = 1, T_OPEN, T_LEAVE, T_PULSE, T_GLASS, T_CARET };
enum { M_TOGGLE = 1, M_CUSTOMISE, M_PINNED, M_AUTOSTART, M_FORGET, M_CHECK, M_SETUP, M_KEY, M_HUM, M_TOGETHER, M_QUIT, M_MODEL = 100, M_MIC = 300 };
static const float PAD = 14; // clear space around the glass, for its shadow
static const float W = 342;  // width of the open panel

static HWND win;
static float scale = 1;            // screen pixels per unit: monitor scale x chosen size
static bool isOpen, inMenu, visible = true;
enum View { Songs, Customise, Setup, Humming, Loved };
static View view; // what the open panel shows
static float glassW = 130, glassH = 40, openness; // what is on screen now, in pixels (openness 0..1)
static float fromW, fromH, fromO, toW, toH; static ULONGLONG animStart; static bool animating;
static float scroll, scrollMax;
static std::string hot, pressed, focusKey;
static struct { bool down, moving; POINT cursor; RECT window; } drag;

static std::wstring typed; static size_t caret; static float slide; // the mood being typed, and how far it is scrolled
static bool typing, allSelected, caretOn;

struct Mood { const wchar_t* name; const char* text; };
static const Mood moods[] = { { L"Chill", "Chill lo-fi study session" }, { L"Hype", "Hyped up and ready to move" }, { L"Down", "Feeling a little down today" }, { L"Cozy", "Cozy rainy day at home" } };

struct Hit { RectF r; std::string id; };
static std::vector<Hit> hits; // clickable areas of the open panel, relative to the panel
static std::string note;

// ---------- colours ----------
struct Theme { Color ink, soft, fill, fill2, edge, edge2, tint, lamp, glow, onLamp; };
static Color rgba(DWORD rgb, float a) { return Color(BYTE(a * 255), BYTE(rgb >> 16), BYTE(rgb >> 8), BYTE(rgb)); }
static DWORD lampOf(const std::string& a) { return a == "ice" ? 0x9FDCFF : a == "mint" ? 0xA0F0CB : a == "violet" ? 0xD3C2FF : a == "rose" ? 0xFFBFD0 : 0xFFD36B; }
static Theme theme() {
    const std::string& a = settings.look.accent;
    bool light = settings.look.tint == "light";
    DWORD ink = light ? 0x12161B : 0xFFFFFF;
    Theme t;
    t.ink = rgba(ink, 1); t.soft = rgba(ink, light ? .8f : .78f);
    t.fill = rgba(0xFFFFFF, light ? .32f : .12f); t.fill2 = rgba(0xFFFFFF, light ? .52f : .2f);
    t.edge = rgba(0xFFFFFF, light ? .85f : .34f); t.edge2 = rgba(0xFFFFFF, light ? .35f : .08f);
    t.tint = rgba(light ? 0xF4F7FA : 0x0E1218, settings.look.opacity / 100.f);
    t.lamp = rgba(lampOf(a), 1);
    t.glow = rgba(a == "ice" ? 0x78CDFF : a == "mint" ? 0x6EE6AF : a == "violet" ? 0xAF91FF : a == "rose" ? 0xFF8CAA : 0xFFC02E, 1);
    t.onLamp = rgba(a == "ice" ? 0x06232F : a == "mint" ? 0x06281A : a == "violet" ? 0x1D1238 : a == "rose" ? 0x35101C : 0x2A2008, 1);
    return t;
}

// ---------- drawing helpers; all sizes in units ----------
static void rounded(GraphicsPath& p, RectF r, float rad) {
    rad = min(rad, min(r.Width, r.Height) / 2);
    float d = rad * 2;
    p.AddArc(r.X, r.Y, d, d, 180, 90); p.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
    p.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90); p.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
    p.CloseFigure();
}
static void box(Graphics& g, RectF r, float rad, Color c) { GraphicsPath p; rounded(p, r, rad); SolidBrush b(c); g.FillPath(&b, &p); }

static const FontFamily& face(bool bold) {
    static std::unique_ptr<FontFamily> f[2];
    if (!f[bold]) {
        for (auto n : { bold ? L"Segoe UI Semibold" : L"Segoe UI", L"Segoe UI", L"Inter" }) {
            f[bold].reset(new FontFamily(n));
            if (f[bold]->IsAvailable()) return *f[bold];
        }
        f[bold].reset(FontFamily::GenericSansSerif()->Clone());
    }
    return *f[bold];
}
enum Align { Left, Center };
static void text(Graphics& g, const std::wstring& s, float size, bool bold, RectF r, Color c, Align a = Left, bool wrap = false) {
    Font f(&face(bold), size, FontStyleRegular, UnitPixel);
    StringFormat fmt(StringFormat::GenericTypographic());
    fmt.SetTrimming(StringTrimmingEllipsisCharacter);
    fmt.SetFormatFlags(wrap ? StringFormatFlagsLineLimit : StringFormatFlagsNoWrap | StringFormatFlagsNoClip); // a single line is always shown, even in a slightly low box
    if (a == Center) { fmt.SetAlignment(StringAlignmentCenter); fmt.SetLineAlignment(StringAlignmentCenter); }
    SolidBrush b(c);
    g.DrawString(s.c_str(), -1, &f, r, &fmt, &b);
}
static RectF measure(const std::wstring& s, float size, bool bold, float width = 10000) {
    static Bitmap dot(1, 1, PixelFormat32bppPARGB);
    Graphics g(&dot);
    g.SetTextRenderingHint(TextRenderingHintAntiAlias);
    Font f(&face(bold), size, FontStyleRegular, UnitPixel);
    RectF out;
    g.MeasureString(s.c_str(), -1, &f, RectF(0, 0, width, 1000), StringFormat::GenericTypographic(), &out);
    return out;
}static void button(Graphics& g, const Theme& t, RectF r, const std::string& id, bool enabled = true, bool active = false) {
    box(g, r, r.Height / 2, (hot == id && enabled) || active ? t.fill2 : t.fill);
    if (enabled) hits.push_back({ r, id });
}
static void focusRing(Graphics& g, const Theme& t) {
    for (auto& h : hits) if (h.id == focusKey) {
        GraphicsPath p; RectF r = h.r; r.Inflate(-1.5f, -1.5f); rounded(p, r, min(18.f, r.Height / 2));
        Pen pen(t.ink, 2); g.DrawPath(&pen, &p);
    }
}

static Color faded(Color c, float a) { return Color(BYTE(c.GetA() * a), c.GetR(), c.GetG(), c.GetB()); }
static Color solid(Color c) { return Color(255, c.GetR(), c.GetG(), c.GetB()); }
static float widthOf(const std::wstring& s, float size, bool bold) { // counts trailing spaces, which the caret needs
    if (s.empty()) return 0;
    static Bitmap dot(1, 1, PixelFormat32bppPARGB);
    Graphics g(&dot); g.SetTextRenderingHint(TextRenderingHintAntiAlias);
    Font f(&face(bold), size, FontStyleRegular, UnitPixel);
    StringFormat fmt(StringFormat::GenericTypographic()); fmt.SetFormatFlags(StringFormatFlagsMeasureTrailingSpaces | StringFormatFlagsNoWrap);
    RectF out; g.MeasureString(s.c_str(), -1, &f, PointF(0, 0), &fmt, &out);
    return out.Width;
}
static void bars(Graphics& g, float x, float y, Color c, bool moving) { // a little equaliser, 20 units square
    static const float still[] = { 8, 16, 11, 6 };
    SolidBrush b(c); double t = GetTickCount64() / 1000.0;
    for (int i = 0; i < 4; i++) {
        float h = moving ? 5 + 13 * fabsf(float(sin(t * (3.1 + i * .7) + i * 1.3))) : still[i];
        GraphicsPath p; rounded(p, RectF(x + 1 + i * 5, y + 10 - h / 2, 3, h), 1.5f); g.FillPath(&b, &p);
    }
}
static void moodIcon(Graphics& g, int kind, float x, float y, float size, Color line, Color* fill) { // drawn on a 24-unit grid
    GraphicsState st = g.Save();
    g.TranslateTransform(x, y); g.ScaleTransform(size / 24, size / 24);
    Pen p(line, 1.7f); p.SetStartCap(LineCapRound); p.SetEndCap(LineCapRound); p.SetLineJoin(LineJoinRound);
    GraphicsPath s;
    if (kind == 0) { // moon
        s.AddArc(3.0f, 4.0f, 17.0f, 17.0f, 8.1f, 256.3f); s.AddArc(9.4f, 1.2f, 13.6f, 13.6f, -144.4f, -158.7f); s.CloseFigure();
    } else if (kind == 1) { // bolt
        PointF q[] = { { 13.5f, 2.5f }, { 5, 13.5f }, { 11.2f, 13.5f }, { 10.2f, 21.5f }, { 19, 10.2f }, { 12.6f, 10.2f } }; s.AddPolygon(q, 6);
    } else if (kind == 2) { // drop
        s.AddBezier(12.f, 3.f, 15.f, 7.f, 18.f, 10.5f, 18.f, 14.5f); s.AddArc(6.f, 8.5f, 12.f, 12.f, 0, 180); s.AddBezier(6.f, 14.5f, 6.f, 10.5f, 9.f, 7.f, 12.f, 3.f); s.CloseFigure();
    } else { // cup
        s.AddLine(4.f, 9.5f, 16.5f, 9.5f); s.AddLine(16.5f, 9.5f, 16.5f, 15.f); s.AddArc(8.5f, 11.5f, 8.f, 8.f, 0, 90); s.AddArc(4.f, 11.5f, 8.f, 8.f, 90, 90); s.CloseFigure();
        g.DrawArc(&p, 14.f, 10.8f, 6.5f, 5.5f, -90, 180);
        g.DrawLine(&p, 8.f, 3.5f, 8.f, 6.f); g.DrawLine(&p, 12.5f, 3.5f, 12.5f, 6.f);
    }
    if (fill) { SolidBrush b(*fill); g.FillPath(&b, &s); }
    g.DrawPath(&p, &s);
    g.Restore(st);
}
static void mic(Graphics& g, float cx, float cy, float k, Color c) { // about 18 units tall
    GraphicsState st = g.Save(); g.TranslateTransform(cx, cy); g.ScaleTransform(k, k);
    Pen p(c, 1.7f); p.SetStartCap(LineCapRound); p.SetEndCap(LineCapRound);
    GraphicsPath s; rounded(s, RectF(-3, -8.5f, 6, 10.5f), 3); g.DrawPath(&p, &s);
    g.DrawArc(&p, -6.f, -7.f, 12.f, 12.f, 0, 180); g.DrawLine(&p, 0.f, 5.f, 0.f, 8.f);
    g.Restore(st);
}
static void note8(Graphics& g, float x, float y, Color c) { // a small quaver, 9 by 12
    SolidBrush b(c); Pen p(c, 1.3f); p.SetStartCap(LineCapRound); p.SetEndCap(LineCapRound);
    GraphicsState st = g.Save(); g.TranslateTransform(x + 2.9f, y + 9.9f); g.RotateTransform(-20); g.FillEllipse(&b, -2.9f, -2.1f, 5.8f, 4.2f); g.Restore(st);
    g.DrawLine(&p, x + 5.3f, y + 9.4f, x + 5.3f, y + .8f); g.DrawBezier(&p, x + 5.3f, y + .8f, x + 5.6f, y + 3.4f, x + 9.2f, y + 3.4f, x + 8.f, y + 6.8f);
}
static void heart(Graphics& g, float cx, float cy, Color c, bool full) {
    GraphicsPath s;
    s.AddBezier(cx, cy + 6.5f, cx - 12.f, cy - 1.f, cx - 6.5f, cy - 10.f, cx, cy - 4.f);
    s.AddBezier(cx, cy - 4.f, cx + 6.5f, cy - 10.f, cx + 12.f, cy - 1.f, cx, cy + 6.5f); s.CloseFigure();
    if (full) { SolidBrush b(c); g.FillPath(&b, &s); }
    Pen p(c, 1.6f); p.SetLineJoin(LineJoinRound); g.DrawPath(&p, &s);
}


// ---------- content ----------
static std::wstring shorten(std::wstring s, float size, bool bold, float most) {
    if (widthOf(s, size, bold) <= most) return s;
    while (!s.empty() && widthOf(s + L"\u2026", size, bold) > most) s.pop_back();
    if (!s.empty() && s.back() >= 0xD800 && s.back() < 0xDC00) s.pop_back(); // never half a character
    while (!s.empty() && s.back() == L' ') s.pop_back();
    return s + L"\u2026";
}
static std::wstring percent(const setup::Now& p) { return p.total > 0 ? L" " + std::to_wstring(int(p.done * 100 / p.total)) + L"%" : L"\u2026"; }
static std::wstring pillText(const ai::Now& n) {
    setup::Now p = setup::now();
    return n.state == ai::Busy ? L"Finding a song\u2026" : setup::working(p) ? L"Setting up AI" + percent(p) : n.state == ai::Done && !n.care ? shorten(wide(n.song.title), 13, true, 170) : L"MoodPod";
}
static SizeF pillSize(const ai::Now& n) { return SizeF(12 + 21 + 9 + ceilf(measure(pillText(n), 13, true).Width) + 18, 40); }
static void drawPill(Graphics& g, const Theme& t, const ai::Now& n) {
    bool lit = n.state == ai::Busy || n.state == ai::Done, light = settings.look.tint == "light";
    bars(g, 12, 10, lit && !light ? t.lamp : t.ink, n.state == ai::Busy || play::playing());
    std::wstring s = pillText(n);
    RectF m = measure(s, 13, true);
    text(g, s, 13, true, RectF(42, 20 - m.Height / 2, ceilf(m.Width) + 10, m.Height + 2), t.ink);
}

struct Option { const char* value; const wchar_t* label; };
struct Row { const wchar_t* label; const char* key; std::vector<Option> options; };
static const std::vector<Row> rows = {
    { L"Shape", "shape", { { "island", L"Island" }, { "panel", L"Always open" } } },
    { L"Opens on", "open", { { "hover", L"Hover" }, { "click", L"Click" } } },
    { L"Glass", "glass", { { "clear", L"Clear" }, { "frosted", L"Frosted" } } },
    { L"Screenshots", "shots", { { "1", L"Show" }, { "0", L"Hide" } } },
    { L"Tint", "tint", { { "dark", L"Dark" }, { "light", L"Light" } } },
    { L"Opacity", "opacity", {} },
    { L"Colour", "accent", { { "amber", L"" }, { "ice", L"" }, { "mint", L"" }, { "violet", L"" }, { "rose", L"" } } },
    { L"Size", "size", { { "s", L"Small" }, { "m", L"Medium" }, { "l", L"Large" } } },
    { L"Songs from", "source", { { "ai", L"AI" }, { "quick", L"Quick picks" } } },
    { L"Free RAM", "unload", { { "0", L"At once" }, { "1m", L"1 min" }, { "5m", L"5 min" } } },
    { L"Volume", "volume", {} },
    { L"Position", "position", {} },
};
static std::string current(const std::string& k) {
    Look& l = settings.look;
    return k == "shape" ? l.shape : k == "open" ? l.open : k == "glass" ? l.glass : k == "tint" ? l.tint : k == "accent" ? l.accent
        : k == "size" ? l.size : k == "shots" ? (l.shots ? "1" : "0") : k == "unload" ? settings.unload : k == "source" ? settings.source : settings.anchor.v + "-" + settings.anchor.h;
}
struct Slider { int* value; int low, high; };
static bool isSlider(const std::string& k) { return k == "opacity" || k == "volume"; }
static Slider slider(const std::string& k) { if (k == "volume") return { &settings.volume, 0, 100 }; return { &settings.look.opacity, 15, 95 }; }
static float rowHeight(const Row& r) {
    std::string k = r.key;
    return (k == "open" && settings.look.shape == "panel") || (k == "unload" && settings.source != "ai") || (k == "shots" && settings.look.glass != "frosted") ? 0 : k == "opacity" || k == "volume" ? 33.f : k == "position" ? 62.f : k == "accent" ? 38.f : 44.f;
}
static float workHeight(); // room on this screen, in units
static void lit(Graphics& g, const Theme& t, RectF c, float rad, float angle) { // a "switched on" surface
    GraphicsPath p; rounded(p, c, rad); LinearGradientBrush b(RectF(c.X, c.Y - 1, c.Width, c.Height + 2), Color(255, 255, 255, 255), t.lamp, angle); g.FillPath(&b, &p);
}
static float wrapped(Graphics* g, const std::wstring& s, float size, bool bold, float x, float y, float w, int lines, Color c) { // returns its height
    float one = measure(L"Ag", size, bold).Height, h = min(measure(s, size, bold, w).Height, one * lines + .5f);
    if (g) text(*g, s, size, bold, RectF(x, y, w, h + 1), c, Left, true);
    return h;
}
static Bitmap* cover(const ai::Now& n) { // the album cover, unpacked once per song and kept small
    static std::unique_ptr<Bitmap> art; static std::shared_ptr<std::string> from;
    if (from == n.cover) return art.get();
    from = n.cover; art.reset();
    if (!from) return nullptr;
    HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, from->size()); IStream* s = nullptr;
    if (!m) return nullptr;
    memcpy(GlobalLock(m), from->data(), from->size()); GlobalUnlock(m);
    if (CreateStreamOnHGlobal(m, TRUE, &s) != S_OK) { GlobalFree(m); return nullptr; }
    {
        Bitmap full(s);
        if (full.GetLastStatus() == Ok && full.GetWidth()) {
            art.reset(new Bitmap(160, 160, PixelFormat32bppPARGB));
            Graphics g(art.get()); g.SetInterpolationMode(InterpolationModeHighQualityBicubic); g.SetPixelOffsetMode(PixelOffsetModeHalf);
            ImageAttributes edge; edge.SetWrapMode(WrapModeTileFlipXY);
            g.DrawImage(&full, Rect(0, 0, 160, 160), 0, 0, full.GetWidth(), full.GetHeight(), UnitPixel, &edge);
        }
    }
    s->Release();
    return art.get();
}
static void card(Graphics& g, const Theme& t, float y, float h) { GraphicsPath p; rounded(p, RectF(16, y, W - 32, h), 20); SolidBrush b(t.fill); g.FillPath(&b, &p); Pen e(t.edge2, 1); g.DrawPath(&e, &p); }
static float songCard(Graphics* g, const Theme& t, const ai::Now& n, float y) {
    const float x = 16, cw = W - 32, in = x + 14, iw = cw - 28;
    if (n.state == ai::Idle) return 0;
    float h = 0;
    for (int pass = g ? 0 : 1; pass < 2; pass++) { // first measure for the background, then draw
        Graphics* d = g && pass ? g : nullptr;
        if (d) card(*d, t, y, h);
        float at = y + 14;
        if (n.state == ai::Busy) {
            if (d) {
                bars(*d, in + 2, at + 8, t.lamp, true);
                text(*d, L"Finding a song\u2026", 14, true, RectF(in + 36, at + (n.viaAi ? 0.f : 9.f), iw - 110, 20), t.ink);
                if (n.viaAi) text(*d, L"The first one takes longer", 12, false, RectF(in + 36, at + 19, iw - 100, 18), t.soft);
                RectF c(x + cw - 78, at + 2, 64, 32); button(*d, t, c, "cancel"); text(*d, L"Cancel", 12.5f, false, c, t.ink, Center);
            }
            at += 37;
        } else if (n.care) {
            at += wrapped(d, L"That sounds really heavy.", 16, true, in, at, iw, 2, t.ink) + 5;
            at += wrapped(d, L"You matter, and you don't have to carry this alone. Please talk to someone you trust, or to a trained listener. If you're in danger right now, call your local emergency number.", 13, false, in, at, iw, 8, t.soft) + 14;
            if (d) {
                RectF a(in, at, 170, 40), b(in + 178, at, iw - 178, 40);
                lit(*d, t, a, 20, 20); hits.push_back({ a, "support" }); text(*d, L"Find someone to talk to", 13, true, a, t.onLamp, Center);
                button(*d, t, b, "clear"); text(*d, L"Back", 13, false, b, t.ink, Center);
            }
            at += 40;
        } else {
            Bitmap* art = cover(n);
            float tx = in, tw = iw, start = at;
            if (art) {
                tx += 92; tw -= 92;
                if (d) { // the cover plays the preview, or opens the song's page
                    RectF c(in, at, 80, 80); GraphicsPath p; rounded(p, c, 12); GraphicsState st = d->Save();
                    TextureBrush b(art, WrapModeClamp); b.TranslateTransform(c.X, c.Y); b.ScaleTransform(.5f, .5f); d->FillPath(&b, &p); d->Restore(st);
                    Pen e(hot == "cover" ? t.ink : t.edge2, hot == "cover" ? 1.5f : 1.f); d->DrawPath(&e, &p);
                    if (!n.preview.empty()) {
                        SolidBrush dark(Color(hot == "cover" || play::playing() ? 190 : 140, 0, 0, 0)), white(Color(255, 255, 255, 255)); d->FillEllipse(&dark, c.X + 24, c.Y + 24, 32.f, 32.f);
                        if (play::playing()) { d->FillRectangle(&white, c.X + 34.5f, c.Y + 34, 4.f, 12.f); d->FillRectangle(&white, c.X + 41.5f, c.Y + 34, 4.f, 12.f); }
                        else { PointF q[] = { { c.X + 36, c.Y + 33 }, { c.X + 36, c.Y + 47 }, { c.X + 47.5f, c.Y + 40 } }; d->FillPolygon(&white, q, 3); }
                    }
                    if (!n.link.empty() || !n.preview.empty()) hits.push_back({ c, "cover" });
                }
            }
            at += wrapped(d, wide(n.song.title), art ? 16.f : 18.f, true, tx, at, tw, 2, t.ink) + 1;
            at += wrapped(d, wide(n.song.artist), 13, false, tx, at, tw, 1, t.soft);
            std::wstring genre = n.viaAi || !n.link.empty() ? wide(n.song.genre) : L"";
            if (!genre.empty()) {
                if (d) { note8(*d, tx, at + 5, t.soft); text(*d, genre, 12, false, RectF(tx + 14, at + 4, tw - 14, 18), t.soft); }
                at += 21;
            }
            if (art) at = max(at, start + 80);
            at += 9;
            std::wstring why = n.hummed ? (n.song.score > 0 && n.song.score < .7f ? L"A possible match for your tune. Listen to check." : L"This sounds like your tune.") : wide(n.song.reason);
            if (!why.empty()) at += wrapped(d, why, 12.5f, false, in, at, iw, 3, t.soft) + 12;
            if (d) {
                int count = n.link.empty() ? 2 : 3; float each = (iw - 8 * (count - 1)) / count, third = (iw - 16) / 3;
                const wchar_t* name[] = { L"Spotify", count == 3 ? L"YouTube" : L"YouTube Music", L"Apple Music" }; const char* to[] = { "spotify", "youtube", "apple" };
                for (int i = 0; i < count; i++) {
                    RectF c(in + i * (each + 8), at, each, 38);
                    if (i == 0) { lit(*d, t, c, 19, 20); hits.push_back({ c, to[i] }); } else button(*d, t, c, to[i]);
                    text(*d, name[i], 13, true, c, i ? t.ink : t.onLamp, Center);
                }
                const wchar_t* label[] = { L"Love it", L"Not it", n.hummed ? L"Hum again" : L"Another" }; const char* id[] = { "love", "nope", "another" };
                for (int i = 0; i < 3; i++) {
                    RectF c(in + i * (third + 8), at + 46, third, 34);
                    bool on = (i == 0 && n.verdict > 0) || (i == 1 && n.verdict < 0);
                    if (on) { box(*d, c, 17, t.ink); hits.push_back({ c, id[i] }); } else button(*d, t, c, id[i]);
                    Color k = on ? solid(t.tint) : t.ink;
                    if (i == 0) { heart(*d, c.X + 18, c.Y + 17.5f, k, on); c.X += 12; c.Width -= 12; }
                    text(*d, label[i], 12.5f, on, c, k, Center);
                }
            }
            at += 80;
        }
        h = at + 14 - y;
    }
    return h;
}
// ---------- AI: the hint under the moods, and its setup view ----------
static float othersCard(Graphics* g, const Theme& t, const ai::Now& n, float y) { // other songs a hummed tune could be
    if (n.state != ai::Done || n.others.empty()) return 0;
    float h = 34 + n.others.size() * 40.f + 4;
    if (g) {
        card(*g, t, y, h); text(*g, L"Or could it be", 12, false, RectF(30, y + 12, 200, 18), t.soft);
        for (size_t i = 0; i < n.others.size(); i++) {
            RectF c(22, y + 32 + i * 40, W - 44, 38); std::string id = "other:" + std::to_string(i);
            if (hot == id) box(*g, c, 12, t.fill);
            text(*g, wide(n.others[i].title), 13, true, RectF(c.X + 8, c.Y + 2, c.Width - 16, 18), t.ink); text(*g, wide(n.others[i].artist), 12, false, RectF(c.X + 8, c.Y + 19, c.Width - 16, 17), t.soft);
            hits.push_back({ c, id });
        }
    }
    return h;
}
struct Hint { std::wstring text, button; std::string id; };
static Hint hintFor(const ai::Now& n) {
    setup::Now p = setup::now();
    if (setup::working(p)) return { L"Setting up AI" + percent(p), L"Show", "setup" };
    if (p.step == setup::Broken) return { L"AI setup stopped.", L"Show", "setup" };
    if (n.state == ai::Busy || settings.source != "ai" || n.hummed || n.care) return {};
    if (n.state == ai::Done && !n.notice.empty()) return { wide(n.notice), n.fix == ai::StartOllama ? L"Start it" : n.fix == ai::SetUp ? L"Set up" : L"Try again", n.fix == ai::StartOllama ? "startollama" : n.fix == ai::SetUp ? "setup" : "another" };
    if (settings.offer && ai::running() == 0 && ai::ollamaApp().empty()) return { L"Add AI to describe any mood in your own words.", L"Set up", "setup" };
    return {};
}
static float hintCard(Graphics* g, const Theme& t, const Hint& h, float y) {
    if (h.text.empty()) return 0;
    float bw = 78, tw = W - 32 - 28 - bw - 10, th = wrapped(nullptr, h.text, 12.5f, false, 0, 0, tw, 5, t.soft), all = max(32.f, th) + 22;
    if (g) {
        card(*g, t, y, all);
        wrapped(g, h.text, 12.5f, false, 30, y + (all - th) / 2, tw, 5, t.soft);
        RectF b(W - 16 - 12 - bw, y + all / 2 - 16, bw, 32); button(*g, t, b, h.id); text(*g, h.button, 12.5f, true, b, t.ink, Center);
    }
    return all;
}
static std::wstring gigabytes(double b) { wchar_t s[32]; swprintf(s, 32, L"%.1f", b / 1e9); return s; }
static float drawSetup(Graphics* g, const Theme& t, float y) { // returns its height
    setup::Now n = setup::now(); setup::Plan p = setup::plan();
    const float x = 20, w = W - 40; float at = y;
    auto say = [&](const std::wstring& s, float size, bool bold, Color c, float gap) { at += wrapped(g, s, size, bold, x, at, w, 8, c) + gap; };
    auto two = [&](const wchar_t* a, const char* ia, const wchar_t* b, const char* ib) {
        if (g) {
            float wide = b ? (W - 32 - 8) * .56f : W - 32; RectF c(16, at, wide, 42); lit(*g, t, c, 21, 20); hits.push_back({ c, ia }); text(*g, a, 14, true, c, t.onLamp, Center);
            if (b) { RectF d(16 + wide + 8, at, W - 32 - 8 - wide, 42); button(*g, t, d, ib); text(*g, b, 13.5f, false, d, t.ink, Center); }
        }
        at += 42;
    };
    if (n.step == setup::Finished || (n.step == setup::Offer && ai::ready())) {
        say(L"AI is ready", 15, true, t.ink, 5);
        say(L"Describe any mood in your own words. The first song after a break takes longer, while the AI loads.", 13, false, t.soft, 16);
        two(L"Done", "setupdone", nullptr, nullptr);
    } else if (n.step == setup::Offer) {
        say(L"Describe any mood in your own words, and AI finds the song.", 15, true, t.ink, 7);
        say(L"It runs on your PC, so it's free and your moods stay here. MoodPod already works without it.", 13, false, t.soft, 14);
        double all = (p.install ? 2.1 : 0) + p.gb;
        std::wstring facts[] = { p.install ? L"Installs Ollama, a free app that runs AI on your PC" : L"Uses Ollama, which is already on this PC", L"Downloads about " + gigabytes(all * 1e9) + L" GB" + (p.install ? L", needs 9 GB of free space" : L""), L"Uses about 2 to 3 GB of memory while it finds a song" };
        for (auto& f : facts) { if (g) { Pen p(t.ink, 1.5f); p.SetStartCap(LineCapRound); p.SetEndCap(LineCapRound); p.SetLineJoin(LineJoinRound); PointF q[] = { { x + 1, at + 8.5f }, { x + 3.8f, at + 11.3f }, { x + 9, at + 5 } }; g->DrawLines(&p, q, 3); } at += wrapped(g, f, 13, false, x + 16, at, w - 16, 3, t.ink) + 7; }
        at += 9;
        two(L"Set up AI", "setupgo", L"No thanks", "setupno");
    } else if (n.step == setup::Broken) {
        say(L"Setup stopped", 15, true, t.ink, 5);
        say(wide(n.error), 13, false, t.soft, 16);
        two(L"Try again", "setupgo", L"Close", "setupstop");
    } else {
        const wchar_t* what = n.step == setup::Fetching ? L"Downloading Ollama" : n.step == setup::Installing ? L"Installing Ollama" : n.step == setup::Starting ? L"Starting Ollama" : L"Downloading the AI model";
        int now = n.step == setup::Learning ? 2 : 1;
        say(what, 15, true, t.ink, 3);
        say(L"Step " + std::to_wstring(now) + L" of 2" + (n.total > 0 ? L" \u00B7 " + gigabytes(n.done) + L" of " + gigabytes(n.total) + L" GB" : L""), 12.5f, false, t.soft, 12);
        if (g) {
            box(*g, RectF(x, at, w, 8), 4, t.fill2);
            float f = n.total > 0 ? float(min(1.0, n.done / n.total)) : 0;
            if (n.total > 0) box(*g, RectF(x, at, max(8.f, w * f), 8), 4, t.lamp);
            else { float s = float(GetTickCount64() % 1600) / 1600 * (w + 70) - 70, a = max(0.f, s), b = min(w, s + 70); if (b - a > 8) box(*g, RectF(x + a, at, b - a, 8), 4, t.lamp); }
        }
        at += 22;
        say(n.step == setup::Installing ? L"Ollama's installer may open its own window." : L"You can keep using MoodPod while this runs.", 13, false, t.soft, 16);
        if (n.step == setup::Installing) two(L"Back to songs", "back", nullptr, nullptr); else two(L"Back to songs", "back", L"Cancel", "setupstop");
    }
    return at - y;
}
static void drawInput(Graphics& g, const Theme& t, float y) {
    RectF c(16, y, W - 32, 46);
    box(g, c, 23, typing || hot == "input" ? t.fill2 : t.fill);
    if (typing) { GraphicsPath p; RectF r = c; r.Inflate(-.75f, -.75f); rounded(p, r, 23); Pen e(t.lamp, 1.5f); g.DrawPath(&e, &p); }
    RectF go(c.GetRight() - 41, y + 5, 36, 36), in(c.X + 18, y, c.Width - 18 - 48, 46);
    bool can = typed.find_first_not_of(L' ') != std::wstring::npos;
    if (can || !hum::on) {
        box(g, go, 18, can ? t.lamp : t.fill);
        Pen p(can ? t.onLamp : faded(t.ink, .45f), 2); p.SetStartCap(LineCapRound); p.SetEndCap(LineCapRound); p.SetLineJoin(LineJoinRound);
        float x = go.X + 18, m = go.Y + 18; g.DrawLine(&p, x, m + 6.5f, x, m - 6); PointF q[] = { { x - 5.5f, m - 1 }, { x, m - 6.5f }, { x + 5.5f, m - 1 } }; g.DrawLines(&p, q, 3);
    } else { box(g, go, 18, hot == "hum" ? t.fill2 : t.fill); mic(g, go.X + 18, go.Y + 18, 1, t.ink); }
    float lh = measure(L"Ag", 14, false).Height, ty = y + 23 - lh / 2;
    if (typed.empty()) text(g, L"How are you feeling?", 14, false, RectF(in.X, ty, in.Width, lh + 2), t.soft);
    GraphicsState st = g.Save(); g.SetClip(in, CombineModeIntersect);
    float at = widthOf(typed.substr(0, caret), 14, false), all = widthOf(typed, 14, false);
    slide = max(0.f, min(slide, all + 3 - in.Width)); // keep the caret in view
    if (at - slide > in.Width - 3) slide = at - in.Width + 3;
    if (at < slide) slide = at;
    if (!typing) slide = 0;
    if (allSelected && !typed.empty()) box(g, RectF(in.X - slide - 2, ty - 2, all + 4, lh + 4), 4, faded(t.lamp, .4f));
    if (!typed.empty()) text(g, typed, 14, false, RectF(in.X - slide, ty, all + 20, lh + 2), t.ink);
    if (typing && caretOn && !allSelected) { SolidBrush b(t.ink); g.FillRectangle(&b, in.X - slide + at, ty - 1, 1.5f, lh + 2); }
    g.Restore(st);
    if (can || hum::on) hits.push_back({ go, can ? "go" : "hum" });
    hits.push_back({ c, "input" });
}
static float moodRows(const ai::Now& n) { return n.state == ai::Idle ? 86 * 2 + 10 + (hum::on ? 62 : 0) : 60; }
static void drawMoods(Graphics& g, const Theme& t, const ai::Now& n, float y) { // big tiles at first, one short row once there is a song
    bool big = n.state == ai::Idle;
    for (int i = 0; i < 4; i++) {
        float small = (W - 32 - 24) / 4;
        RectF c = big ? RectF(16 + (i % 2) * 160.f, y + (i / 2) * 96.f, 150, 86) : RectF(16 + i * (small + 8), y, small, 60), whole = c;
        std::string id = "mood:" + std::to_string(i);
        bool on = !big && n.mood == moods[i].text;
        if (pressed == id) c.Inflate(-2.5f, -2);
        if (on) lit(g, t, c, big ? 20 : 16, 60);
        else { GraphicsPath p; rounded(p, c, big ? 20 : 16); SolidBrush b(hot == id ? t.fill2 : t.fill); g.FillPath(&b, &p); Pen e(t.edge2, 1); g.DrawPath(&e, &p); }
        Color ink = on ? t.onLamp : t.ink, glow = t.glow;
        if (big) { moodIcon(g, i, c.X + 13, c.Y + 12, 26, ink, nullptr); text(g, moods[i].name, 14, true, RectF(c.X + 14, c.GetBottom() - 32, 120, 20), ink); }
        else { moodIcon(g, i, c.X + c.Width / 2 - 11, c.Y + 9, 22, ink, on ? &glow : nullptr); text(g, moods[i].name, 12, on, RectF(c.X, c.Y + 36, c.Width, 18), ink, Center); }
        hits.push_back({ whole, id });
    }
    if (big && hum::on) {
        RectF c(16, y + 192, W - 32, 52); bool on = hot == "hum:wide";
        GraphicsPath p; rounded(p, c, 20); SolidBrush b(on ? t.fill2 : t.fill); g.FillPath(&b, &p); Pen e(t.edge2, 1); g.DrawPath(&e, &p);
        mic(g, c.X + 26, c.Y + 26, 1.15f, t.ink); text(g, L"Hum a tune to find its song", 14, true, RectF(c.X + 48, c.Y + 16, c.Width - 60, 21), t.ink);
        hits.push_back({ c, "hum:wide" });
    }
}
static float drawHum(Graphics* g, const Theme& t, float y) { // returns its height
    hum::Now n = hum::now();
    const float x = 20, w = W - 40; float at = y;
    auto say = [&](const std::wstring& s, float size, bool bold, Color c, float gap) { at += wrapped(g, s, size, bold, x, at, w, 8, c) + gap; };
    auto wide1 = [&](const wchar_t* a, const char* id, bool main) { if (g) { RectF c(16, at, W - 32, 42); if (main) { lit(*g, t, c, 21, 20); hits.push_back({ c, id }); } else button(*g, t, c, id); text(*g, a, 14, main, c, main ? t.onLamp : t.ink, Center); } at += 50; };
    auto wave = [&](float tall, bool live) {
        if (g) {
            RectF c(16, at, W - 32, tall); box(*g, c, 20, t.fill); SolidBrush b(t.lamp); float step = (c.Width - 28) / hum::Now::BARS;
            for (int i = 0; i < hum::Now::BARS; i++) {
                float v = live ? n.level[i] : .25f + .25f * sinf(float(GetTickCount64() % 100000) / 160 + i * .35f), h = 4 + v * (tall - 24);
                GraphicsPath p; rounded(p, RectF(c.X + 14 + i * step, c.Y + tall / 2 - h / 2, step - 2.6f, h), 2); g->FillPath(&b, &p);
            }
        }
        at += tall;
    };
    auto micRow = [&] { // which microphone, and a way to choose another
        std::wstring name = wide(hum::micName()); if (name.empty()) name = L"Finding your microphone\u2026";
        if (g) {
            mic(*g, x + 9, at + 16, .95f, t.soft); text(*g, name, 12.5f, false, RectF(x + 26, at + 8, w - 26 - 82, 18), t.soft);
            RectF b(W - 16 - 74, at + 1, 74, 30); button(*g, t, b, "mics"); text(*g, L"Change", 12.5f, false, b, t.ink, Center);
        }
        at += 42;
    };
    bool has = hum::ready();
    if (n.step == hum::Listening || n.step == hum::Matching) {
        bool on = n.step == hum::Listening, quiet = on && !n.heard && n.part > .17f; // about two seconds
        say(on ? quiet ? L"I can't hear you yet" : L"Listening\u2026" : L"Finding your tune\u2026", 16, true, t.ink, 2);
        say(on ? quiet ? L"This microphone is silent. Unmute it, or choose another." : L"Hum, sing or whistle the catchiest part." : L"This takes a few seconds.", 13, false, t.soft, 12);
        wave(88, on);
        if (g) { box(*g, RectF(x, at + 12, w, 5), 2.5f, t.fill2); if (on) box(*g, RectF(x, at + 12, max(5.f, w * min(1.f, n.part)), 5), 2.5f, t.lamp); }
        at += 29;
        if (on) { micRow(); wide1(L"Search now", "humdone", true); }
        wide1(L"Cancel", "back", false);
    } else if (n.step == hum::Checking || n.step == hum::Rest) {
        bool quiet = !n.heard && n.part > .17f;
        say(n.heard ? L"Your microphone works" : quiet ? L"I can't hear anything" : L"Say something to test your microphone", 16, true, t.ink, 4);
        say(n.heard ? L"In your browser, press Record on the page and hum for 10 seconds. If it can't hear you, choose this same microphone there."
            : quiet ? L"This microphone is silent. Choose another, or check that it isn't muted. Many have a mute key or switch." : L"The bars should jump when you speak or hum.", 13, false, t.soft, 12);
        wave(64, true); at += 10; micRow();
        if (quiet) wide1(L"Open Windows sound settings", "sound", true);
        wide1(L"Hum in my browser", "humweb", !quiet);
        if (!has) wide1(L"Hum right here instead", "humkey", false);
    } else {
        std::wstring head, body; bool mics = false, pick = false;
        if (n.step == hum::Silent) { head = L"I couldn't hear anything"; body = L"Your microphone was silent. Choose another, or check that it isn't muted."; pick = true; }
        else if (n.step == hum::NoMic) { head = L"No microphone found"; body = L"Connect one, such as earphones with a microphone, then try again. Or hum into your phone: the Google app can search for a song too."; }
        else if (n.step == hum::Blocked) { head = L"The microphone isn't available"; body = L"Another app may be using it, or Windows may not let desktop apps use it."; mics = pick = true; }
        else if (n.step == hum::Nothing) { head = L"No match this time"; body = L"Try the chorus, hum \u201Cda da da\u201D, and keep it up for the full 12 seconds."; }
        else { head = L"That didn't work"; body = wide(n.error); }
        say(head, 16, true, t.ink, 5); say(body, 13, false, t.soft, 14);
        if (pick) micRow();
        wide1(L"Try again", "hum", true);
        if (n.step == hum::Silent) wide1(L"Open Windows sound settings", "sound", false);
        if (mics) wide1(L"Microphone permission", "micsettings", false);
        if (n.step == hum::Broken) wide1(L"Change my key", "humkey", false);
        if (n.step != hum::NoMic) wide1(L"Hum in my browser instead", "humweb", false);
    }
    return at - 8 - y;
}
static float drawLoved(Graphics* g, const Theme& t, float y) {
    auto l = ai::loved();
    if (l.empty()) { float h = wrapped(g, L"Nothing here yet. When a song is right, choose Love it, and it's kept here.", 13, false, 20, y, W - 40, 4, t.soft); return h + 6; }
    for (size_t i = 0; i < l.size(); i++) {
        RectF c(16, y + i * 56, W - 32, 50);
        if (!g) continue;
        std::string id = "song:" + std::to_string(i), off = "unlove:" + std::to_string(i);
        box(*g, c, 16, hot == id ? t.fill2 : t.fill);
        text(*g, wide(l[i].title), 13.5f, true, RectF(c.X + 14, c.Y + 7, c.Width - 62, 19), t.ink); text(*g, wide(l[i].artist), 12, false, RectF(c.X + 14, c.Y + 26, c.Width - 62, 17), t.soft);
        RectF b(c.GetRight() - 40, c.Y + 9, 32, 32); hits.push_back({ b, off }); hits.push_back({ c, id }); // the button first, so it wins
        heart(*g, b.X + 16, b.Y + 16.5f, hot == off ? t.soft : t.lamp, hot != off);
    }
    return l.size() * 56.f - 6;
}
static SizeF panelSize(const ai::Now& n) {
    float h = 70, body = 0;
    if (view == Customise) { for (auto& r : rows) body += rowHeight(r); body += 34; }
    else if (view == Setup) body = drawSetup(nullptr, theme(), 0);
    else if (view == Humming) body = drawHum(nullptr, theme(), 0);
    else if (view == Loved) body = drawLoved(nullptr, theme(), 0);
    else { float c = songCard(nullptr, theme(), n, 0), k = hintCard(nullptr, theme(), hintFor(n), 0), o = othersCard(nullptr, theme(), n, 0); body = 56 + (c ? c + 10 : 0) + (o ? o + 10 : 0) + moodRows(n) + (k ? k + 10 : 0); }
    float foot = note.empty() ? 0 : 12 + ceilf(measure(wide(note), 12, false, W - 40).Height);
    float room = max(120.f, workHeight() - h - foot - 16);
    scrollMax = max(0.f, body - room);
    scroll = min(scroll, scrollMax);
    return SizeF(W, h + min(body, room) + foot + 16);
}
static void drawSettings(Graphics& g, const Theme& t, float w, float y) {
    for (auto& r : rows) {
        float h = rowHeight(r);
        if (!h) continue;
        std::string k = r.key, now = current(k);
        float x = 102, cw = w - x - 20;
        if (k == "position") {
            text(g, r.label, 13, false, RectF(20, y + 17, 80, 20), t.ink);
            box(g, RectF(x, y, 108, 52), 10, t.fill);
            int i = 0;
            for (auto p : { "top-left", "top-center", "top-right", "bottom-left", "bottom-center", "bottom-right" }) {
                RectF c(x + 4 + (i % 3) * 34, y + 4 + (i / 3) * 23, 31, 21); i++;
                std::string id = std::string("pos:") + p;
                box(g, c, 6, now == p ? t.ink : hot == id ? t.fill2 : t.fill);
                hits.push_back({ c, id });
            }
        } else if (isSlider(k)) {
            text(g, r.label, 13, false, RectF(20, y + 2, 80, 20), t.ink);
            Slider o = slider(k); float f = float(*o.value - o.low) / (o.high - o.low);
            box(g, RectF(x, y + 9, cw, 5), 2.5f, t.fill2);
            box(g, RectF(x, y + 9, 8 + (cw - 16) * f, 5), 2.5f, t.lamp);
            SolidBrush b(t.lamp); Pen edge(Color(70, 0, 0, 0), 1);
            g.FillEllipse(&b, x + (cw - 16) * f, y + 3.5f, 16.f, 16.f); g.DrawEllipse(&edge, x + (cw - 16) * f, y + 3.5f, 16.f, 16.f);
            hits.push_back({ RectF(x, y - 2, cw, 27), k });
        } else if (k == "accent") {
            text(g, r.label, 13, false, RectF(20, y + 4, 80, 20), t.ink);
            for (size_t i = 0; i < r.options.size(); i++) {
                RectF c(x + 2 + i * 36, y, 26, 26);
                SolidBrush b(rgba(lampOf(r.options[i].value), 1)); g.FillEllipse(&b, c);
                if (now == r.options[i].value) { Pen p(t.ink, 2); RectF o = c; o.Inflate(3, 3); g.DrawEllipse(&p, o); }
                hits.push_back({ c, "accent:" + std::string(r.options[i].value) });
            }
        } else {
            text(g, r.label, 13, false, RectF(20, y + 7, 80, 20), t.ink);
            box(g, RectF(x, y, cw, 33), 12, t.fill);
            float each = (cw - 6) / r.options.size();
            for (size_t i = 0; i < r.options.size(); i++) {
                RectF c(x + 3 + i * each, y + 3, each, 27);
                std::string id = k + ":" + r.options[i].value;
                bool on = now == r.options[i].value;
                if (on) box(g, c, 9, t.ink); else if (hot == id) box(g, c, 9, t.fill);
                text(g, r.options[i].label, 12.5f, on, c, on ? Color(255, t.tint.GetR(), t.tint.GetG(), t.tint.GetB()) : t.ink, Center);
                hits.push_back({ c, id });
            }
        }
        y += h;
    }
    RectF c(20, y, 96, 34);
    button(g, t, c, "reset"); text(g, L"Reset look", 13, false, c, t.ink, Center);
}
static void drawPanel(Graphics& g, const Theme& t, const ai::Now& n, SizeF size) {
    hits.clear();
    float w = size.Width, r = w - 16 - 34;
    button(g, t, RectF(r, 17, 34, 34), "more");
    { SolidBrush b(t.ink); for (int i = 0; i < 3; i++) g.FillEllipse(&b, r + 9.5f + i * 6, 32.5f, 3.f, 3.f); }
    r -= 41;
    if (view != Songs && view != Customise) {
        button(g, t, RectF(r, 17, 34, 34), "back");
        Pen p(t.ink, 2); p.SetStartCap(LineCapRound); p.SetEndCap(LineCapRound);
        g.DrawLine(&p, r + 19.5f, 28.f, r + 13.5f, 34.f); g.DrawLine(&p, r + 13.5f, 34.f, r + 19.5f, 40.f);
    } else {
        button(g, t, RectF(r, 17, 34, 34), "tune", true, view == Customise);
        Pen p(t.ink, 1.7f); p.SetStartCap(LineCapRound); p.SetEndCap(LineCapRound);
        float x = r + 7, y = 24;
        g.DrawLine(&p, x + 3, y + 6, x + 10, y + 6); g.DrawLine(&p, x + 15, y + 6, x + 17, y + 6); g.DrawEllipse(&p, x + 10.3f, y + 3.8f, 4.4f, 4.4f);
        g.DrawLine(&p, x + 3, y + 14, x + 5, y + 14); g.DrawLine(&p, x + 10, y + 14, x + 17, y + 14); g.DrawEllipse(&p, x + 5.3f, y + 11.8f, 4.4f, 4.4f);
    }
    if (view == Songs) {
        r -= 41;
        button(g, t, RectF(r, 17, 34, 34), "loved"); heart(g, r + 17, 34.5f, t.ink, false);
    }
    if (view != Songs) text(g, view == Setup ? L"AI" : view == Humming ? L"Hum a tune" : view == Loved ? L"Songs you love" : L"Customise", 18, true, RectF(20, 22, r - 26, 32), t.ink);
    else {
        text(g, L"MoodPod", 18, true, RectF(20, 13, r - 26, 32), t.ink);
        text(g, settings.source == "ai" && (ai::ready() || (settings.together && !ai::running() && !ai::ollamaApp().empty())) ? wide(settings.model) + L" on this PC" : L"Quick picks", 12.5f, false, RectF(20, 37, r - 24, 18), t.soft);
    }
    // Everything below the top bar scrolls inside its own area
    float foot = note.empty() ? 0 : 12 + ceilf(measure(wide(note), 12, false, w - 40).Height), top = 70, bottom = size.Height - 16 - foot;
    GraphicsState st = g.Save();
    g.SetClip(RectF(0, top - 3, w, bottom - top + 6), CombineModeIntersect);
    size_t first = hits.size();
    float y = top - scroll;
    if (view == Customise) drawSettings(g, t, w, y);
    else if (view == Setup) drawSetup(&g, t, y);
    else if (view == Humming) drawHum(&g, t, y);
    else if (view == Loved) drawLoved(&g, t, y);
    else {
        drawInput(g, t, y); y += 56;
        float c = songCard(&g, t, n, y);
        y += c ? c + 10 : 0;
        c = othersCard(&g, t, n, y); y += c ? c + 10 : 0;
        drawMoods(g, t, n, y);
        hintCard(&g, t, hintFor(n), y + moodRows(n) + 10);
    }
    g.Restore(st);
    g.Restore(st);
    for (size_t i = first; i < hits.size();) { // only what can be seen can be clicked
        RectF& h = hits[i].r;
        float a = max(h.Y, top - 3), b = min(h.GetBottom(), bottom + 3);
        if (b - a < 4) hits.erase(hits.begin() + i); else { h.Y = a; h.Height = b - a; i++; }
    }
    if (scrollMax > 0) { float all = bottom - top, len = all * all / (all + scrollMax); box(g, RectF(w - 8, top + (all - len) * scroll / scrollMax, 3, len), 1.5f, t.fill2); }
    if (!note.empty()) text(g, wide(note), 12, false, RectF(20, bottom + 12, w - 40, foot), t.soft, Left, true);
    focusRing(g, t);
}
// ---------- position ----------
static MONITORINFO monitorAt(int x, int y, float* dpi = nullptr) {
    HMONITOR m = MonitorFromPoint({ x, y }, MONITOR_DEFAULTTONEAREST);
    MONITORINFO i{}; i.cbSize = sizeof i; GetMonitorInfoW(m, &i);
    if (dpi) { UINT dx = 96, dy = 96; GetDpiForMonitor(m, MDT_EFFECTIVE_DPI, &dx, &dy); *dpi = dx / 96.f; }
    return i;
}
static void updateScale() {
    float d; monitorAt(settings.anchor.x, settings.anchor.y, &d);
    scale = d * (settings.look.size == "s" ? .88f : settings.look.size == "l" ? 1.18f : 1);
}
static float workHeight() { RECT w = monitorAt(settings.anchor.x, settings.anchor.y).rcWork; return (w.bottom - w.top) / scale - 40; }
static Anchor preset(const std::string& name, RECT w) {
    Anchor a; a.known = true;
    size_t dash = name.find('-'); a.v = name.substr(0, dash); a.h = name.substr(dash + 1);
    int gap = int(12 * scale);
    a.x = a.h == "left" ? w.left + gap : a.h == "right" ? w.right - gap : (w.left + w.right) / 2;
    a.y = a.v == "top" ? w.top + gap : w.bottom - gap;
    return a;
}
static void checkAnchor() { // back to the main screen if its screen was unplugged
    Anchor& a = settings.anchor;
    RECT w = monitorAt(a.x, a.y).rcWork;
    if (!a.known || a.x < w.left || a.x > w.right || a.y < w.top || a.y > w.bottom) a = preset("top-left", monitorAt(0, 0).rcWork);
    updateScale();
}
static RECT glassRect() { // on the screen
    const Anchor& a = settings.anchor;
    int w = int(roundf(glassW)), h = int(roundf(glassH)), x = a.h == "left" ? a.x : a.h == "right" ? a.x - w : a.x - w / 2, y = a.v == "top" ? a.y : a.y - h;
    return { x, y, x + w, y + h };
}

// ---------- frosted glass: a blurred picture of whatever is behind the window ----------
#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x11
#endif
static std::vector<DWORD> frost; static int frostW, frostH; static bool frostWorks;
struct Dib {
    HDC dc; HBITMAP bmp; HGDIOBJ old; DWORD* px = nullptr; int w, h;
    Dib(int w_, int h_) : w(w_), h(h_) {
        BITMAPINFO b{}; b.bmiHeader.biSize = sizeof b.bmiHeader; b.bmiHeader.biWidth = w; b.bmiHeader.biHeight = -h; b.bmiHeader.biPlanes = 1; b.bmiHeader.biBitCount = 32;
        dc = CreateCompatibleDC(nullptr); bmp = CreateDIBSection(dc, &b, DIB_RGB_COLORS, (void**)&px, nullptr, 0); old = SelectObject(dc, bmp);
    }
    ~Dib() { SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc); }
};
static bool hidden; // left out of screen captures right now?
static void hide(bool yes) {
    if (yes == hidden) return;
    hidden = yes; SetWindowDisplayAffinity(win, yes ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE);
    if (yes) { DwmFlush(); DwmFlush(); } // wait until the screen has been put together without it
}
// Windows must leave this window out of the picture behind it, or the glass would blur itself.
// That also hides it from screenshots, so it is only left out for the moment each picture takes.
static void glassTimer() { SetTimer(win, T_GLASS, settings.look.shots ? (isOpen ? 1000 : 2500) : isOpen ? 70 : 200, nullptr); }
static void applyGlass() {
    bool want = settings.look.glass == "frosted";
    DWORD got = 0; hidden = false;
    frostWorks = SetWindowDisplayAffinity(win, want ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE) && want && GetWindowDisplayAffinity(win, &got) && got == WDA_EXCLUDEFROMCAPTURE;
    hidden = frostWorks;
#ifdef MOODPOD_TEST
    if (getenv("MP_FROST")) frostWorks = hidden = want; // Wine cannot hide a window from capture
#endif
    frost.clear();
    if (frostWorks) glassTimer(); else KillTimer(win, T_GLASS);
}
static bool grabFrost(RECT r) { // true when the picture changed
    const int S = 4; // work at quarter size: cheaper, and smoother once blurred
    int w = max(1, int(r.right - r.left + S - 1) / S), h = max(1, int(r.bottom - r.top + S - 1) / S);
    Dib full(w * S, h * S);
    HDC screen = GetDC(nullptr);
    BOOL ok = full.px && BitBlt(full.dc, 0, 0, full.w, full.h, screen, r.left, r.top, SRCCOPY);
    ReleaseDC(nullptr, screen);
    if (!ok) return false;
    std::vector<DWORD> a(w * h), b(w * h);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        int c[3] = {};
        for (int j = 0; j < S; j++) for (int i = 0; i < S; i++) { DWORD p = full.px[(y * S + j) * full.w + x * S + i]; for (int k = 0; k < 3; k++) c[k] += p >> k * 8 & 255; }
        a[y * w + x] = c[0] / 16 | c[1] / 16 << 8 | c[2] / 16 << 16;
    }
    int R = max(1, int(5 * scale));
    auto pass = [&](std::vector<DWORD>& s, std::vector<DWORD>& d, int n, int lines, int step, int next) {
        for (int l = 0; l < lines; l++) {
            int c[3] = {}; auto at = [&](int i) { return s[l * next + min(max(i, 0), n - 1) * step]; };
            for (int i = -R; i <= R; i++) for (int k = 0; k < 3; k++) c[k] += at(i) >> k * 8 & 255;
            for (int i = 0; i < n; i++) {
                d[l * next + i * step] = c[0] / (2 * R + 1) | c[1] / (2 * R + 1) << 8 | c[2] / (2 * R + 1) << 16;
                DWORD in = at(i + R + 1), out = at(i - R);
                for (int k = 0; k < 3; k++) c[k] += int(in >> k * 8 & 255) - int(out >> k * 8 & 255);
            }
        }
    };
    for (int i = 0; i < 2; i++) { pass(a, b, w, h, 1, w); pass(b, a, h, w, w, 1); }
    for (auto& p : a) { // a little more colour, as real frosted glass has
        int c[3] = { int(p & 255), int(p >> 8 & 255), int(p >> 16 & 255) }, m = (c[0] + c[1] * 2 + c[2]) / 4;
        for (int& k : c) k = min(255, max(0, m + (k - m) * 13 / 10));
        p = c[0] | c[1] << 8 | c[2] << 16;
    }
    if (a == frost && w == frostW && h == frostH) return false;
    frost.swap(a); frostW = w; frostH = h;
    return true;
}
static void paintFrost(Bitmap& out, int w, int h) { // stretch it back smoothly
    BitmapData d; Rect all(0, 0, w, h);
    out.LockBits(&all, ImageLockModeWrite, PixelFormat32bppPARGB, &d);
    for (int y = 0; y < h; y++) {
        float fy = min(max((y + .5f) / 4 - .5f, 0.f), frostH - 1.f); int y0 = int(fy), y1 = min(y0 + 1, frostH - 1), v = int((fy - y0) * 256);
        DWORD* row = (DWORD*)((BYTE*)d.Scan0 + y * d.Stride);
        for (int x = 0; x < w; x++) {
            float fx = min(max((x + .5f) / 4 - .5f, 0.f), frostW - 1.f); int x0 = int(fx), x1 = min(x0 + 1, frostW - 1), u = int((fx - x0) * 256);
            DWORD p = 0xFF000000, q[4] = { frost[y0 * frostW + x0], frost[y0 * frostW + x1], frost[y1 * frostW + x0], frost[y1 * frostW + x1] };
            for (int s = 0; s < 24; s += 8) {
                int t = (q[0] >> s & 255) * (256 - u) + (q[1] >> s & 255) * u, b = (q[2] >> s & 255) * (256 - u) + (q[3] >> s & 255) * u;
                p |= DWORD((t * (256 - v) + b * v) >> 16) << s;
            }
            row[x] = p;
        }
    }
    out.UnlockBits(&d);
}
// ---------- putting a frame on the screen ----------
static void updateNote() {
    note = settings.look.glass == "frosted" && !frostWorks ? "Frosted glass needs Windows 10 version 2004 or later."
        : view == Customise && settings.source == "ai" ? "Free RAM: when the AI leaves memory after a song. Sooner frees RAM, but the next song takes longer." : "";
}
static void prepare(Graphics& g) {
    g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetTextRenderingHint(TextRenderingHintAntiAlias);
}
static void layer(Graphics& g, GraphicsPath& clip, int gw, int gh, float alpha, SizeF size, const std::function<void(Graphics&)>& draw) {
    if (alpha <= 0) return;
    // Content is drawn on its own sheet, faded, then cut to the shape of the glass
    Bitmap sheet(gw, gh, PixelFormat32bppPARGB);
    {
        Graphics c(&sheet); prepare(c);
        float x = (gw - size.Width * scale) / 2, y = settings.anchor.v == "top" ? 0 : gh - size.Height * scale;
        c.TranslateTransform(x, y); c.ScaleTransform(scale, scale);
        draw(c);
    }
    if (alpha < 1) {
        BitmapData d; Rect all(0, 0, gw, gh); int a = int(alpha * 256);
        sheet.LockBits(&all, ImageLockModeRead | ImageLockModeWrite, PixelFormat32bppPARGB, &d);
        for (int y = 0; y < gh; y++) { BYTE* p = (BYTE*)d.Scan0 + y * d.Stride; for (int x = 0; x < gw * 4; x++) p[x] = BYTE(p[x] * a >> 8); }
        sheet.UnlockBits(&d);
    }
    TextureBrush b(&sheet, WrapModeClamp);
    g.FillPath(&b, &clip);
}
static void render() {
    if (!visible) return;
    ai::Now v = ai::now();
    updateNote();
    Theme t = theme();
    RECT r = glassRect();
    if (drag.moving) { r = { drag.window.left, drag.window.top, drag.window.left + int(roundf(glassW)), drag.window.top + int(roundf(glassH)) }; }
    int gw = r.right - r.left, gh = r.bottom - r.top, pad = int(PAD * scale);
    Dib dib(gw + pad * 2, gh + pad * 2);
    if (!dib.px) return;
    {
        Bitmap bmp(dib.w, dib.h, dib.w * 4, PixelFormat32bppPARGB, (BYTE*)dib.px);
        Graphics g(&bmp); prepare(g);
        float rad = (20 + 8 * min(max(openness, 0.f), 1.f)) * scale;
        GraphicsPath shape; rounded(shape, RectF(0, 0, REAL(gw), REAL(gh)), rad);
        g.TranslateTransform(REAL(pad), REAL(pad));
        // Soft shadow, outside the glass only
        g.SetClip(&shape, CombineModeExclude);
        for (int i = 0; i < 9; i++) {
            float e = i * 1.3f * scale; GraphicsPath p; rounded(p, RectF(-e, -e + 2.5f * scale, gw + e * 2, gh + e * 2), rad + e);
            SolidBrush b(Color(7, 0, 0, 0)); g.FillPath(&b, &p);
        }
        g.ResetClip();
        if (frostWorks) {
            if (frost.empty() || animating || drag.moving) { hide(true); grabFrost(r); }
            if (!frost.empty()) { Bitmap f(gw, gh, PixelFormat32bppPARGB); paintFrost(f, gw, gh); TextureBrush b(&f, WrapModeClamp); g.FillPath(&b, &shape); }
        }
        SolidBrush tint(t.tint); g.FillPath(&tint, &shape);
        { // light falling on the glass
            LinearGradientBrush b(PointF(0, 0), PointF(gw * .26f, REAL(gh)), Color(0, 0, 0, 0), Color(0, 0, 0, 0));
            Color c[] = { Color(56, 255, 255, 255), Color(10, 255, 255, 255), Color(0, 255, 255, 255), Color(23, 255, 255, 255) }; REAL at[] = { 0, .32f, .6f, 1 };
            b.SetInterpolationColors(c, at, 4); b.SetWrapMode(WrapModeTileFlipXY); g.FillPath(&b, &shape);
        }
        layer(g, shape, gw, gh, 1 - openness * 3, pillSize(v), [&](Graphics& c) { drawPill(c, t, v); });
        SizeF ps = panelSize(v);
        layer(g, shape, gw, gh, min(1.f, (openness - .3f) / .6f), ps, [&](Graphics& c) { drawPanel(c, t, v, ps); });
        { // bright rim
            LinearGradientBrush b(PointF(0, 0), PointF(REAL(gw) * .7f, REAL(gh)), t.edge, t.edge);
            Color c[] = { t.edge, t.edge2, t.edge2, t.edge }; REAL at[] = { 0, .38f, .66f, 1 };
            b.SetInterpolationColors(c, at, 4); b.SetWrapMode(WrapModeTileFlipXY);
            float half = .6f * scale; GraphicsPath p; rounded(p, RectF(half, half, gw - half * 2, gh - half * 2), rad - half);
            Pen pen(&b, 1.2f * scale); g.DrawPath(&pen, &p);
        }
    }
    GdiFlush();
#ifdef MOODPOD_TEST
    if (const char* f = getenv("MP_FRAME")) { // the last frame, for the screenshots
        HANDLE h = CreateFileA(f, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, 0, nullptr); DWORD n; int head[2] = { dib.w, dib.h };
        WriteFile(h, head, 8, &n, nullptr); WriteFile(h, dib.px, dib.w * dib.h * 4, &n, nullptr); CloseHandle(h);
    }
#endif
    POINT at{ r.left - pad, r.top - pad }, zero{}; SIZE size{ dib.w, dib.h };
    BLENDFUNCTION blend{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(win, nullptr, &at, &size, dib.dc, &zero, 0, &blend, ULW_ALPHA);
}
// ---------- opening and closing ----------
static void retarget(bool animate) {
    ai::Now v = ai::now();
    updateNote();
    SizeF s = isOpen ? panelSize(v) : pillSize(v);
    float w = roundf(s.Width * scale), h = roundf(s.Height * scale);
    if (animate && visible && (fabsf(w - toW) > .5f || fabsf(h - toH) > .5f || openness != float(isOpen))) {
        fromW = glassW; fromH = glassH; fromO = openness; toW = w; toH = h;
        BOOL motion = TRUE; SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &motion, 0);
        if (motion) { animStart = GetTickCount64(); animating = true; SetTimer(win, T_ANIM, 10, nullptr); return; }
    }
    if (animating && fabsf(w - toW) < .5f && fabsf(h - toH) < .5f) return;
    glassW = toW = w; glassH = toH = h; openness = isOpen; animating = false;
    render();
}
static void step() {
    float t = min(1.f, (GetTickCount64() - animStart) / (isOpen ? 300.f : 230.f)), u = t - 1;
    float e = isOpen ? 1 + 1.9f * u * u * u + .9f * u * u : 1 + u * u * u; // opening overshoots slightly
    glassW = fromW + (toW - fromW) * e; glassH = fromH + (toH - fromH) * e;
    openness = fromO + (isOpen - fromO) * t;
    if (t >= 1) { if (frostWorks && settings.look.shots) SetTimer(win, T_GLASS, 60, nullptr); animating = false; glassW = toW; glassH = toH; openness = isOpen; KillTimer(win, T_ANIM); }
    render();
}
static void stopTyping() { typing = false; allSelected = false; KillTimer(win, T_CARET); }
static void startTyping() { // the one moment the island takes the keyboard
    typing = caretOn = true; focusKey.clear();
    SetForegroundWindow(win); SetFocus(win);
    UINT blink = GetCaretBlinkTime(); if (blink != INFINITE) SetTimer(win, T_CARET, blink, nullptr);
}
static void setOpen(bool open) {
    if (settings.look.shape == "panel") open = true;
    KillTimer(win, T_OPEN); KillTimer(win, T_LEAVE);
    if (open == isOpen) return;
    isOpen = open; hot.clear(); pressed.clear(); focusKey.clear(); scroll = 0;
    if (open) { view = Songs; ai::refresh(); } else { stopTyping(); if (view == Humming) hum::stop(); }
    if (frostWorks) glassTimer();
    retarget(true);
}
static bool pointerInside() { POINT p; GetCursorPos(&p); RECT r = glassRect(); return PtInRect(&r, p); }
static void leaveSoon(UINT ms = 450) { SetTimer(win, T_LEAVE, ms, nullptr); }
static void setVisible(bool yes) {
    visible = yes;
    if (yes) { checkAnchor(); retarget(false); ShowWindow(win, SW_SHOWNOACTIVATE); render(); } else { stopTyping(); hum::stop(); play::stop(); ShowWindow(win, SW_HIDE); }
}

// ---------- actions ----------
static void ask(const std::string& mood, bool wait = false) {
    if (mood.empty()) return;
    stopTyping(); scroll = 0; view = Songs; play::stop();
    ai::ask(mood, wait);
}
static void askTyped() {
    size_t a = typed.find_first_not_of(L' '), b = typed.find_last_not_of(L' ');
    if (a != std::wstring::npos) ask(narrow(typed.substr(a, b - a + 1)));
}
static bool launch(const std::wstring& what) { return INT_PTR(ShellExecuteW(nullptr, L"open", what.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32; }
static void listen(bool spotify) {
    ai::Now n = ai::now();
    std::wstring q = wide(net::encoded(n.song.artist + " " + n.song.title));
    if (!spotify) launch(L"https://music.youtube.com/search?q=" + q);
    else if (!launch(L"spotify:search:" + q)) launch(L"https://open.spotify.com/search/" + q); // no Spotify app
}
static bool humBusy() { auto s = hum::now().step; return view == Humming && (s == hum::Listening || s == hum::Matching); }
static bool humMoving() { return humBusy() || (view == Humming && hum::now().step == hum::Checking); }
static void show(View v) {
    if (view == Humming && v != Humming) hum::stop();
    view = v; stopTyping(); scroll = 0; focusKey.clear();
    if ((v == Setup && setup::working(setup::now())) || humMoving()) SetTimer(win, T_PULSE, 50, nullptr);
    retarget(true); render();
}
static void startHum() { play::stop(); if (hum::ready()) hum::start(win); else hum::check(win); show(Humming); }
static void micMenu();
static void preview() {
    ai::Now n = ai::now();
    if (play::playing()) play::stop();
    else if (!n.preview.empty() && play::start(win, n.preview)) SetTimer(win, T_PULSE, 50, nullptr);
    else if (!n.link.empty()) launch(wide(n.link)); // no preview, or no player: the song's own page
    render();
}
static void startOllama() {
    std::wstring app = ai::ollamaApp();
    if (app.empty() || !(settings.together ? ai::wakeOllama() : launch(app))) return show(Setup);
    ask(ai::now().mood, true);
}
static void changeLook(const std::string& k, const std::string& v) {
    Look& l = settings.look;
    if (k == "shape") l.shape = v; else if (k == "open") l.open = v; else if (k == "tint") l.tint = v; else if (k == "accent") l.accent = v;
    else if (k == "unload") settings.unload = v;
    else if (k == "source") settings.source = v;
    else if (k == "glass") { l.glass = v; applyGlass(); }
    else if (k == "shots") { l.shots = v == "1"; applyGlass(); }
    else if (k == "size") { l.size = v; updateScale(); }
    settings.save();
    if (k == "source" && v == "ai" && !ai::ready() && ai::ollamaApp().empty()) return show(Setup);
    retarget(k != "size"); render();
}
static void slideTo(float x) { // x in panel units
    Slider o = slider(pressed);
    for (auto& h : hits) if (h.id == pressed) *o.value = int(roundf(o.low + (o.high - o.low) * min(1.f, max(0.f, (x - h.r.X - 8) / (h.r.Width - 16)))));
    play::setVolume(); render();
}
static bool autostart(int change = -1) {
    HKEY k; bool on = false; wchar_t path[MAX_PATH]; GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring want = L"\"" + std::wstring(path) + L"\"";
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, nullptr, 0, KEY_READ | KEY_WRITE, nullptr, &k, nullptr)) return false;
    if (change == 1) RegSetValueExW(k, L"MoodPod", 0, REG_SZ, (const BYTE*)want.c_str(), DWORD((want.size() + 1) * 2));
    if (change == 0) RegDeleteValueW(k, L"MoodPod");
    wchar_t have[600] = L""; DWORD n = sizeof have - 2;
    on = !RegQueryValueExW(k, L"MoodPod", nullptr, nullptr, (BYTE*)have, &n) && want == have;
    RegCloseKey(k);
    return on;
}
struct Item { int id; std::wstring text; bool on = false; };
static HMENU menuOf(const std::vector<Item>& items) {
    HMENU m = CreatePopupMenu();
    for (auto& i : items) AppendMenuW(m, i.id ? MF_STRING | (i.on ? MF_CHECKED : 0) : MF_SEPARATOR, i.id, i.text.c_str());
    return m;
}
static int popup(HMENU m) {
    POINT p; GetCursorPos(&p);
    inMenu = true;
    SetForegroundWindow(win); // so the menu closes when the user clicks elsewhere
    int r = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, win, nullptr);
    PostMessageW(win, WM_NULL, 0, 0);
    DestroyMenu(m);
    inMenu = false; leaveSoon();
    return r;
}
static std::vector<Item> modelItems(const std::vector<ai::Model>& list) {
    std::vector<Item> v; int i = 0;
    for (auto& m : list) { wchar_t gb[32]; swprintf(gb, 32, L"\t%.1f GB", m.gb); v.push_back({ M_MODEL + i++, wide(m.name) + gb, ai::sameModel(m.name, settings.model) }); }
    return v;
}
static void pickModel(int r, const std::vector<ai::Model>& list) {
    if (r < M_MODEL || r - M_MODEL >= int(list.size())) return;
    std::string n = list[r - M_MODEL].name; size_t c = n.rfind(":latest");
    settings.model = c == std::string::npos ? n : n.substr(0, c); settings.save();
    settings.source = "ai"; settings.save();
    retarget(true); render();
}
static void trayIcon(DWORD what);
static void micMenu() {
    auto v = hum::mics(); std::string now = hum::micName(); std::vector<Item> items; bool marked = false;
    for (size_t i = 0; i < v.size(); i++) { bool on = !marked && v[i] == now; marked = marked || on; items.push_back({ int(M_MIC + i), wide(v[i]), on }); }
    if (v.empty()) items.push_back({ M_MIC - 1, L"No microphone found" });
    int r = popup(menuOf(items));
    if (r < M_MIC || r - M_MIC >= int(v.size())) return;
    hum::useMic(v[r - M_MIC]); startHum(); leaveSoon(15000); // the menu may have taken the pointer off the island
}
static void mainMenu() {
    bool starts = autostart(); auto list = ai::models();
    HMENU m = menuOf({ { M_TOGGLE, visible ? L"Hide island" : L"Show island" }, { M_CUSTOMISE, L"Customise\u2026" }, { M_SETUP, L"Set up AI\u2026" }, { M_FORGET, L"Clear taste history\u2026" }, { 0, L"" },
        { M_CHECK, L"Check songs and show covers online", settings.check },
        { M_PINNED, L"Keep on top", settings.pinned }, { M_AUTOSTART, L"Start with Windows", starts }, { 0, L"" }, { M_QUIT, L"Quit" } });
    if (ai::ready()) DeleteMenu(m, M_SETUP, MF_BYCOMMAND);
    if (!ai::ollamaApp().empty()) InsertMenuW(m, M_AUTOSTART, MF_BYCOMMAND | MF_STRING | (settings.together ? MF_CHECKED : 0), M_TOGETHER, L"Start and quit Ollama with MoodPod");
    if (!hum::on) InsertMenuW(m, M_FORGET, MF_BYCOMMAND | MF_STRING, M_HUM, L"Find a song by humming (website)");
    if (hum::ready()) InsertMenuW(m, M_FORGET, MF_BYCOMMAND | MF_STRING, M_KEY, L"Remove my humming key");
    if (!list.empty()) InsertMenuW(m, 2, MF_BYPOSITION | MF_POPUP, UINT_PTR(menuOf(modelItems(list))), L"AI model"); // destroyed with its parent
    int r = popup(m);
    switch (r) {
    case M_TOGGLE: setVisible(!visible); break;
    case M_CUSTOMISE: if (!visible) setVisible(true); setOpen(true); stopTyping(); view = Customise; scroll = 0; retarget(true); break;
    case M_SETUP: if (!visible) setVisible(true); setOpen(true); show(Setup); break;
    case M_KEY: hum::save({}); render(); break;
    case M_HUM: launch(L"https://aha-music.com/humming-song-finder"); break;
    case M_CHECK: settings.check = !settings.check; settings.save(); break;
    case M_FORGET: inMenu = true; if (MessageBoxW(win, L"Forget every song you loved, rejected or were given?", APP_NAME, MB_OKCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2) == IDOK) ai::forgetTaste(); inMenu = false; leaveSoon(); break;
    case M_PINNED: settings.pinned = !settings.pinned; settings.save(); SetWindowPos(win, settings.pinned ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); break;
    case M_AUTOSTART: autostart(!starts); break;
    case M_TOGETHER: settings.together = !settings.together; settings.save(); render(); break;
    case M_QUIT: {
        bool busy = setup::working(setup::now()); ai::cancel();
        ShowWindow(win, SW_HIDE); trayIcon(NIM_DELETE);
        if (settings.together && !busy) ai::quitOllama();
        DestroyWindow(win); break;
    }
    default: pickModel(r, list);
    }
}
static void activate(const std::string& id) {
    size_t c = id.find(':');
    std::string k = id.substr(0, c), v = c == std::string::npos ? "" : id.substr(c + 1);
    if (k == "mood") return ask(moods[atoi(v.c_str())].text);
    if (k == "go") return askTyped();
    if (k == "another") { ai::Now n = ai::now(); return n.hummed ? startHum() : ask(n.mood.empty() ? moods[0].text : n.mood); }
    if (k == "cancel") return ai::cancel();
    if (k == "spotify" || k == "youtube") return listen(k == "spotify");
    if (k == "love" || k == "nope") return ai::judge(k == "love" ? 1 : -1);
    if (k == "apple") { launch(wide(ai::now().link)); return; }
    if (k == "cover") return preview();
    if (k == "loved") return show(Loved);
    if (k == "hum") return startHum();
    if (k == "humdone") return hum::finish();
    if (k == "humweb") { show(Songs); launch(L"https://aha-music.com/humming-song-finder"); return; } // let go of the microphone first
    if (k == "mics") return micMenu();
    if (k == "sound") { launch(L"ms-settings:sound"); return; }
    if (k == "humkey") return openKeys(win);
    if (k == "micsettings") { launch(L"ms-settings:privacy-microphone"); return; }
    if (k == "support") { launch(L"https://findahelpline.com"); return; }
    if (k == "clear") { typed.clear(); caret = 0; allSelected = false; return ai::clear(); }
    if (k == "other") { auto n = ai::now(); size_t i = atoi(v.c_str()); if (i >= n.others.size()) return; std::vector<ai::Song> l = { n.others[i] }; ai::Song first = n.song; for (size_t j = 0; j < n.others.size(); j++) if (j != i) l.push_back(n.others[j]); l.insert(l.begin() + 1, first); play::stop(); return ai::show(l, true); }
    if (k == "song" || k == "unlove") { auto l = ai::loved(); size_t i = atoi(v.c_str()); if (i >= l.size()) return; if (k == "unlove") return ai::unlove(l[i].id()); play::stop(); show(Songs); return ai::show({ l[i] }, false); }
    if (k == "startollama") return startOllama();
    if (k == "setup") return show(Setup);
    if (k == "back") return show(Songs);
    if (k == "setupgo") { setup::start(win); return show(Setup); }
    if (k == "setupstop") { setup::cancel(); return show(Songs); }
    if (k == "setupdone") { if (!setup::working(setup::now())) setup::cancel(); return show(Songs); }
    if (k == "setupno") { settings.offer = false; settings.save(); return show(Songs); }
    if (k == "more") return mainMenu();
    if (k == "input") startTyping();
    else if (k == "tune") return show(view == Customise ? Songs : Customise);
    else if (k == "reset") { settings.look = Look(); updateScale(); settings.anchor = preset("top-left", monitorAt(settings.anchor.x, settings.anchor.y).rcWork); applyGlass(); settings.save(); retarget(false); }
    else if (k == "pos") { settings.anchor = preset(v, monitorAt(settings.anchor.x, settings.anchor.y).rcWork); settings.save(); }
    else if (!isSlider(k)) return changeLook(k, v);
    render();
}

// ---------- typing ----------
static void insert(const std::wstring& s) {
    if (allSelected) { typed.clear(); caret = 0; allSelected = false; }
    for (wchar_t c : s) if (typed.size() < 200 && c != 127) typed.insert(typed.begin() + caret++, c < 32 ? L' ' : c);
}
static size_t before(size_t i, bool word) {
    if (word) { while (i && typed[i - 1] == L' ') i--; while (i && typed[i - 1] != L' ') i--; return i; }
    if (i) i--;
    if (i && typed[i] >= 0xDC00 && typed[i] < 0xE000) i--; // an emoji is two units long
    return i;
}
static size_t after(size_t i) { if (i < typed.size()) i++; if (i < typed.size() && typed[i] >= 0xDC00 && typed[i] < 0xE000) i++; return i; }
static bool editKey(WPARAM w) { // true when the key was used
    bool ctrl = GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_MENU) >= 0;
    if (w == VK_RETURN) { askTyped(); return true; }
    if (w == VK_BACK || w == VK_DELETE) {
        size_t a = w == VK_BACK ? before(caret, ctrl) : caret, b = w == VK_BACK ? caret : after(caret);
        if (allSelected) { a = 0; b = typed.size(); }
        typed.erase(a, b - a); caret = a;
    } else if (w == VK_LEFT) caret = allSelected ? 0 : before(caret, ctrl);
    else if (w == VK_RIGHT) caret = allSelected ? typed.size() : after(caret);
    else if (w == VK_HOME) caret = 0;
    else if (w == VK_END) caret = typed.size();
    else if (ctrl && w == 'A') { allSelected = !typed.empty(); caret = typed.size(); render(); return true; }
    else if (ctrl && w == 'V') {
        if (OpenClipboard(win)) {
            if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) if (auto* s = (const wchar_t*)GlobalLock(h)) { insert(std::wstring(s, wcsnlen(s, 200))); GlobalUnlock(h); }
            CloseClipboard();
        }
    } else return false;
    allSelected = false; caretOn = true; render();
    return true;
}

static PointF inPanel(LPARAM l) { // window position -> panel units
    float x = GET_X_LPARAM(l) - int(PAD * scale), y = GET_Y_LPARAM(l) - int(PAD * scale);
    return PointF(x / scale, y / scale);
}
static std::string hitAt(PointF p) {
    if (isOpen && !animating) for (auto& h : hits) if (h.r.Contains(p)) return h.id;
    return "";
}
static void drop() { // settle after a drag: remember which side of the screen it is on
    RECT g = drag.window;
    int w = int(glassW), h = int(glassH), mx = g.left + w / 2, my = g.top + h / 2;
    RECT k = monitorAt(mx, my).rcWork;
    float f = float(mx - k.left) / (k.right - k.left);
    std::string side = f < .36f ? "left" : f > .64f ? "right" : "center", v = my < (k.top + k.bottom) / 2 ? "top" : "bottom";
    Anchor a; a.known = true; a.h = side; a.v = v;
    a.x = side == "left" ? g.left : side == "right" ? g.left + w : mx; a.y = v == "top" ? g.top : g.top + h;
    settings.anchor = a; updateScale();
    Anchor s = preset(v + "-" + side, k); // tidy up when dropped near an edge or the middle
    if (abs(a.x - s.x) < 26 * scale) a.x = s.x;
    if (abs(a.y - s.y) < 26 * scale) a.y = s.y;
    a.x = min(max(a.x, int(k.left)), int(k.right)); a.y = min(max(a.y, int(k.top)), int(k.bottom));
    settings.anchor = a; settings.save();
}

static UINT taskbarCreated;
static void trayIcon(DWORD what) {
    NOTIFYICONDATAW n{}; n.cbSize = sizeof n; n.hWnd = win; n.uID = 1; n.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP; n.uCallbackMessage = WM_TRAY;
    n.hIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
    lstrcpyW(n.szTip, APP_NAME);
    Shell_NotifyIconW(what, &n);
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == taskbarCreated && m) { trayIcon(NIM_ADD); return 0; }
#ifdef MOODPOD_TEST
    if (m == WM_APP + 50) { // press the button named in $MP_PRESS, if it is on the screen
        char id[64] = ""; if (FILE* f = fopen(getenv("MP_PRESS"), "r")) { if (!fgets(id, 64, f)) id[0] = 0; fclose(f); }
        if (!isOpen) setOpen(true);
        KillTimer(h, T_LEAVE);
        if (!strcmp(id, "quit")) { if (settings.together) ai::quitOllama(); DestroyWindow(h); return 1; }
        if (!strcmp(id, "together")) { settings.together = !settings.together; settings.save(); return 1; }
        for (auto& i : hits) if (i.id == id) { activate(id); return 1; }
        return 0;
    }
#endif
    switch (m) {
    case WM_TIMER:
        if (w == play::TIDY) { KillTimer(h, w); if (!play::playing()) play::tidy(); }
        else if (w == T_ANIM) { if (animating) step(); else KillTimer(h, T_ANIM); }
        else if (w == T_OPEN) { KillTimer(h, T_OPEN); if (pointerInside() && !drag.down) setOpen(true); }
        else if (w == T_LEAVE) { if (inMenu || drag.down || typing || keysOpen() || (isOpen && humBusy()) || (ai::now().state == ai::Busy && GetForegroundWindow() == h)) return 0; KillTimer(h, T_LEAVE); if ((view != Customise || !isOpen) && !pointerInside()) setOpen(false); }
        else if (w == T_PULSE) { bool moving = play::playing() || (isOpen && ((view == Setup && setup::working(setup::now())) || humMoving())); if (ai::now().state != ai::Busy && !moving) KillTimer(h, T_PULSE); if (!animating) render(); }
        else if (w == T_CARET) { caretOn = !caretOn; if (!animating) render(); }
        else if (w == T_GLASS && visible && !animating && !drag.moving) {
            glassTimer(); hide(true); bool changed = grabFrost(glassRect());
            if (settings.look.shots) hide(false);
            if (changed) render();
        }
        return 0;
    case WM_PLAY_READY: if (play::ready(w)) return 0; w = 1; [[fallthrough]]; // it cannot be played, so open its page
    case WM_PLAY_END: play::stop(); if (w) { ai::Now n = ai::now(); if (!n.link.empty()) launch(wide(n.link)); } render(); return 0;
    case WM_KEY_SAVED: if (!visible) setVisible(true); setOpen(true); startHum(); return 0;
    case WM_AI: {
        if (view == Humming && hum::now().step == hum::Found) show(Songs);
        static ai::State was = ai::Idle;
        ai::State now = ai::now().state;
        if (now == ai::Busy) SetTimer(h, T_PULSE, 50, nullptr);
        else if (was == ai::Busy && now != ai::Idle && visible && !isOpen) { // show the answer, unless a game or a presentation fills the screen
            QUERY_USER_NOTIFICATION_STATE q;
            if (SUCCEEDED(SHQueryUserNotificationState(&q)) && q == QUNS_ACCEPTS_NOTIFICATIONS) { setOpen(true); leaveSoon(8000); }
        } else if (was == ai::Busy && now != ai::Idle && isOpen && !pointerInside()) leaveSoon(8000);
        was = now;
        static setup::Step before = setup::Offer; setup::Step step = setup::now().step;
        if (step != before && (step == setup::Finished || step == setup::Broken) && visible && !isOpen) { setOpen(true); show(Setup); leaveSoon(12000); }
        before = step;
        retarget(true); if (!animating) render();
        return 0;
    }
    case WM_SHOW_ISLAND: if (!visible) setVisible(true); setOpen(true); retarget(true); SetTimer(h, T_LEAVE, 4000, nullptr); return 0;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE; // using the island never interrupts what the user is typing in
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT t{ sizeof t, TME_LEAVE, h, 0 }; TrackMouseEvent(&t);
        if (drag.down) {
            POINT p; GetCursorPos(&p);
            int dx = p.x - drag.cursor.x, dy = p.y - drag.cursor.y;
            if (!drag.moving && abs(dx) + abs(dy) > 6 * scale && !animating) drag.moving = true;
            if (drag.moving) { RECT g = glassRect(); drag.window = { g.left + dx, g.top + dy, g.right + dx, g.bottom + dy }; render(); }
            return 0;
        }
        PointF p = inPanel(l);
        if (isSlider(pressed)) { slideTo(p.X); return 0; }
        std::string now = hitAt(p);
        if (now != hot) { hot = now; render(); }
        if (!isOpen && settings.look.open == "hover") SetTimer(h, T_OPEN, 130, nullptr);
        return 0;
    }
    case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr, !isOpen || !hot.empty() ? IDC_HAND : IDC_ARROW)); return TRUE;
    case WM_MOUSELEAVE: KillTimer(h, T_OPEN); if (!hot.empty()) { hot.clear(); render(); } leaveSoon(); return 0;
    case WM_LBUTTONDOWN: {
        SetCapture(h); focusKey.clear();
        PointF p = inPanel(l);
        pressed = hitAt(p);
        if (pressed != "input" && typing) stopTyping();
        if (pressed.empty()) { drag.down = true; drag.moving = false; GetCursorPos(&drag.cursor); KillTimer(h, T_OPEN); }
        else if (isSlider(pressed)) slideTo(p.X);
        else render();
        return 0;
    }
    case WM_LBUTTONUP: {
        bool moved = drag.moving, tapped = drag.down && !moved;
        std::string was = pressed;
        if (moved) drop();
        drag.down = drag.moving = false; pressed.clear();
        ReleaseCapture();
        if (moved) { retarget(false); render(); leaveSoon(); }
        else if (tapped && !isOpen) setOpen(true);
        else if (isSlider(was)) settings.save();
        else if (!was.empty() && was == hitAt(inPanel(l))) activate(was);
        else render();
        return 0;
    }
    case WM_CAPTURECHANGED: if (drag.down) { drag.down = drag.moving = false; render(); } return 0;
    case WM_RBUTTONUP: mainMenu(); return 0;
    case WM_MOUSEWHEEL: if (isOpen && scrollMax > 0) { scroll = min(scrollMax, max(0.f, scroll - GET_WHEEL_DELTA_WPARAM(w) * .6f)); render(); } return 0;
    case WM_KEYDOWN: {
        if (w == VK_ESCAPE) { stopTyping(); if (view != Songs) show(Songs); else if (isOpen && settings.look.shape != "panel") setOpen(false); else render(); return 0; }
        if (isOpen && typing && editKey(w)) return 0;
        if (w == VK_TAB && typing) stopTyping();
        if (!isOpen) { if (w == VK_RETURN || w == VK_SPACE || w == VK_TAB) setOpen(true); return 0; }
        if (hits.empty()) return 0;
        int n = int(hits.size()), at = -1;
        for (int i = 0; i < n; i++) if (hits[i].id == focusKey) at = i;
        if (isSlider(focusKey) && (w == VK_LEFT || w == VK_RIGHT)) { Slider o = slider(focusKey); *o.value = min(o.high, max(o.low, *o.value + (w == VK_RIGHT ? 5 : -5))); play::setVolume(); settings.save(); render(); return 0; }
        if (w == VK_TAB || w == VK_RIGHT || w == VK_LEFT) {
            bool back = w == VK_LEFT || (w == VK_TAB && GetKeyState(VK_SHIFT) < 0);
            focusKey = hits[at < 0 ? (back ? n - 1 : 0) : (at + (back ? n - 1 : 1)) % n].id; render();
        }
        if ((w == VK_RETURN || w == VK_SPACE) && at >= 0) activate(focusKey);
        return 0;
    }
    case WM_CHAR: // typing anywhere on the open island goes to the mood box
        if (w < 32 || w == 127 || !isOpen || view != Songs || (w == L' ' && !typing)) return 0;
        if (!typing) startTyping();
        insert(std::wstring(1, wchar_t(w))); caretOn = true; render(); return 0;
    case WM_KILLFOCUS:
#ifdef MOODPOD_TEST
        if (getenv("MP_KEEPFOCUS")) return 0; // Wine takes the focus back from windows like this one
#endif
        focusKey.clear(); stopTyping(); render(); leaveSoon(); return 0;
    case WM_HOTKEY: // open ready to type; press again to put it away
        if (visible && isOpen && typing) { stopTyping(); setOpen(false); render(); return 0; }
        if (!visible) setVisible(true);
        setOpen(true); if (view != Songs) show(Songs);
        startTyping(); allSelected = !typed.empty(); render(); return 0;
    case WM_TRAY: if (l == WM_LBUTTONUP) setVisible(!visible); else if (l == WM_RBUTTONUP) mainMenu(); return 0;
    case WM_DISPLAYCHANGE: case WM_DPICHANGED: case WM_SETTINGCHANGE: checkAnchor(); retarget(false); render(); return 0;
    case WM_DESTROY: hum::stop(); play::stop(); trayIcon(NIM_DELETE); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    CreateMutexW(nullptr, TRUE, L"MoodPodIslandRunning");
    if (GetLastError() == ERROR_ALREADY_EXISTS) { // bring the running one forward instead
        if (HWND other = FindWindowW(L"MoodPodIsland", nullptr)) PostMessageW(other, WM_SHOW_ISLAND, 0, 0);
        return 0;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ULONG_PTR token; GdiplusStartupInput start; GdiplusStartup(&token, &start, nullptr);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); // the preview player needs it
    bool known = settings.load();

    WNDCLASSW c{}; c.lpfnWndProc = proc; c.hInstance = inst; c.lpszClassName = L"MoodPodIsland"; c.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    RegisterClassW(&c);
    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    win = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | (settings.pinned ? WS_EX_TOPMOST : 0), L"MoodPodIsland", APP_NAME, WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr);
    if (!win) return 1;
    trayIcon(NIM_ADD);
    RegisterHotKey(win, 1, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'M');
    checkAnchor(); applyGlass();
    ai::start(win); ai::refresh(); play::tidy();
    isOpen = settings.look.shape == "panel";
    setVisible(true);
    if (!known) { settings.save(); setOpen(true); leaveSoon(20000); } // the first time, show what it does

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (keysMessage(m)) continue;
        TranslateMessage(&m); DispatchMessageW(&m);
    }
    ExitProcess(0); // a request still running holds nothing that needs saving
}
