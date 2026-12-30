// viewer.cpp — live window for the CrowdLess Belgrade pedestrian simulator (raylib).
//
//   ./build/crowdless_viewer configs/baseline.yaml          city: streets, attractions, every pedestrian
//   ./build/crowdless_viewer configs/validation_circle.yaml our ORCA on the RVO2 circle example
//
// Options:
//   --focus LAT LON WIDTH_M   start zoomed on a point, showing WIDTH_M meters across
//   --theme plan|dark|light   start theme (default plan: a site-plan drawing; T switches at run time)
//   --size W H                window size in pixels (default 1440 x 900)
//   --follow N                select agent number N (in spawn order) and follow it
//   --screenshot F.png --at S run to S simulated seconds, save a screenshot, quit
//
// Controls: SPACE pause · UP/DOWN speed · wheel or +/- zoom · drag to pan · click a pedestrian
//           to see its route (F follows it) · click an attraction or the mini-map to fly there ·
//           D density · L labels · T theme · M mini-map · H hide panels · R reset view · ESC quit
//
// The map under the pedestrians (buildings, parks, water, trees) comes from data/processed/areas.csv
// (src/prepare_data.py areas ..., see data/README.md); without it only streets and street trees are drawn.
//
// Nothing here changes the simulation: the same CitySim / CrowdSim code runs as in `crowdless run`.
#include <raylib.h>
#include <rlgl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "basemap.hpp"
#include "city.hpp"
#include "validation.hpp"

using namespace cm;

#ifndef CROWDLESS_ASSETS_DIR
#define CROWDLESS_ASSETS_DIR "assets"
#endif

namespace {

// ================================================================ colors
struct Theme {
    const char* name = "plan";
    bool dark = false, plan = false, glow = false;
    Color bg, ink, muted, faint, panel, border, chip, shadow;
    Color street_minor, street_major, street_ped, street_foot, casing, sidewalk;
    Color tourist, local, mint, terra, accent, entry;
    Color ramp[4];        // street density colors at 0.15, 0.5, 1.0 and 1.6 pedestrians / m2
    BasemapColors map;
    float radius = 12;    // corner radius of the panels
};

// Site plan: the look of architectural drawings (paper, white buildings with shadows, sage greens,
// light water, warm pink pedestrian paving, rose / terracotta accents).
Theme plan_theme() {
    Theme t;
    t.name = "plan";
    t.plan = true;
    t.bg = {243, 241, 236, 255};
    t.ink = {56, 50, 46, 255};
    t.muted = {124, 114, 107, 255};
    t.faint = {168, 160, 153, 255};
    t.panel = {252, 251, 248, 255};
    t.border = {56, 50, 46, 36};
    t.chip = {56, 50, 46, 12};
    t.shadow = {60, 40, 30, 9};
    t.street_minor = {224, 222, 218, 255};
    t.street_major = {214, 212, 208, 255};
    t.street_ped = {238, 216, 205, 255};
    t.street_foot = {233, 224, 212, 255};
    t.casing = {192, 187, 181, 255};
    t.sidewalk = {251, 250, 247, 255};
    t.tourist = {196, 72, 66, 255};
    t.local = {58, 98, 136, 255};
    t.mint = {139, 164, 112, 255};
    t.terra = {190, 84, 62, 255};
    t.accent = {200, 52, 52, 255};
    t.entry = {104, 94, 88, 255};
    t.ramp[0] = {236, 200, 186, 255};
    t.ramp[1] = {218, 146, 122, 255};
    t.ramp[2] = {190, 84, 62, 255};
    t.ramp[3] = {112, 40, 42, 255};
    t.map = {{178, 210, 224, 255}, {128, 170, 194, 255}, {219, 225, 197, 255}, {198, 210, 170, 255},
             {239, 228, 218, 255}, {255, 255, 255, 255}, {146, 139, 133, 255}, {214, 209, 204, 255},
             {170, 182, 122, 205}, {234, 231, 227, 255}};
    t.map.shadow = {226, 222, 217, 255};
    t.radius = 4;
    return t;
}

Theme dark_theme() {
    Theme t;
    t.name = "dark";
    t.dark = true;
    t.glow = true;
    t.bg = {10, 20, 18, 255};
    t.ink = {232, 244, 238, 255};
    t.muted = {146, 170, 160, 255};
    t.faint = {92, 116, 107, 255};
    t.panel = {15, 29, 25, 236};
    t.border = {255, 255, 255, 20};
    t.chip = {255, 255, 255, 16};
    t.shadow = {0, 0, 0, 40};
    t.street_minor = {44, 63, 57, 255};
    t.street_major = {70, 93, 85, 255};
    t.street_ped = {50, 98, 81, 255};
    t.street_foot = {33, 50, 45, 255};
    t.casing = {6, 14, 12, 255};
    t.sidewalk = {36, 52, 47, 255};
    t.tourist = {255, 125, 92, 255};
    t.local = {92, 178, 255, 255};
    t.mint = {74, 201, 145, 255};
    t.terra = {236, 88, 62, 255};
    t.accent = {255, 214, 102, 255};
    t.entry = {170, 190, 182, 255};
    t.ramp[0] = {46, 178, 140, 255};
    t.ramp[1] = {242, 193, 78, 255};
    t.ramp[2] = {242, 130, 58, 255};
    t.ramp[3] = {228, 62, 58, 255};
    t.map = {{14, 36, 46, 255}, {28, 66, 80, 255}, {18, 40, 33, 255}, {16, 44, 34, 255},
             {26, 38, 35, 255}, {30, 44, 40, 255}, {58, 78, 72, 255}, {150, 150, 150, 255},
             {58, 112, 82, 190}, {160, 160, 160, 255}};
    t.radius = 12;
    return t;
}

Theme light_theme() {   // the original CrowdLess palette (mint, ink green, terracotta)
    Theme t;
    t.name = "light";
    t.bg = {243, 250, 246, 255};
    t.ink = {0, 61, 46, 255};
    t.muted = {82, 120, 105, 255};
    t.faint = {140, 166, 155, 255};
    t.panel = {255, 255, 255, 240};
    t.border = {0, 61, 46, 30};
    t.chip = {0, 61, 46, 14};
    t.shadow = {0, 40, 30, 14};
    t.street_minor = {210, 223, 217, 255};
    t.street_major = {188, 205, 197, 255};
    t.street_ped = {174, 220, 196, 255};
    t.street_foot = {222, 232, 227, 255};
    t.casing = {176, 196, 187, 255};
    t.sidewalk = {250, 253, 251, 255};
    t.tourist = {214, 84, 56, 255};
    t.local = {36, 112, 210, 255};
    t.mint = {52, 160, 115, 255};
    t.terra = {200, 85, 61, 255};
    t.accent = {214, 140, 20, 255};
    t.entry = {82, 120, 105, 255};
    t.ramp[0] = {46, 178, 140, 255};
    t.ramp[1] = {242, 193, 78, 255};
    t.ramp[2] = {242, 130, 58, 255};
    t.ramp[3] = {228, 62, 58, 255};
    t.map = {{190, 222, 236, 255}, {140, 190, 212, 255}, {214, 236, 220, 255}, {196, 226, 205, 255},
             {232, 240, 236, 255}, {255, 255, 255, 255}, {165, 188, 178, 255}, {222, 230, 226, 255},
             {112, 176, 136, 200}, {226, 233, 229, 255}};
    t.radius = 12;
    return t;
}

Theme theme_by_name(const std::string& n) { return n == "dark" ? dark_theme() : n == "light" ? light_theme() : plan_theme(); }
Theme next_theme(const Theme& t) {
    return std::string(t.name) == "plan" ? dark_theme() : std::string(t.name) == "dark" ? light_theme() : plan_theme();
}

Color mix(Color a, Color b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    auto m = [t](unsigned char x, unsigned char y) { return static_cast<unsigned char>(x + (y - x) * t); };
    return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), m(a.a, b.a)};
}
Color alpha(Color c, float a) {
    c.a = static_cast<unsigned char>(255.0f * std::clamp(a, 0.0f, 1.0f));
    return c;
}

// Pedestrians per m2 -> color (ramp of the current theme). Stops follow the Weidmann curve: below
// ~0.5/m2 walking is free, around 1/m2 people slow down noticeably, above ~1.5/m2 it is a crowd.
Color g_ramp[4];
Color density_color(double rho, Color base) {
    static const float at[] = {0.15f, 0.5f, 1.0f, 1.6f};
    float r = static_cast<float>(rho);
    if (r <= at[0]) return mix(base, g_ramp[0], r / at[0]);
    for (int i = 1; i < 4; ++i)
        if (r <= at[i]) return mix(g_ramp[i - 1], g_ramp[i], (r - at[i - 1]) / (at[i] - at[i - 1]));
    return g_ramp[3];
}
Color occupancy_color(double x, const Theme& th) {   // attraction fill ratio: green -> warm -> red
    const Color mid = th.plan ? th.ramp[1] : Color{242, 193, 78, 255};
    float f = static_cast<float>(x);
    return f < 0.6f ? mix(th.mint, mid, f / 0.6f) : mix(mid, th.terra, (f - 0.6f) / 0.4f);
}

Vector2 screen(const Vec2& p) { return {static_cast<float>(p.x), static_cast<float>(-p.y)}; }   // y up -> down
Vec2 world(const Vector2& s) { return {s.x, -s.y}; }

// ================================================================ text
enum Weight { REG = 0, MED = 1, SEMI = 2, ITAL = 3 };

class Fonts {
public:
    void init(const std::string& dir) {
        dir_ = dir;
        auto add = [this](int a, int b) { for (int c = a; c <= b; ++c) cps_.push_back(c); };
        add(32, 126);
        add(160, 383);            // Latin-1 + Latin Extended-A: č ć š ž đ
        add(0x400, 0x45F);        // Cyrillic (OSM names are often Cyrillic)
        for (int c : {0x2009, 0x2013, 0x2014, 0x2022, 0x2026, 0x2190, 0x2191, 0x2192, 0x2193, 0x2212}) cps_.push_back(c);
    }
    const Font& get(int w, int size) {
        int key = w * 1000 + size;
        auto it = cache_.find(key);
        if (it != cache_.end()) return it->second;
        static const char* files[] = {"FiraSans-Regular.ttf", "FiraSans-Medium.ttf", "FiraSans-SemiBold.ttf",
                                       "FiraSans-Italic.ttf"};
        std::string path = dir_ + "/fonts/" + files[w];
        Font f = GetFontDefault();
        if (FileExists(path.c_str())) {
            f = LoadFontEx(path.c_str(), size, cps_.data(), static_cast<int>(cps_.size()));
            SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
        } else {
            fallback_ = true;
        }
        return cache_[key] = f;
    }
    float spacing(int size) const { return fallback_ ? size / 10.0f : 0.0f; }
    void unload() {
        for (auto& [k, f] : cache_)
            if (f.texture.id != GetFontDefault().texture.id) UnloadFont(f);
        cache_.clear();
    }

private:
    std::string dir_;
    std::vector<int> cps_;
    std::map<int, Font> cache_;
    bool fallback_ = false;
};
Fonts g_fonts;

Vector2 measure(const std::string& s, int size, int w = REG) {
    return MeasureTextEx(g_fonts.get(w, size), s.c_str(), static_cast<float>(size), g_fonts.spacing(size));
}
void text(const std::string& s, float x, float y, int size, int w, Color c) {
    DrawTextEx(g_fonts.get(w, size), s.c_str(), {std::round(x), std::round(y)}, static_cast<float>(size),
               g_fonts.spacing(size), c);
}
void text_right(const std::string& s, float right, float y, int size, int w, Color c) {
    text(s, right - measure(s, size, w).x, y, size, w, c);
}
// letter-spaced text (labels on the map in the plan theme)
Vector2 measure_sp(const std::string& s, int size, int w, float sp) {
    return MeasureTextEx(g_fonts.get(w, size), s.c_str(), static_cast<float>(size), sp);
}
// text with a halo in the background color, so it stays readable on top of the map
void text_halo(const std::string& s, Vector2 center, float angle, int size, int w, float sp, Color c, Color halo) {
    const Font& f = g_fonts.get(w, size);
    Vector2 m = measure_sp(s, size, w, sp);
    Vector2 o{std::round(m.x / 2), std::round(m.y / 2)};
    for (int k = 0; k < 8; ++k) {
        float a = k * PI / 4;
        DrawTextPro(f, s.c_str(), {center.x + 1.3f * std::cos(a), center.y + 1.3f * std::sin(a)}, o, angle,
                    static_cast<float>(size), sp, halo);
    }
    DrawTextPro(f, s.c_str(), center, o, angle, static_cast<float>(size), sp, c);
}
// UTF-8 upper case for Latin (incl. č ć š ž đ) and Cyrillic
std::string upper(const std::string& s) {
    std::string out;
    int n = 0;
    int* cps = LoadCodepoints(s.c_str(), &n);
    for (int i = 0; i < n; ++i) {
        int c = cps[i];
        if (c >= 'a' && c <= 'z') c -= 32;
        else if (c >= 0xE0 && c <= 0xFE && c != 0xF7) c -= 32;
        else if ((c >= 0x100 && c <= 0x137) || (c >= 0x14A && c <= 0x177)) c &= ~1;
        else if (((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) && c % 2 == 0) c -= 1;
        else if (c >= 0x430 && c <= 0x44F) c -= 0x20;
        else if (c >= 0x450 && c <= 0x45F) c -= 0x50;
        int len = 0;
        const char* u = CodepointToUTF8(c, &len);
        out.append(u, len);
    }
    UnloadCodepoints(cps);
    return out;
}
std::string fit(std::string s, float max_w, int size, int w = REG) {   // shorten with an ellipsis
    if (measure(s, size, w).x <= max_w) return s;
    while (!s.empty()) {
        do s.pop_back();
        while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80);   // whole UTF-8 chars
        if (!s.empty() && (static_cast<unsigned char>(s.back()) & 0x80)) { s.pop_back(); continue; }
        if (measure(s + "…", size, w).x <= max_w) return s + "…";
    }
    return s;
}
std::string fmt(const char* f, double v) {
    char b[64];
    std::snprintf(b, sizeof b, f, v);
    return b;
}
std::string thousands(long v) {
    std::string s = std::to_string(v), out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (i && (s.size() - i) % 3 == 0) out += " ";   // thin space: 12 400
        out += s[i];
    }
    return out;
}
std::string clock_str(double sec) {
    int c = static_cast<int>(sec);
    char b[16];
    std::snprintf(b, sizeof b, "%02d:%02d:%02d", (c / 3600) % 24, (c % 3600) / 60, c % 60);
    return b;
}

// ================================================================ panels
void card(Rectangle r, const Theme& th, float radius = -1) {
    if (radius < 0) radius = th.radius;
    auto rn = [&](const Rectangle& q) { return std::min(1.0f, 2 * radius / std::min(q.width, q.height)); };
    for (int i = 1; i <= 3; ++i) {
        Rectangle s{r.x - i, r.y - i + 3, r.width + 2.0f * i, r.height + 2.0f * i};
        DrawRectangleRounded(s, rn(s), 10, th.shadow);
    }
    DrawRectangleRounded(r, rn(r), 10, th.panel);
    DrawRectangleRoundedLinesEx(r, rn(r), 10, 1, th.border);
}
void pill(Rectangle r, Color c) { DrawRectangleRounded(r, 1.0f, 10, c); }
void divider(float x, float y, float w, const Theme& th) { DrawRectangleRec({x, y, w, 1}, th.border); }
// section heading: small caps with letter spacing in the plan theme
void heading(const std::string& s, float x, float y, const Theme& th) {
    if (th.plan) DrawTextEx(g_fonts.get(SEMI, 11), upper(s).c_str(), {std::round(x), std::round(y + 1)}, 11, 1.1f, th.muted);
    else text(s, x, y, 12, MED, th.ink);
}

// area + line chart of one series, scaled to ymax
void sparkline(Rectangle r, const std::vector<float>& ys, float ymax, Color c, bool area) {
    if (ys.size() < 2 || ymax <= 0) return;
    const int n = static_cast<int>(ys.size());
    auto y_at = [&](float x01) {
        float f = x01 * (n - 1);
        int i = std::min(static_cast<int>(f), n - 2);
        float v = ys[i] + (ys[i + 1] - ys[i]) * (f - i);
        return r.y + r.height * (1 - std::clamp(v / ymax, 0.0f, 1.0f));
    };
    if (area)
        for (int px = 0; px < static_cast<int>(r.width); ++px) {
            float y = y_at(px / (r.width - 1));
            DrawRectangleGradientV(static_cast<int>(r.x) + px, static_cast<int>(y), 1,
                                   static_cast<int>(r.y + r.height - y) + 1, alpha(c, 0.28f), alpha(c, 0.02f));
        }
    Vector2 prev{r.x, y_at(0)};
    const int steps = static_cast<int>(r.width / 2);
    for (int k = 1; k <= steps; ++k) {
        Vector2 cur{r.x + r.width * k / steps, y_at(static_cast<float>(k) / steps)};
        DrawLineEx(prev, cur, 1.6f, c);
        prev = cur;
    }
    DrawCircleV(prev, 2.6f, c);
}

// a key cap + label, returns the width used
float key_hint(float x, float y, const std::string& key, const std::string& label, const Theme& th, bool draw = true) {
    Vector2 kw = measure(key, 12, SEMI), lw = measure(label, 12, REG);
    if (draw) {
        pill({x, y, kw.x + 12, 20}, th.chip);
        DrawRectangleRoundedLinesEx({x, y, kw.x + 12, 20}, 0.5f, 6, 1, th.border);
        text(key, x + 6, y + 3, 12, SEMI, th.ink);
        text(label, x + kw.x + 18, y + 3, 12, REG, th.muted);
    }
    return kw.x + lw.x + 32;
}

void play_icon(float x, float y, bool paused, Color c) {
    if (paused) {
        DrawRectangleRec({x, y, 3, 10}, c);
        DrawRectangleRec({x + 5, y, 3, 10}, c);
    } else {
        DrawTriangle({x, y}, {x, y + 10}, {x + 9, y + 5}, c);
    }
}

// nice round length for a scale bar (1, 2, 5 x 10^k meters)
double nice_length(double approx) {
    double p = std::pow(10.0, std::floor(std::log10(approx)));
    for (double m : {1.0, 2.0, 5.0, 10.0})
        if (m * p >= approx) return m * p;
    return 10 * p;
}

// ================================================================ city data the viewer derives
enum StreetClass : uint8_t { MINOR, MAJOR, PED, FOOT };

StreetClass classify(const std::string& hw) {
    if (hw == "primary" || hw == "secondary" || hw == "tertiary" || hw == "trunk" || hw.find("_link") != std::string::npos)
        return MAJOR;
    if (hw == "pedestrian" || hw == "living_street") return PED;
    if (hw == "footway" || hw == "path" || hw == "steps" || hw == "cycleway" || hw == "track" || hw == "corridor" ||
        hw == "bridleway" || hw == "elevator")
        return FOOT;
    return MINOR;
}

// drawn width of a street [m]: carriageway for roads (OSM width in the data is the walkable one)
float road_width(const Edge& e, StreetClass c) {
    const std::string& h = e.highway;
    if (h == "trunk" || h == "primary") return 13;
    if (h == "secondary") return 11;
    if (h == "tertiary") return 9;
    if (h.find("_link") != std::string::npos) return 6;
    if (h == "residential" || h == "unclassified") return 6.5f;
    if (h == "living_street") return 6;
    if (h == "service") return 4;
    if (c == PED) return static_cast<float>(std::max(6.0, e.width));
    if (h == "steps") return 2.5f;
    if (c == FOOT) return 2.2f;
    return static_cast<float>(e.width);
}

// Street names written along the streets. Edges with the same name are joined into connected
// pieces; each piece gets one label at its middle, turned along its main direction (PCA), if the
// piece is long and straight enough.
struct StreetLabel {
    Vector2 at;           // drawing coordinates
    float angle = 0;      // degrees, kept between -90 and 90 so text is never upside down
    float length = 0;     // [m] usable length along the street
    std::string name;
    int rank = 0;         // 0 = main road, 1 = pedestrian street, 2 = other
};

std::vector<StreetLabel> make_street_labels(const StreetGraph& g, const std::vector<uint8_t>& cls) {
    std::unordered_map<std::string, std::vector<int>> by_name;
    for (size_t k = 0; k < g.edges().size(); ++k)
        if (!g.edges()[k].name.empty() && (cls[k] != FOOT)) by_name[g.edges()[k].name].push_back(static_cast<int>(k));
    std::vector<StreetLabel> out;
    std::unordered_map<int, int> parent;
    std::function<int(int)> find = [&](int x) { return parent[x] == x ? x : parent[x] = find(parent[x]); };
    for (auto& [name, edges] : by_name) {
        parent.clear();
        for (int k : edges) parent[g.edges()[k].u] = g.edges()[k].u, parent[g.edges()[k].v] = g.edges()[k].v;
        for (int k : edges) parent[find(g.edges()[k].u)] = find(g.edges()[k].v);
        std::unordered_map<int, std::vector<int>> parts;
        for (int k : edges) parts[find(g.edges()[k].u)].push_back(k);
        for (auto& [root, ks] : parts) {
            double W = 0, mx = 0, my = 0;
            for (int k : ks) {
                const Edge& e = g.edges()[k];
                Vec2 m = (g.node(e.u) + g.node(e.v)) * 0.5;
                mx += m.x * e.length, my += m.y * e.length, W += e.length;
            }
            if (W < 60) continue;
            mx /= W, my /= W;
            double sxx = 0, syy = 0, sxy = 0;
            for (int k : ks) {
                const Edge& e = g.edges()[k];
                for (const Vec2& p : {g.node(e.u), g.node(e.v)}) {
                    sxx += (p.x - mx) * (p.x - mx) * e.length, syy += (p.y - my) * (p.y - my) * e.length;
                    sxy += (p.x - mx) * (p.y - my) * e.length;
                }
            }
            double th = 0.5 * std::atan2(2 * sxy, sxx - syy);   // main direction
            Vec2 ax{std::cos(th), std::sin(th)};
            double lo = 1e18, hi = -1e18, spread = 0;
            for (int k : ks) {
                const Edge& e = g.edges()[k];
                for (const Vec2& p : {g.node(e.u), g.node(e.v)}) {
                    double t = (p.x - mx) * ax.x + (p.y - my) * ax.y;
                    lo = std::min(lo, t), hi = std::max(hi, t);
                    spread = std::max(spread, std::fabs(-(p.x - mx) * ax.y + (p.y - my) * ax.x));
                }
            }
            if (hi - lo < 60 || spread > 0.12 * (hi - lo) + 8) continue;   // too short or too curvy
            // anchor on the street itself: the edge midpoint closest to the center
            Vec2 best{mx, my};
            double bd = 1e18;
            int bk = ks[0];
            for (int k : ks) {
                const Edge& e = g.edges()[k];
                Vec2 m = (g.node(e.u) + g.node(e.v)) * 0.5;
                double d = abs_sq(m - Vec2{mx, my});
                if (d < bd) bd = d, best = m, bk = k;
            }
            const Edge& e = g.edges()[bk];   // use the anchor edge's own direction for the text
            Vec2 d = g.node(e.v) - g.node(e.u);
            if (dot(d, ax) < 0) d = -d;
            float ang = static_cast<float>(-std::atan2(d.y, d.x) * 180 / M_PI);   // drawing y is down
            if (ang > 90) ang -= 180;
            if (ang <= -90) ang += 180;
            int rank = cls[bk] == MAJOR ? 0 : cls[bk] == PED ? 1 : 2;
            out.push_back({screen(best), ang, static_cast<float>(hi - lo), name, rank});
        }
    }
    std::sort(out.begin(), out.end(), [](const StreetLabel& a, const StreetLabel& b) {
        return a.rank != b.rank ? a.rank < b.rank : a.length > b.length;
    });
    return out;
}

struct Hot {   // streets with people on them, refreshed a few times per second
    std::vector<int> edges;                                 // density above the glow threshold
    std::vector<std::pair<std::string, double>> busiest;    // top streets by name
    double peak = 0;
};

Hot compute_hot(const CitySim& city) {
    Hot h;
    const auto& g = city.graph();
    const auto& d = city.edge_density();
    std::unordered_map<std::string, double> by_name;
    for (size_t k = 0; k < d.size(); ++k) {
        if (d[k] <= 0.02) continue;
        h.peak = std::max(h.peak, d[k]);
        if (d[k] > 0.2) h.edges.push_back(static_cast<int>(k));
        const Edge& e = g.edges()[k];
        std::string name = e.name.empty() ? "unnamed " + e.highway : e.name;
        double& v = by_name[name];
        v = std::max(v, d[k]);
    }
    h.busiest.assign(by_name.begin(), by_name.end());
    std::sort(h.busiest.begin(), h.busiest.end(), [](auto& a, auto& b) { return a.second > b.second; });
    if (h.busiest.size() > 5) h.busiest.resize(5);
    return h;
}

struct History {   // time series for the panel charts (sampled in simulated time)
    double every = 10, next = 0;
    std::vector<float> tourists, locals, peak;
    void add(double t, int tour, int loc, double pk) {
        if (t < next) return;
        next = t + every;
        tourists.push_back(static_cast<float>(tour));
        locals.push_back(static_cast<float>(loc));
        peak.push_back(static_cast<float>(pk));
        if (tourists.size() > 600) {   // long runs: halve the resolution
            auto halve = [](std::vector<float>& v) {
                for (size_t i = 0; i < v.size() / 2; ++i) v[i] = v[2 * i + 1];
                v.resize(v.size() / 2);
            };
            halve(tourists), halve(locals), halve(peak);
            every *= 2;
        }
    }
};

// Street segments bucketed in a uniform grid: "which street is under the mouse" looks at a few
// cells instead of every street of the city. Screen-space node positions and edge boxes are
// precomputed once (the street graph never changes).
struct StreetIndex {
    std::vector<Vector2> pos;          // node positions in drawing coordinates (y down)
    std::vector<Rectangle> box;        // edge bounding boxes (drawing coordinates)
    std::vector<int> all;              // 0 .. E-1
    Rectangle bounds{};
    double cell = 60;
    int nx = 0, ny = 0;
    std::vector<std::vector<int>> cells;
    void build(const StreetGraph& g) {
        for (int i = 0; i < g.size(); ++i) pos.push_back(screen(g.node(i)));
        float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
        for (const auto& e : g.edges()) {
            const Vector2 &p = pos[e.u], &q = pos[e.v];
            Rectangle r{std::min(p.x, q.x), std::min(p.y, q.y), std::fabs(p.x - q.x), std::fabs(p.y - q.y)};
            box.push_back(r);
            x0 = std::min(x0, r.x), y0 = std::min(y0, r.y);
            x1 = std::max(x1, r.x + r.width), y1 = std::max(y1, r.y + r.height);
            all.push_back(static_cast<int>(all.size()));
        }
        bounds = {x0, y0, x1 - x0, y1 - y0};
        nx = static_cast<int>(bounds.width / cell) + 1;
        ny = static_cast<int>(bounds.height / cell) + 1;
        cells.assign(static_cast<size_t>(nx) * ny, {});
        for (size_t k = 0; k < box.size(); ++k) {
            const Rectangle& r = box[k];
            for (int cy = cy_of(r.y); cy <= cy_of(r.y + r.height); ++cy)
                for (int cx = cx_of(r.x); cx <= cx_of(r.x + r.width); ++cx) cells[cy * nx + cx].push_back(static_cast<int>(k));
        }
    }
    int cx_of(float x) const { return std::clamp(static_cast<int>((x - bounds.x) / cell), 0, nx - 1); }
    int cy_of(float y) const { return std::clamp(static_cast<int>((y - bounds.y) / cell), 0, ny - 1); }
    // edges whose box overlaps the view rectangle [tl, br]
    void visible(Vector2 tl, Vector2 br, std::vector<int>& out) const {
        out.clear();
        if (tl.x <= bounds.x && tl.y <= bounds.y && br.x >= bounds.x + bounds.width && br.y >= bounds.y + bounds.height) {
            out = all;   // whole city on screen
            return;
        }
        for (size_t k = 0; k < box.size(); ++k) {
            const Rectangle& r = box[k];
            if (r.x + r.width >= tl.x && r.x <= br.x && r.y + r.height >= tl.y && r.y <= br.y) out.push_back(static_cast<int>(k));
        }
    }
    // nearest edge to p within `reach(edge)` (drawing units), or -1
    template <class Reach>
    int nearest(const StreetGraph& g, Vector2 p, float max_reach, Reach reach) const {
        if (cells.empty()) return -1;
        int best = -1;
        double b2 = 1e30;
        Vec2 m = world(p);
        for (int cy = cy_of(p.y - max_reach); cy <= cy_of(p.y + max_reach); ++cy)
            for (int cx = cx_of(p.x - max_reach); cx <= cx_of(p.x + max_reach); ++cx)
                for (int k : cells[cy * nx + cx]) {
                    const Edge& e = g.edges()[k];
                    double lim = reach(k), d2 = dist_sq_point_segment(g.node(e.u), g.node(e.v), m);
                    if (d2 < lim * lim && d2 < b2) b2 = d2, best = k;
                }
        return best;
    }
};

// static street map for the mini-map, rendered once into a texture
struct MiniMap {
    RenderTexture2D tex{};
    Rectangle area{};   // where it goes on screen (size only; position set when drawn)
    Vec2 lo, hi;
    double scale = 1;
    void build(const StreetGraph& g, const std::vector<uint8_t>& cls, const Theme& th, const Basemap& bm, float max_w,
               float max_h) {
        if (tex.id) UnloadRenderTexture(tex);
        lo = g.min_corner(), hi = g.max_corner();
        scale = std::min(max_w / (hi.x - lo.x), max_h / (hi.y - lo.y));
        area.width = static_cast<float>((hi.x - lo.x) * scale);
        area.height = static_cast<float>((hi.y - lo.y) * scale);
        tex = LoadRenderTexture(static_cast<int>(area.width * 2), static_cast<int>(area.height * 2));   // 2x: sharper
        SetTextureFilter(tex.texture, TEXTURE_FILTER_BILINEAR);
        Camera2D mc{};
        mc.target = screen({lo.x, hi.y});   // top-left corner of the city
        mc.zoom = static_cast<float>(scale * 2);
        BeginTextureMode(tex);
        ClearBackground(th.bg);
        BeginMode2D(mc);
        bm.draw_ground({mc.target.x, mc.target.y, static_cast<float>(hi.x - lo.x), static_cast<float>(hi.y - lo.y)}, mc.zoom, th.map);
        for (size_t k = 0; k < g.edges().size(); ++k) {
            if (cls[k] == FOOT) continue;
            const Edge& e = g.edges()[k];
            Color c = cls[k] == MAJOR ? th.street_major : cls[k] == PED ? th.street_ped : th.street_minor;
            // main roads stand out, the rest stays a light texture (a city has 100 000+ small streets)
            float ink = cls[k] == MAJOR ? (th.dark ? 0.25f : 0.45f) : (th.dark ? 0.06f : 0.1f);
            c = mix(c, th.ink, ink);
            DrawLineEx(screen(g.node(e.u)), screen(g.node(e.v)), (cls[k] == MAJOR ? 2.0f : 1.0f) / mc.zoom, c);
        }
        EndMode2D();
        EndTextureMode();
    }
    Vector2 to_tex(const Vec2& p) const {   // texture is drawn flipped, so y grows upwards here
        return {static_cast<float>((p.x - lo.x) * scale * 2), static_cast<float>((p.y - lo.y) * scale * 2)};
    }
    Vector2 to_screen(const Vec2& p) const {
        return {area.x + static_cast<float>((p.x - lo.x) * scale), area.y + static_cast<float>((hi.y - p.y) * scale)};
    }
    Vec2 from_screen(const Vector2& s) const {
        return {lo.x + (s.x - area.x) / scale, hi.y - (s.y - area.y) / scale};
    }
    void unload() {
        if (tex.id) UnloadRenderTexture(tex);
        tex = {};
    }
};

struct Args {
    std::string config, screenshot;
    double at_s = -1;   // --at SECONDS: run headless to this time, save --screenshot, quit
    double focus_lat = 0, focus_lon = 0, focus_width_m = 0;   // --focus LAT LON WIDTH_M
    int width = 1440, height = 900, follow = -1;
    std::string theme = "plan";
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::puts("usage: crowdless_viewer <config.yaml> [--focus LAT LON WIDTH_M] [--theme plan|dark|light] [--size W H]\n"
                  "                        [--follow N] [--screenshot file.png --at seconds]");
        return 1;
    }
    Args a;
    a.config = argv[1];
    for (int i = 2; i < argc; ++i) {
        std::string k = argv[i];
        if (k == "--screenshot" && i + 1 < argc) a.screenshot = argv[++i];
        else if (k == "--at" && i + 1 < argc) a.at_s = std::stod(argv[++i]);
        else if (k == "--light") a.theme = "light";
        else if (k == "--dark") a.theme = "dark";
        else if (k == "--theme" && i + 1 < argc) a.theme = argv[++i];
        else if (k == "--follow" && i + 1 < argc) a.follow = std::stoi(argv[++i]);
        else if (k == "--size" && i + 2 < argc) {
            a.width = std::stoi(argv[++i]);
            a.height = std::stoi(argv[++i]);
        } else if (k == "--focus" && i + 3 < argc) {
            a.focus_lat = std::stod(argv[++i]);
            a.focus_lon = std::stod(argv[++i]);
            a.focus_width_m = std::stod(argv[++i]);
        }
    }
    YamlNode cfg = YamlNode::load_file(a.config);
    const bool city_mode = cfg["scenario"].str("city") == "city";
    const std::string run_name = cfg["name"].str(city_mode ? "city" : "circle");

    std::unique_ptr<CitySim> city;
    std::unique_ptr<CrowdSim> demo;   // circle demo with our engine
    std::vector<Vec2> goals;
    double circle_R = 0;
    if (city_mode) {
        city = std::make_unique<CitySim>(cfg, ".");
    } else {
        CrowdParams p = read_crowd_params(cfg["crowd"]);
        demo = std::make_unique<CrowdSim>(p);
        const YamlNode& c = cfg["circle"];
        int n = c["agents"].integer(250);
        circle_R = c["circle_radius"].num(200);
        for (int i = 0; i < n; ++i) {
            double ang = 2 * M_PI * i / n;
            Vec2 q{circle_R * std::cos(ang), circle_R * std::sin(ang)};
            demo->add_agent(q, c["agent_radius"].num(1.5), c["max_speed"].num(2.0));
            goals.push_back(-q);
        }
    }

    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT);
    SetTraceLogLevel(LOG_WARNING);
    InitWindow(a.width, a.height, "CrowdLess Belgrade - pedestrian simulator");
    SetExitKey(KEY_ESCAPE);
    SetTargetFPS(60);
    g_fonts.init(CROWDLESS_ASSETS_DIR);

    Theme th = theme_by_name(a.theme);
    std::copy(th.ramp, th.ramp + 4, g_ramp);

    // soft round sprite: pedestrians glow a little, crowds glow a lot (additive blending)
    Image halo_img = GenImageGradientRadial(64, 64, 0.0f, WHITE, BLANK);
    Texture2D halo = LoadTextureFromImage(halo_img);
    UnloadImage(halo_img);
    SetTextureFilter(halo, TEXTURE_FILTER_BILINEAR);

    std::vector<uint8_t> cls, tree_street;
    std::vector<float> draw_w;
    std::vector<StreetLabel> street_labels;
    MiniMap mini;
    StreetIndex sidx;
    Basemap basemap;
    if (city) {
        const auto& g = city->graph();
        sidx.build(g);
        for (const auto& e : g.edges()) {
            StreetClass c = classify(e.highway);
            cls.push_back(c);
            draw_w.push_back(road_width(e, c));
            tree_street.push_back(c == MAJOR && e.highway != "trunk" ? 1 : c == PED ? 2 : 0);
        }
        street_labels = make_street_labels(g, cls);
        // optional map layer: buildings, parks, water (src/prepare_data.py areas ...)
        std::string areas = cfg["data"]["processed"].str("data/processed") + "/areas.csv";
        double t0 = GetTime();
        basemap.load(areas, g, tree_street, draw_w, Projection{});
        basemap.upload();
        std::printf("map: %zu buildings, %zu trees%s (%.1f s)\n", basemap.building_count(), basemap.tree_count(),
                    basemap.has_areas() ? "" : " - no areas.csv, see data/README.md", GetTime() - t0);
        mini.build(g, cls, th, basemap, 236, 180);
    }

    // ---------------------------------------------------------------- camera
    Camera2D cam{};
    auto fit_view = [&]() {
        float W = static_cast<float>(GetScreenWidth()), H = static_cast<float>(GetScreenHeight());
        cam.offset = {W / 2, H / 2};
        if (city) {
            Vec2 lo = city->graph().min_corner(), hi = city->graph().max_corner();
            cam.target = screen((lo + hi) * 0.5);
            cam.zoom = static_cast<float>(std::min((W - 80) / (hi.x - lo.x), (H - 80) / (hi.y - lo.y)));
        } else {
            cam.target = {0, 0};
            cam.zoom = static_cast<float>((H - 120) / (2.3 * circle_R));
        }
    };
    fit_view();
    if (a.focus_width_m > 0) {   // e.g. --focus 44.8165 20.4560 1500  (Knez Mihailova, 1.5 km wide)
        cam.target = screen(Projection{}.to_xy(a.focus_lat, a.focus_lon));
        cam.zoom = static_cast<float>(GetScreenWidth() / a.focus_width_m);
    }
    float zoom_goal = cam.zoom;
    bool flying = false;
    Vector2 fly_to{};
    auto start_fly = [&](Vec2 p, float zoom) {
        Vector2 c{GetScreenWidth() / 2.0f, GetScreenHeight() / 2.0f};
        cam.target = GetScreenToWorld2D(c, cam);   // re-anchor at the screen center without a jump
        cam.offset = c;
        fly_to = screen(p);
        zoom_goal = zoom;
        flying = true;
    };

    double speed = 10;   // simulated seconds per real second
    bool paused = false, labels = true, show_density = true, show_hud = true, show_mini = true, follow = false;
    bool snap = false;   // jump (not glide) to the followed pedestrian on the next frame
    int selected = -1;   // index into city->agents()
    double sim_budget = 0, hot_timer = 0;
    Hot hot;
    History hist;
    Vector2 press_pos{};
    bool dragging = false;

    auto step_demo = [&]() {
        for (int i = 0; i < demo->size(); ++i) {
            Vec2 g = goals[i] - demo->position(i);
            demo->set_pref_velocity(i, abs_sq(g) > 4 ? normalize(g) * 2.0 : g);
        }
        demo->step();
    };
    auto sample = [&]() {
        if (!city) return;
        int tour = 0, loc = 0;
        for (const auto& ag : city->agents())
            if (ag.state == State::Walking) (ag.kind == Kind::Tourist ? tour : loc)++;
        hist.add(city->time(), tour, loc, hot.peak);
    };
    if (city && a.follow >= 0) {
        while (static_cast<int>(city->agents().size()) <= a.follow && !city->done()) {
            city->step();
            if (city->time() >= hist.next) {
                hot = compute_hot(*city);
                sample();
            }
        }
        if (a.follow < static_cast<int>(city->agents().size())) selected = a.follow, follow = snap = true;
    }

    while (!WindowShouldClose()) {
        const float W = static_cast<float>(GetScreenWidth()), H = static_cast<float>(GetScreenHeight());
        const float frame_dt = GetFrameTime();
        const Vector2 mouse = GetMousePosition();

        // ---------------- keyboard
        if (IsKeyPressed(KEY_SPACE)) paused = !paused;
        if (IsKeyPressed(KEY_UP)) speed = std::min(speed * 2, 640.0);
        if (IsKeyPressed(KEY_DOWN)) speed = std::max(speed / 2, 0.25);
        if (IsKeyPressed(KEY_L)) labels = !labels;
        if (IsKeyPressed(KEY_D)) show_density = !show_density;
        if (IsKeyPressed(KEY_H)) show_hud = !show_hud;
        if (IsKeyPressed(KEY_M)) show_mini = !show_mini;
        if (IsKeyPressed(KEY_F) && selected >= 0) follow = !follow;
        if (IsKeyPressed(KEY_R)) {
            fit_view();
            zoom_goal = cam.zoom;
            flying = follow = false;
        }
        if (IsKeyPressed(KEY_T)) {
            th = next_theme(th);
            std::copy(th.ramp, th.ramp + 4, g_ramp);
            if (city) mini.build(city->graph(), cls, th, basemap, 236, 180);
        }
        if (IsKeyPressed(KEY_EQUAL) || IsKeyPressed(KEY_KP_ADD) || IsKeyPressed(KEY_MINUS) ||
            IsKeyPressed(KEY_KP_SUBTRACT)) {
            bool in = IsKeyPressed(KEY_EQUAL) || IsKeyPressed(KEY_KP_ADD);
            Vector2 c{W / 2, H / 2};
            cam.target = GetScreenToWorld2D(c, cam);
            cam.offset = c;
            zoom_goal = std::clamp(zoom_goal * (in ? 1.5f : 1 / 1.5f), 0.02f, 60.0f);
        }

        // ---------------- mouse: zoom, pan, click
        bool over_mini = city && show_hud && show_mini && CheckCollisionPointRec(mouse, mini.area);
        float wheel = GetMouseWheelMove();
        if (wheel != 0) {
            cam.target = GetScreenToWorld2D(mouse, cam);
            cam.offset = mouse;
            zoom_goal = std::clamp(zoom_goal * std::pow(1.2f, wheel), 0.02f, 60.0f);
            flying = false;
        }
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) || IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) {
            press_pos = mouse;
            dragging = false;
        }
        const bool button_down = IsMouseButtonDown(MOUSE_BUTTON_LEFT) || IsMouseButtonDown(MOUSE_BUTTON_RIGHT);
        if (button_down && std::hypot(mouse.x - press_pos.x, mouse.y - press_pos.y) > 4) dragging = true;
        if (button_down && !over_mini) {
            Vector2 d = GetMouseDelta();
            if (dragging) {
                cam.target.x -= d.x / cam.zoom;
                cam.target.y -= d.y / cam.zoom;
                flying = follow = false;
            }
        }
        bool click = IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && !dragging;

        // ---------------- advance the simulation
        double dt = city ? city->crowd().params().dt : demo->params().dt;
        if (a.at_s > 0) {   // headless snapshot mode
            double now = city ? city->time() : demo->time();
            while (now < a.at_s) {
                if (city) {
                    city->step();
                    now = city->time();
                    if (now >= hist.next) {
                        hot = compute_hot(*city);
                        sample();
                    }
                } else {
                    step_demo();
                    now = demo->time();
                }
            }
            a.at_s = -1;
            paused = true;
        } else if (!paused) {
            sim_budget += speed * frame_dt;
            int max_steps = 400;   // keep the window responsive
            while (sim_budget >= dt && max_steps-- > 0) {
                if (city) {
                    if (!city->done()) city->step();
                    sample();
                } else {
                    step_demo();
                }
                sim_budget -= dt;
            }
            if (max_steps <= 0) sim_budget = 0;
        }
        if (city && (hot_timer -= frame_dt) <= 0) {
            hot = compute_hot(*city);
            hot_timer = 0.25;
        }

        // ---------------- camera animation
        const float k_zoom = 1 - std::exp(-frame_dt * 12);
        if (selected >= 0 && city && city->agents()[selected].state == State::Done) follow = false;
        if (follow && selected >= 0) {
            const Agent& ag = city->agents()[selected];
            Vec2 p = ag.state == State::Visiting ? city->pois()[ag.plan[ag.plan_pos]].p : city->crowd().position(ag.id);
            Vector2 c{W / 2, H / 2};
            cam.target = GetScreenToWorld2D(c, cam);
            cam.offset = c;
            Vector2 goal = screen(p);
            float k = snap ? 1.0f : 1 - std::exp(-frame_dt * 6);
            snap = false;
            cam.target = {cam.target.x + (goal.x - cam.target.x) * k, cam.target.y + (goal.y - cam.target.y) * k};
        } else if (flying) {
            float k = 1 - std::exp(-frame_dt * 5);
            cam.target = {cam.target.x + (fly_to.x - cam.target.x) * k, cam.target.y + (fly_to.y - cam.target.y) * k};
            if (std::hypot(fly_to.x - cam.target.x, fly_to.y - cam.target.y) * cam.zoom < 0.5f &&
                std::fabs(cam.zoom - zoom_goal) < 0.001f * zoom_goal)
                flying = false;
        }
        cam.zoom += (zoom_goal - cam.zoom) * k_zoom;

        const float px = 1.0f / cam.zoom;   // one screen pixel in world meters
        // visible part of the world (screen y is world -y), with a margin
        Vector2 tl = GetScreenToWorld2D({-20, -20}, cam), br = GetScreenToWorld2D({W + 20, H + 20}, cam);
        auto visible = [&](const Vector2& q) { return q.x >= tl.x && q.x <= br.x && q.y >= tl.y && q.y <= br.y; };
        const Vector2 mouse_w = GetScreenToWorld2D(mouse, cam);

        // ---------------- what is under the mouse
        enum class HoverKind { None, Poi, Entry, Agent, Street } hover = HoverKind::None;
        int hover_id = -1;
        std::vector<int> vis_edges;
        if (city) {
            const auto& g = city->graph();
            sidx.visible(tl, br, vis_edges);
            float best = 1e9f;
            for (size_t i = 0; i < city->pois().size(); ++i) {
                Vector2 s = GetWorldToScreen2D(screen(city->pois()[i].p), cam);
                float d = std::hypot(s.x - mouse.x, s.y - mouse.y);
                if (d < 16 && d < best) best = d, hover = HoverKind::Poi, hover_id = static_cast<int>(i);
            }
            if (hover == HoverKind::None)
                for (size_t i = 0; i < city->entries().size(); ++i) {
                    Vector2 s = GetWorldToScreen2D(screen(city->entries()[i].p), cam);
                    float d = std::hypot(s.x - mouse.x, s.y - mouse.y);
                    if (d < 9 && d < best) best = d, hover = HoverKind::Entry, hover_id = static_cast<int>(i);
                }
            if (hover == HoverKind::None) {
                const auto& ags = city->agents();
                float lim = std::max(9.0f * px, 0.6f);
                float b2 = lim * lim;
                for (size_t i = 0; i < ags.size(); ++i) {
                    if (ags[i].state != State::Walking) continue;
                    Vector2 q = screen(city->crowd().position(ags[i].id));
                    float d2 = (q.x - mouse_w.x) * (q.x - mouse_w.x) + (q.y - mouse_w.y) * (q.y - mouse_w.y);
                    if (d2 < b2) b2 = d2, hover = HoverKind::Agent, hover_id = static_cast<int>(i);
                }
            }
            if (hover == HoverKind::None) {
                auto reach = [&](int k) { return std::max(6.0 * px, g.edges()[k].width / 2 + 2 * px); };
                int k = sidx.nearest(g, mouse_w, std::max(6 * px, 8 + 2 * px), reach);
                if (k >= 0) hover = HoverKind::Street, hover_id = k;
            }
        }

        // ---------------- panel layout (needed for click handling)
        const float LW = 304, LX = 16, LY = 16;
        const float RW = 252, RX = W - RW - 16;
        Rectangle left_panel{LX, LY, LW, 0}, legend_rect{RX, 0, RW, 0}, sel_rect{RX, 0, RW, 0};
        if (city) {
            left_panel.height = 52 + 48 + 34 + 12 + 112 + 12 + 86 + 70 + 12 + 26 + 18.0f * std::max<size_t>(1, hot.busiest.size()) + 32;
            mini.area.x = W - mini.area.width - 16 - 8;
            mini.area.y = 16 + 34;
        } else {
            left_panel.height = 52 + 48 + 12 + 112 + 70;
        }
        bool mouse_on_ui = show_hud && (CheckCollisionPointRec(mouse, left_panel) ||
                                        CheckCollisionPointRec(mouse, {mini.area.x - 8, 16, mini.area.width + 16, mini.area.height + 42}));
        if (mouse_on_ui && !over_mini) hover = HoverKind::None;
        if (!a.screenshot.empty()) hover = HoverKind::None;   // snapshots: no tooltip under a parked cursor

        if (click) {
            if (over_mini) {
                start_fly(mini.from_screen(mouse), std::max(zoom_goal, static_cast<float>(W / 2500.0)));
                follow = false;
            } else if (!mouse_on_ui) {
                if (hover == HoverKind::Agent) {
                    selected = hover_id;
                } else if (hover == HoverKind::Poi) {
                    start_fly(city->pois()[hover_id].p, std::max(zoom_goal, static_cast<float>(W / 900.0)));
                    follow = false;
                } else if (hover != HoverKind::Entry) {
                    selected = -1;
                    follow = false;
                }
            }
        }
        if (over_mini && (IsMouseButtonDown(MOUSE_BUTTON_LEFT) && dragging)) {   // drag on the mini-map: scrub
            Vector2 c{W / 2, H / 2};
            cam.offset = c;
            cam.target = screen(mini.from_screen(mouse));
            flying = follow = false;
        }

        // ================================================================ draw
        BeginDrawing();
        ClearBackground(th.bg);
        BeginMode2D(cam);
        const CrowdSim& crowd = city ? city->crowd() : *demo;

        if (city) {
            const auto& g = city->graph();
            const auto& dens = city->edge_density();
            auto base_color = [&](int k) {
                switch (cls[k]) {
                    case MAJOR: return th.street_major;
                    case PED: return th.street_ped;
                    case FOOT: return th.street_foot;
                    default: return th.street_minor;
                }
            };
            const Rectangle view{tl.x, tl.y, br.x - tl.x, br.y - tl.y};
            // 0) water, parks, woods, squares
            basemap.draw_ground(view, cam.zoom, th.map);
            // 1) soft glow under streets with people on them
            if (show_density) {
                if (th.glow) BeginBlendMode(BLEND_ADDITIVE);
                for (int k : hot.edges) {
                    const Edge& e = g.edges()[k];
                    const Vector2 &p = sidx.pos[e.u], &q = sidx.pos[e.v];
                    if (!visible(p) && !visible(q)) continue;
                    float w = std::max(draw_w[k] * 1.6f + 8, 9 * px);
                    Color c = alpha(density_color(dens[k], th.street_minor),
                                    th.glow ? 0.16f + 0.2f * static_cast<float>(std::min(1.0, dens[k])) : 0.28f);
                    DrawLineEx(p, q, w, c);
                    DrawCircleV(p, w / 2, c);
                    DrawCircleV(q, w / 2, c);
                }
                if (th.glow) EndBlendMode();
            }
            // 2) streets: hairline edge, sidewalks (roads only), surface. Close up, people color the
            //    sidewalks and pedestrian paving; from far away they color the whole street.
            const float SW = 2.5f;   // sidewalk width [m] on each side of a road
            auto seg = [&](const Vector2& p, const Vector2& q, float w, Color c) {
                DrawLineEx(p, q, w, c);
                if (w * cam.zoom > 3) DrawCircleV(p, w / 2, c), DrawCircleV(q, w / 2, c);   // round joints
            };
            auto is_road = [&](int k) { return cls[k] == MINOR || cls[k] == MAJOR; };
            auto total_w = [&](int k) { return draw_w[k] + (is_road(k) ? 2 * SW : 0); };
            if (!th.dark)
                for (int k : vis_edges)
                    if (total_w(k) * cam.zoom > 3) {
                        const Edge& e = g.edges()[k];
                        seg(sidx.pos[e.u], sidx.pos[e.v], total_w(k) + 1.6f * px, th.casing);
                    }
            for (int k : vis_edges)
                if (is_road(k) && total_w(k) * cam.zoom > 3) {
                    const Edge& e = g.edges()[k];
                    Color c = th.sidewalk;
                    if (show_density && dens[k] > 0.003 && draw_w[k] * cam.zoom >= 5) c = density_color(dens[k], c);
                    seg(sidx.pos[e.u], sidx.pos[e.v], total_w(k), c);
                }
            for (int k : vis_edges) {
                const Edge& e = g.edges()[k];
                const Vector2 &p = sidx.pos[e.u], &q = sidx.pos[e.v];
                Color c = base_color(k);
                float wpx = draw_w[k] * cam.zoom;
                bool far = !is_road(k) || wpx < 5;
                if (show_density && dens[k] > 0.003 && far) c = density_color(dens[k], c);
                if (hover == HoverKind::Street && hover_id == k) c = mix(c, th.accent, 0.5f);
                if (total_w(k) * cam.zoom < 1.5f) DrawLineV(p, q, c);   // thinner than ~1 pixel: cheap line
                else seg(p, q, draw_w[k], c);
            }
            // 3) buildings with shadows, then trees (on top of streets, like in a drawing)
            basemap.draw_buildings(view, cam.zoom, th.map);
            basemap.draw_trees(view, cam.zoom, th.map);
            rlDrawRenderBatchActive();

            // 4) route of the selected pedestrian
            if (selected >= 0) {
                const Agent& ag = city->agents()[selected];
                if (ag.state == State::Walking) {
                    const int target = ag.plan[ag.plan_pos];
                    const int tn = city->router().target_node(target);
                    std::vector<Vector2> pts{screen(crowd.position(ag.id))};
                    int n = ag.next_node;
                    for (int guard = 0; guard < 50000 && n >= 0; ++guard) {
                        pts.push_back(screen(g.node(n)));
                        if (n == tn) break;
                        n = city->router().next_node(target, n);
                    }
                    float w = std::max(3.5f * px, 1.2f);
                    if (th.plan) {   // red dashed line, like a section line on a drawing
                        float dash = 10 * px, gap = 6 * px, phase = 0;
                        w = std::max(2.4f * px, 0.8f);
                        for (size_t i = 1; i < pts.size(); ++i) {
                            Vector2 a0 = pts[i - 1], d{pts[i].x - a0.x, pts[i].y - a0.y};
                            float L = std::hypot(d.x, d.y);
                            for (float t = -phase; t < L; t += dash + gap) {
                                float s0 = std::max(t, 0.0f), s1 = std::min(t + dash, L);
                                if (s1 > s0)
                                    DrawLineEx({a0.x + d.x * s0 / L, a0.y + d.y * s0 / L}, {a0.x + d.x * s1 / L, a0.y + d.y * s1 / L}, w, th.accent);
                            }
                            phase = std::fmod(phase + L, dash + gap);
                        }
                    } else {
                        for (size_t i = 1; i < pts.size(); ++i) {
                            DrawLineEx(pts[i - 1], pts[i], w * 2.2f, alpha(th.accent, 0.25f));
                            DrawLineEx(pts[i - 1], pts[i], w, th.accent);
                            DrawCircleV(pts[i], w / 2, th.accent);
                        }
                    }
                }
            }

            // 5) pedestrians: glow (dark theme), motion streak, body, heading
            const auto& ags = city->agents();
            const float body_px = 0.25f * cam.zoom;
            if (th.glow) {
                BeginBlendMode(BLEND_ADDITIVE);
                float s = std::max(14 * px, 2.4f);
                for (const auto& ag : ags) {
                    if (ag.state != State::Walking) continue;
                    Vector2 q = screen(crowd.position(ag.id));
                    if (!visible(q)) continue;
                    Color c = alpha(ag.kind == Kind::Tourist ? th.tourist : th.local, body_px < 2 ? 0.22f : 0.12f);
                    DrawTexturePro(halo, {0, 0, 64, 64}, {q.x - s / 2, q.y - s / 2, s, s}, {0, 0}, 0, c);
                }
                EndBlendMode();
            }
            for (const auto& ag : ags) {
                if (ag.state != State::Walking) continue;
                Vector2 q = screen(crowd.position(ag.id));
                if (!visible(q)) continue;
                Color c = ag.kind == Kind::Tourist ? th.tourist : th.local;
                float r = std::max(static_cast<float>(crowd.radius(ag.id)), (th.plan ? 1.8f : 1.5f) * px);
                Vec2 v = crowd.velocity(ag.id);
                if (abs_sq(v) > 0.01) {   // streak: where the pedestrian was ~2 s ago
                    Vector2 tail = screen(crowd.position(ag.id) - v * 2.0);
                    DrawLineEx(tail, q, std::max(r * 1.2f, 1.0f * px), alpha(c, 0.35f));
                }
                DrawCircleV(q, r, c);
                if (body_px >= 3.5f && abs_sq(v) > 0.01) {   // close up: a nose shows the walking direction
                    Vec2 d = normalize(v) * (r * 0.55);
                    DrawCircleV(screen(crowd.position(ag.id) + d), r * 0.42f, mix(c, WHITE, 0.55f));
                }
            }
        } else {
            // circle scenario: start ring, agents colored by walking direction
            DrawRing({0, 0}, static_cast<float>(circle_R) - 0.6f * px, static_cast<float>(circle_R) + 0.6f * px, 0, 360, 128,
                     alpha(th.faint, 0.6f));
            if (th.glow) {
                BeginBlendMode(BLEND_ADDITIVE);
                for (int i = 0; i < crowd.size(); ++i) {
                    Vector2 q = screen(crowd.position(i));
                    float s = static_cast<float>(crowd.radius(i)) * 5;
                    Color c = ColorFromHSV(static_cast<float>(std::atan2(-goals[i].y, goals[i].x) * 180 / M_PI + 360), 0.6f, 1.0f);
                    DrawTexturePro(halo, {0, 0, 64, 64}, {q.x - s / 2, q.y - s / 2, s, s}, {0, 0}, 0, alpha(c, 0.18f));
                }
                EndBlendMode();
            }
            for (int i = 0; i < crowd.size(); ++i) {
                Vector2 q = screen(crowd.position(i));
                float r = static_cast<float>(crowd.radius(i));
                Vec2 to_goal = goals[i] - crowd.position(i);
                // hue = direction to the goal, so the four "streams" crossing the center are easy to follow
                Color c = ColorFromHSV(static_cast<float>(std::atan2(-goals[i].y, goals[i].x) * 180 / M_PI + 360), 0.62f,
                                       th.dark ? 0.98f : 0.82f);
                Vec2 v = crowd.velocity(i);
                if (abs_sq(v) > 0.01) DrawLineEx(screen(crowd.position(i) - v * 1.5), q, r * 1.1f, alpha(c, 0.3f));
                DrawCircleV(q, r, abs_sq(to_goal) < 4 ? alpha(c, 0.45f) : c);
                if (abs_sq(v) > 0.01 && r * cam.zoom > 3)
                    DrawCircleV(screen(crowd.position(i) + normalize(v) * (r * 0.55)), r * 0.42f, mix(c, WHITE, 0.6f));
            }
        }
        EndMode2D();

        // ---------------- markers and labels (screen space)
        std::vector<Rectangle> placed;   // label boxes already drawn (no overlaps)
        if (show_hud) {
            placed.push_back(left_panel);
            if (city && show_mini) placed.push_back({mini.area.x - 8, 16, mini.area.width + 16, mini.area.height + 42});
        }
        auto try_label = [&](Vector2 at, float r, const std::string& name, const std::string& extra, int size, bool strong,
                             bool force) {
            // plan theme: small caps with a halo, no box (like a drawing); other themes: pill boxes
            const std::string nm = th.plan && strong ? upper(name) : name;
            const int nw = th.plan ? (strong ? SEMI : ITAL) : MED;
            const int sz = th.plan && strong ? size - 2 : size;
            const float sp = th.plan && strong ? 1.0f : g_fonts.spacing(sz);
            Vector2 m = measure_sp(nm, sz, nw, sp);
            float ew = extra.empty() ? 0 : measure(extra, sz, REG).x + 6;
            float h = sz + 8.0f, w = m.x + ew + (th.plan ? 4 : 16);
            for (int side = 0; side < 2; ++side) {
                Rectangle box = side == 0 ? Rectangle{at.x + r + 6, at.y - h / 2, w, h} : Rectangle{at.x - r - 6 - w, at.y - h / 2, w, h};
                bool ok = box.x > 0 && box.x + w < W && box.y > 0 && box.y + h < H;
                for (const auto& o : placed) ok = ok && !CheckCollisionRecs(box, o);
                if (!ok && !(force && side == 1)) continue;
                placed.push_back(box);
                if (th.plan) {
                    Color c = strong ? th.ink : th.muted;
                    text_halo(nm, {box.x + 2 + m.x / 2, box.y + h / 2}, 0, sz, nw, sp, c, th.bg);
                    if (!extra.empty())
                        text_halo(extra, {box.x + 2 + m.x + 6 + (ew - 6) / 2, box.y + h / 2}, 0, sz, REG, 0, th.terra, th.bg);
                } else {
                    pill(box, alpha(th.panel, strong ? (th.dark ? 0.86f : 0.92f) : 0.62f));
                    text(nm, box.x + 8, box.y + 4, sz, nw, strong ? th.ink : th.muted);
                    if (!extra.empty()) text(extra, box.x + 8 + m.x + 6, box.y + 4, sz, REG, th.muted);
                }
                return;
            }
        };

        if (city) {
            // entries (transit stops, hotels): small squares
            for (size_t i = 0; i < city->entries().size(); ++i) {
                const Entry& e = city->entries()[i];
                Vector2 s = GetWorldToScreen2D(screen(e.p), cam);
                if (s.x < -20 || s.y < -20 || s.x > W + 20 || s.y > H + 20) continue;
                bool hv = hover == HoverKind::Entry && hover_id == static_cast<int>(i);
                float r = hv ? 6 : 4.5f;
                if (th.plan) {   // stop symbol: white square with a dark frame
                    DrawRectangleRec({s.x - r, s.y - r, 2 * r, 2 * r}, th.sidewalk);
                    DrawRectangleLinesEx({s.x - r, s.y - r, 2 * r, 2 * r}, 1.4f, th.entry);
                    DrawRectangleRec({s.x - 1.5f, s.y - 1.5f, 3, 3}, th.entry);
                } else {
                    DrawRectangleRounded({s.x - r - 1.5f, s.y - r - 1.5f, 2 * r + 3, 2 * r + 3}, 0.4f, 4, th.bg);
                    DrawRectangleRounded({s.x - r, s.y - r, 2 * r, 2 * r}, 0.4f, 4, th.entry);
                }
            }
            // attractions: ring = how full (inside / capacity), size = popularity
            std::vector<int> order(city->pois().size());
            for (size_t i = 0; i < order.size(); ++i) order[i] = static_cast<int>(i);
            std::sort(order.begin(), order.end(), [&](int x, int y) { return city->pois()[x].popularity > city->pois()[y].popularity; });
            const double tnow = GetTime();
            for (int i : order) {
                const Poi& p = city->pois()[i];
                Vector2 s = GetWorldToScreen2D(screen(p.p), cam);
                if (s.x < -30 || s.y < -30 || s.x > W + 30 || s.y > H + 30) continue;
                double x = p.inside / p.capacity;
                bool hv = hover == HoverKind::Poi && hover_id == i;
                float R = static_cast<float>(7 + 6 * p.popularity) + (hv ? 2 : 0);
                Color oc = occupancy_color(std::min(1.0, x), th);
                if (x > 0.8) {   // nearly full: pulse
                    float ph = static_cast<float>(std::fmod(tnow, 1.4) / 1.4);
                    DrawRing(s, R + 2 + 10 * ph, R + 4 + 10 * ph, 0, 360, 48, alpha(oc, 0.5f * (1 - ph)));
                }
                if (th.plan) {   // drawing style: thin ink ring, occupancy arc, solid core
                    DrawCircleV(s, R + 3, alpha(th.sidewalk, 0.92f));
                    DrawRing(s, R + 2.2f, R + 3.2f, 0, 360, 48, th.ink);
                    if (x > 0.002) DrawRing(s, R - 1.0f, R + 1.6f, -90, -90 + 360 * static_cast<float>(std::min(1.0, x)), 48, oc);
                    DrawCircleV(s, R - 3.2f, oc);
                    DrawCircleV(s, 1.6f, th.sidewalk);
                } else {
                    DrawCircleV({s.x, s.y + 2}, R + 4, th.shadow);
                    DrawCircleV(s, R + 3, th.panel);
                    DrawRing(s, R - 1.5f, R + 1.8f, 0, 360, 48, alpha(th.faint, 0.35f));
                    if (x > 0.002) DrawRing(s, R - 1.5f, R + 1.8f, -90, -90 + 360 * static_cast<float>(std::min(1.0, x)), 48, oc);
                    DrawCircleV(s, R - 4.5f, alpha(oc, th.dark ? 0.9f : 0.85f));
                    DrawCircleV(s, 2.2f, th.panel);
                }
                placed.push_back({s.x - R - 3, s.y - R - 3, 2 * R + 6, 2 * R + 6});
            }
            if (labels) {
                for (int i : order) {
                    const Poi& p = city->pois()[i];
                    Vector2 s = GetWorldToScreen2D(screen(p.p), cam);
                    if (s.x < -30 || s.y < -30 || s.x > W + 30 || s.y > H + 30) continue;
                    float R = static_cast<float>(7 + 6 * p.popularity);
                    try_label(s, R + 3, p.name, std::to_string(p.inside), 13, true, false);
                }
                if (cam.zoom > 0.45f) {   // street names along the streets
                    const Color sc = th.plan ? th.muted : alpha(th.muted, 0.9f);
                    const Color halo = th.plan ? th.sidewalk : th.bg;
                    int drawn = 0;
                    for (const auto& l : street_labels) {
                        if (drawn > 140) break;
                        Vector2 sp = GetWorldToScreen2D(l.at, cam);
                        if (sp.x < 0 || sp.y < 0 || sp.x > W || sp.y > H) continue;
                        const int fs = l.rank == 0 ? 12 : 11;
                        Vector2 m = measure_sp(l.name, fs, ITAL, 0.3f);
                        if (l.length * cam.zoom < m.x + 30) continue;
                        float ca = std::fabs(std::cos(l.angle * DEG2RAD)), sa = std::fabs(std::sin(l.angle * DEG2RAD));
                        float bw = ca * m.x + sa * m.y, bh = sa * m.x + ca * m.y;
                        Rectangle box{sp.x - bw / 2, sp.y - bh / 2, bw, bh};
                        bool ok = true;
                        for (const auto& o : placed) ok = ok && !CheckCollisionRecs(box, o);
                        if (!ok) continue;
                        placed.push_back(box);
                        text_halo(l.name, sp, l.angle, fs, ITAL, 0.3f, sc, halo);
                        ++drawn;
                    }
                }
                if (cam.zoom > 0.25f)   // entries only when zoomed in a bit
                    for (const auto& e : city->entries()) {
                        Vector2 s = GetWorldToScreen2D(screen(e.p), cam);
                        if (s.x < 0 || s.y < 0 || s.x > W || s.y > H) continue;
                        try_label(s, 6, e.name, "", 12, false, false);
                    }
            }
            // selected pedestrian: pulsing ring + destination flag
            if (selected >= 0) {
                const Agent& ag = city->agents()[selected];
                if (ag.state == State::Walking) {
                    Vector2 s = GetWorldToScreen2D(screen(crowd.position(ag.id)), cam);
                    float ph = static_cast<float>(std::fmod(GetTime(), 1.2) / 1.2);
                    DrawRing(s, 7 + 8 * ph, 9 + 8 * ph, 0, 360, 36, alpha(th.accent, 1 - ph));
                    DrawRing(s, 6, 8, 0, 360, 36, th.accent);
                }
            }
        }

        // ---------------- tooltip
        auto tooltip = [&](const std::vector<std::pair<std::string, std::string>>& rows, const std::string& title) {
            float w = measure(title, 14, SEMI).x;
            for (const auto& [k, v] : rows) w = std::max(w, measure(k, 12).x + measure(v, 12, MED).x + 18);
            w += 24;
            float h = 32 + 18.0f * rows.size() + 4;
            float x = std::min(mouse.x + 16, W - w - 8), y = std::min(mouse.y + 16, H - h - 8);
            card({x, y, w, h}, th, 9);
            text(title, x + 12, y + 9, 14, SEMI, th.ink);
            float yy = y + 32;
            for (const auto& [k, v] : rows) {
                text(k, x + 12, yy, 12, REG, th.muted);
                text_right(v, x + w - 12, yy, 12, MED, th.ink);
                yy += 18;
            }
        };
        if (city && !dragging) {
            if (hover == HoverKind::Poi) {
                const Poi& p = city->pois()[hover_id];
                tooltip({{"inside now", thousands(p.inside) + " / " + thousands(static_cast<long>(p.capacity))},
                         {"fill", fmt("%.0f %%", 100.0 * p.inside / p.capacity)},
                         {"visits so far", thousands(p.visits)},
                         {"peak fill", fmt("%.0f %%", 100.0 * p.peak_ratio)},
                         {"typical visit", fmt("%.0f min", p.visit_min)},
                         {"", "click to fly here"}},
                        p.name);
            } else if (hover == HoverKind::Entry) {
                const Entry& e = city->entries()[hover_id];
                tooltip({{"type", "entry / exit point"}, {"weight", fmt("%.1f", e.weight)}}, e.name);
            } else if (hover == HoverKind::Agent) {
                const Agent& ag = city->agents()[hover_id];
                tooltip({{"speed", fmt("%.2f m/s", norm(crowd.velocity(ag.id)))}, {"", "click to show the route"}},
                        ag.kind == Kind::Tourist ? "Tourist" : "Local");
            } else if (hover == HoverKind::Street) {
                const Edge& e = city->graph().edges()[hover_id];
                double rho = city->edge_density()[hover_id];
                tooltip({{"type", e.highway},
                         {"walkable width", fmt("%.1f m", e.width)},
                         {"density", fmt("%.2f /m²", rho)},
                         {"walking speed", fmt("%.0f %% of free", 100 * weidmann_rel_speed(rho))}},
                        e.name.empty() ? "Unnamed " + e.highway : e.name);
            }
        }

        // ================================================================ HUD
        if (show_hud) {
            // ---------------- left panel
            card(left_panel, th);
            float x = LX + 18, y = LY + 16, iw = LW - 36;
            // logo: three pedestrians in a mint circle
            DrawCircleV({x + 14, y + 13}, 14, th.mint);
            for (int i = 0; i < 3; ++i) DrawCircleV({x + 8.0f + 6 * i, y + 13 + (i == 1 ? -3.0f : 2.0f)}, 2.4f, th.panel);
            if (th.plan) DrawTextEx(g_fonts.get(SEMI, 15), "CROWDLESS BELGRADE", {x + 38, y + 1}, 15, 1.6f, th.ink);
            else text("CrowdLess Belgrade", x + 38, y - 1, 18, SEMI, th.ink);
            std::string sub = city ? run_name + "  •  " + city->routing() + " routing" : "own ORCA  •  circle scenario";
            text(fit(sub, iw - 38, 12), x + 38, y + 20, 12, REG, th.muted);
            y += 46;

            // clock + play state
            bool finished = city && city->done();
            std::string big = city ? clock_str(city->clock_s()) : fmt("t = %.1f s", demo->time());
            text(big, x, y, 34, th.plan ? MED : SEMI, th.ink);
            std::string st = finished ? "done" : paused ? "paused" : fmt(speed < 1 ? "%.2g×" : "%.0f×", speed);
            float sw = measure(st, 12, SEMI).x + 30;
            Rectangle sp{x + iw - sw, y + 10, sw, 22};
            pill(sp, finished ? alpha(th.mint, 0.22f) : paused ? alpha(th.accent, 0.22f) : th.chip);
            play_icon(sp.x + 10, sp.y + 6, paused || finished, finished ? th.mint : paused ? th.accent : th.ink);
            text(st, sp.x + 23, sp.y + 4, 12, SEMI, th.ink);
            y += 44;

            if (city) {   // progress through the simulated window
                float f = static_cast<float>(std::clamp(city->time() / city->duration(), 0.0, 1.0));
                pill({x, y, iw, 5}, th.chip);
                if (f > 0) pill({x, y, std::max(5.0f, iw * f), 5}, th.mint);
                double t0 = city->clock_s() - city->time();
                text(clock_str(t0).substr(0, 5), x, y + 10, 11, REG, th.faint);
                text_right(clock_str(t0 + city->duration()).substr(0, 5), x + iw, y + 10, 11, REG, th.faint);
                y += 34;
            }
            divider(x, y, iw, th);
            y += 12;

            // stat tiles
            auto tile = [&](float tx, float ty, const std::string& value, const std::string& label, Color dot) {
                text(value, tx, ty, 22, SEMI, th.ink);
                DrawCircleV({tx + 4, ty + 36}, 4, dot);
                text(label, tx + 13, ty + 29, 12, REG, th.muted);
            };
            float cw = iw / 2;
            if (city) {
                int walking_t = 0, walking_l = 0, visiting = 0, done = 0;
                for (const auto& ag : city->agents()) {
                    if (ag.state == State::Walking) (ag.kind == Kind::Tourist ? walking_t : walking_l)++;
                    visiting += ag.state == State::Visiting;
                    done += ag.state == State::Done;
                }
                tile(x, y, thousands(walking_t), "tourists walking", th.tourist);
                tile(x + cw, y, thousands(walking_l), "locals walking", th.local);
                tile(x, y + 56, thousands(visiting), "at attractions", th.mint);
                tile(x + cw, y + 56, thousands(done), "trips finished", th.faint);
                y += 112;
                divider(x, y, iw, th);
                y += 12;

                // chart: pedestrians on the streets
                heading("On the streets", x, y, th);
                {
                    float lx2 = x + iw - measure("locals", 11).x;
                    text("locals", lx2, y + 1, 11, REG, th.muted);
                    DrawCircleV({lx2 - 7, y + 8}, 3, th.local);
                    float tx2 = lx2 - 18 - measure("tourists", 11).x;
                    text("tourists", tx2, y + 1, 11, REG, th.muted);
                    DrawCircleV({tx2 - 7, y + 8}, 3, th.tourist);
                }
                float mx = 1;
                for (size_t i = 0; i < hist.tourists.size(); ++i) mx = std::max({mx, hist.tourists[i], hist.locals[i]});
                Rectangle cr{x, y + 20, iw, 54};
                DrawRectangleRec({cr.x, cr.y + cr.height, cr.width, 1}, th.border);
                sparkline(cr, hist.locals, mx * 1.15f, th.local, true);
                sparkline(cr, hist.tourists, mx * 1.15f, th.tourist, true);
                if (hist.tourists.size() < 2) text("collecting data…", x, cr.y + 18, 12, REG, th.faint);
                y += 86;

                // chart: peak density, with the 1 /m2 line where walking clearly slows down
                heading("Peak street density", x, y, th);
                text_right(fmt("%.2f /m²", hot.peak), x + iw, y, 12, SEMI, th.ink);
                Rectangle dr{x, y + 20, iw, 38};
                float dmax = 0.25f;   // scale to the data; reference lines appear once densities get close
                for (float v : hist.peak) dmax = std::max(dmax, v * 1.25f);
                for (float ref : {0.5f, 1.0f, 1.5f, 2.0f}) {
                    if (ref > dmax) break;
                    float y1 = dr.y + dr.height * (1 - ref / dmax);
                    for (float dx = 0; dx < iw; dx += 6) DrawRectangleRec({dr.x + dx, y1, 3, 1}, alpha(th.faint, 0.5f));
                    text(fmt("%.1f", ref), dr.x + iw - 18, y1 - 12, 10, REG, th.faint);
                }
                DrawRectangleRec({dr.x, dr.y + dr.height, dr.width, 1}, th.border);
                sparkline(dr, hist.peak, dmax, density_color(std::max(0.6, hot.peak), th.street_minor), true);
                y += 70;
                divider(x, y, iw, th);
                y += 12;

                // busiest streets right now
                heading("Busiest streets now", x, y, th);
                y += 22;
                if (hot.busiest.empty()) text("nobody on the streets yet", x, y, 12, REG, th.faint);
                for (const auto& [name, rho] : hot.busiest) {
                    float bw = 58;
                    text(fit(name, iw - bw - 52, 12), x, y, 12, REG, th.ink);
                    Rectangle bar{x + iw - bw - 36, y + 5, bw, 5};
                    pill(bar, th.chip);
                    pill({bar.x, bar.y, std::max(5.0f, bw * static_cast<float>(std::min(1.0, rho / 2))), 5},
                         density_color(std::max(0.2, rho), th.street_minor));
                    text_right(fmt("%.2f", rho), x + iw, y, 12, MED, th.muted);
                    y += 18;
                }
                y += 8;
                divider(x, y, iw, th);
                text(fmt("step %.2f ms", crowd.last_timing().total()) + fmt("  •  ORCA %.2f ms", crowd.last_timing().orca_ms) +
                         "  •  " + std::to_string(GetFPS()) + " fps",
                     x, y + 9, 11, REG, th.faint);
            } else {
                int arrived = 0;
                double vsum = 0;
                for (int i = 0; i < demo->size(); ++i) {
                    arrived += abs_sq(goals[i] - demo->position(i)) < 4;
                    vsum += norm(demo->velocity(i));
                }
                tile(x, y, thousands(demo->size()), "agents", th.mint);
                tile(x + cw, y, thousands(arrived), "arrived", th.faint);
                tile(x, y + 56, fmt("%.2f m/s", vsum / std::max(1, demo->size())), "mean speed", th.local);
                tile(x + cw, y + 56, fmt("%.2f ms", demo->last_timing().total()), "per step", th.tourist);
                y += 112;
                divider(x, y, iw, th);
                // hue wheel: color = direction each agent is heading to
                Vector2 c{x + 16, y + 34};
                for (int d = 0; d < 360; d += 10)
                    DrawRing(c, 9, 15, static_cast<float>(d), static_cast<float>(d + 11), 4, ColorFromHSV(static_cast<float>(d), 0.62f, th.dark ? 0.98f : 0.82f));
                text("color = direction of the goal", x + 42, y + 21, 12, MED, th.ink);
                text("every agent walks to the opposite side", x + 42, y + 37, 12, REG, th.muted);
            }

            // ---------------- mini-map (top right)
            if (city && show_mini) {
                Rectangle mc{mini.area.x - 8, 16, mini.area.width + 16, mini.area.height + 42};
                card(mc, th);
                heading("Overview", mc.x + 10, mc.y + 9, th);
                text_right("M", mc.x + mc.width - 10, mc.y + 9, 11, REG, th.faint);
                DrawTexturePro(mini.tex.texture, {0, 0, static_cast<float>(mini.tex.texture.width), static_cast<float>(-mini.tex.texture.height)},
                               mini.area, {0, 0}, 0, WHITE);
                for (int k : hot.edges) {
                    const Edge& e = city->graph().edges()[k];
                    DrawLineEx(mini.to_screen(city->graph().node(e.u)), mini.to_screen(city->graph().node(e.v)), 2,
                               density_color(city->edge_density()[k], th.street_minor));
                }
                for (const auto& p : city->pois())
                    if (CheckCollisionPointRec(mini.to_screen(p.p), mini.area))
                        DrawCircleV(mini.to_screen(p.p), 2.2f, occupancy_color(std::min(1.0, p.inside / p.capacity), th));
                // the part of the city the main view shows
                Vector2 a0 = mini.to_screen(world(GetScreenToWorld2D({0, 0}, cam)));
                Vector2 a1 = mini.to_screen(world(GetScreenToWorld2D({W, H}, cam)));
                Rectangle vr{std::max(a0.x, mini.area.x), std::max(a0.y, mini.area.y), 0, 0};
                vr.width = std::min(a1.x, mini.area.x + mini.area.width) - vr.x;
                vr.height = std::min(a1.y, mini.area.y + mini.area.height) - vr.y;
                if (vr.width > 1 && vr.height > 1) {
                    DrawRectangleRec(vr, alpha(th.accent, 0.10f));
                    DrawRectangleLinesEx(vr, 1.5f, th.accent);
                } else if (vr.width > -40) {   // zoomed in very far: a dot
                    DrawCircleV({(a0.x + a1.x) / 2, (a0.y + a1.y) / 2}, 3, th.accent);
                }
                if (selected >= 0 && city->agents()[selected].state == State::Walking)
                    DrawCircleV(mini.to_screen(crowd.position(city->agents()[selected].id)), 3, th.accent);
            }

            // ---------------- legend (bottom right)
            if (city) {
                const bool map_rows = basemap.has_areas();
                float lh = 128 + (map_rows ? 50.0f : 0.0f);
                legend_rect = {RX, H - lh - 52, RW, lh};
                card(legend_rect, th);
                float lx = RX + 14, ly = legend_rect.y + 12, lw = RW - 28;
                heading(th.plan ? "Legend" : "Pedestrians per m² on a street", lx, ly, th);
                if (th.plan) text_right("pedestrians / m²", lx + lw, ly, 11, ITAL, th.muted);
                for (int i = 0; i < static_cast<int>(lw); ++i)
                    DrawRectangleRec({lx + i, ly + 22, 1, 8}, density_color(2.0 * i / lw, th.plan ? th.sidewalk : th.street_minor));
                if (th.plan) DrawRectangleLinesEx({lx, ly + 22, lw, 8}, 1, th.border);
                for (double v : {0.0, 0.5, 1.0, 1.5, 2.0}) {
                    float tx = lx + static_cast<float>(lw * v / 2);
                    std::string s = v == 2.0 ? "2+" : fmt("%.1f", v);
                    if (v == 0) s = "0";
                    float w = measure(s, 10).x;
                    text(s, std::clamp(tx - w / 2, lx, lx + lw - w), ly + 34, 10, REG, th.muted);
                }
                ly += 56;
                DrawCircleV({lx + 5, ly + 7}, 4.5f, th.tourist);
                text("tourist", lx + 15, ly, 12, REG, th.ink);
                DrawCircleV({lx + 85, ly + 7}, 4.5f, th.local);
                text("local", lx + 95, ly, 12, REG, th.ink);
                if (th.plan) {
                    DrawRectangleRec({lx + 148, ly + 2.5f, 9, 9}, th.sidewalk);
                    DrawRectangleLinesEx({lx + 148, ly + 2.5f, 9, 9}, 1.3f, th.entry);
                } else {
                    DrawRectangleRounded({lx + 148, ly + 2.5f, 9, 9}, 0.4f, 4, th.entry);
                }
                text("entry", lx + 162, ly, 12, REG, th.ink);
                ly += 24;
                DrawRing({lx + 6, ly + 8}, 4.5f, 7.5f, 0, 360, 24, alpha(th.faint, 0.35f));
                DrawRing({lx + 6, ly + 8}, 4.5f, 7.5f, -90, 150, 24, occupancy_color(0.66, th));
                text("attraction  •  ring = how full it is", lx + 18, ly + 1, 12, REG, th.ink);
                if (map_rows) {   // the map layer
                    ly += 26;
                    divider(lx, ly - 6, lw, th);
                    auto swatch = [&](float sx, Color c, const char* name, bool frame) {
                        DrawRectangleRec({sx, ly + 2, 12, 10}, c);
                        if (frame) DrawRectangleLinesEx({sx, ly + 2, 12, 10}, 1, th.map.building_edge);
                        text(name, sx + 17, ly, 12, REG, th.ink);
                    };
                    swatch(lx, th.map.building, "building", true);
                    swatch(lx + 84, th.map.green, "park", false);
                    swatch(lx + 150, th.map.water, "water", false);
                    ly += 20;
                    swatch(lx, th.street_ped, "pedestrian", false);
                    DrawCircleV({lx + 90, ly + 7}, 5.5f, th.map.tree);
                    DrawRing({lx + 90, ly + 7}, 4.6f, 5.6f, 0, 360, 20, alpha(th.ink, 0.35f));
                    text("tree", lx + 101, ly, 12, REG, th.ink);
                    DrawRectangleRec({lx + 150, ly + 2, 12, 10}, th.map.shadow);
                    text("shadow", lx + 167, ly, 12, REG, th.ink);
                }
            }

            // ---------------- selected pedestrian card
            if (city && selected >= 0) {
                const Agent& ag = city->agents()[selected];
                const int P = static_cast<int>(city->pois().size());
                std::string dest = "—";
                if (ag.state != State::Done) {
                    int t = ag.plan[ag.plan_pos];
                    dest = t < P ? city->pois()[t].name : city->entries()[t - P].name + " (exit)";
                }
                std::string state = ag.state == State::Walking ? "walking to" : ag.state == State::Visiting ? "visiting" : "trip finished";
                std::vector<std::pair<std::string, std::string>> rows = {
                    {"speed now / preferred", fmt("%.2f", norm(crowd.velocity(ag.id))) + fmt(" / %.2f m/s", ag.pref_speed)},
                    {"walked", fmt("%.0f m", ag.dist_m) + fmt(" in %.0f min", ag.walk_s / 60)},
                    {"lost to crowding", fmt("%.0f s", std::max(0.0, ag.crowd_delay_s()))},
                    {"stops", std::to_string(std::min(ag.plan_pos + 1, ag.plan.size())) + " of " + std::to_string(ag.plan.size())}};
                float h = 74 + 18.0f * rows.size() + 30;
                float top = legend_rect.y - h - 12;
                sel_rect = {RX, top, RW, h};
                card(sel_rect, th);
                float sx = RX + 14, sy = top + 12, sw2 = RW - 28;
                DrawCircleV({sx + 6, sy + 9}, 6, ag.kind == Kind::Tourist ? th.tourist : th.local);
                text(ag.kind == Kind::Tourist ? "Tourist" : "Local", sx + 18, sy, 15, SEMI, th.ink);
                text_right("#" + std::to_string(selected), sx + sw2, sy + 2, 12, REG, th.faint);
                text(state, sx, sy + 24, 12, REG, th.muted);
                text(fit(dest, sw2, 14, MED), sx, sy + 40, 14, MED, ag.state == State::Walking ? th.accent : th.ink);
                sy += 66;
                for (const auto& [k, v] : rows) {
                    text(k, sx, sy, 12, REG, th.muted);
                    text_right(v, sx + sw2, sy, 12, MED, th.ink);
                    sy += 18;
                }
                key_hint(sx, sy + 6, "F", follow ? "following (F to stop)" : "follow this pedestrian", th);
            }

            // ---------------- scale bar, map scale (1 : N at 96 dpi) and north arrow (bottom left)
            {
                double m = nice_length(110 / cam.zoom);
                float len = static_cast<float>(m * cam.zoom);
                float bx = 64, by = H - 58;
                std::string s = m >= 1000 ? fmt("%.0f km", m / 1000) : fmt("%.0f m", m);
                if (th.plan) {   // alternating black and white blocks, like on a drawing
                    for (int i = 0; i < 4; ++i)
                        DrawRectangleRec({bx + len * i / 4, by - 2, len / 4, 4}, i % 2 ? th.sidewalk : th.ink);
                    DrawRectangleLinesEx({bx, by - 2, len, 4}, 1, th.ink);
                } else {
                    DrawRectangleRec({bx, by, len, 2}, th.ink);
                    DrawRectangleRec({bx, by - 4, 2, 6}, th.ink);
                    DrawRectangleRec({bx + len - 2, by - 4, 2, 6}, th.ink);
                }
                text(s, bx + len + 8, by - 8, 12, MED, th.ink);
                double ratio = 3779.5 / cam.zoom;   // 1 m on screen at 96 dpi = 3779.5 px
                double nice = nice_length(ratio * 0.8);
                for (double c : {1.0, 2.5, 5.0, 10.0}) {
                    double v = c * std::pow(10.0, std::floor(std::log10(ratio)));
                    if (v >= ratio * 0.75) { nice = v; break; }
                }
                text("1 : " + thousands(static_cast<long>(nice)), bx, by + 8, 11, th.plan ? ITAL : REG, th.muted);
                // north arrow
                Vector2 c{34, by + 2};
                DrawRing(c, 15, 16.2f, 0, 360, 40, th.ink);
                DrawTriangle({c.x, c.y - 13}, {c.x - 5.5f, c.y + 7}, {c.x, c.y + 3}, th.ink);
                DrawTriangle({c.x, c.y - 13}, {c.x, c.y + 3}, {c.x + 5.5f, c.y + 7}, th.plan ? th.sidewalk : th.bg);
                DrawTriangleLines({c.x, c.y - 13}, {c.x, c.y + 3}, {c.x + 5.5f, c.y + 7}, th.ink);
                text("N", c.x - measure("N", 11, SEMI).x / 2, c.y - 32, 11, SEMI, th.ink);
            }

            // ---------------- control hints (bottom)
            {
                std::vector<std::pair<std::string, std::string>> keys = {
                    {"Space", paused ? "play" : "pause"}, {"↑↓", "speed"}, {"Wheel", "zoom"}, {"Drag", "pan"},
                    {"Click", "pedestrian / attraction"}, {"D", "density"}, {"L", "labels"}, {"T", next_theme(th).name},
                    {"H", "hide panels"}, {"R", "reset view"}};
                if (!city) keys = {{"Space", paused ? "play" : "pause"}, {"↑↓", "speed"}, {"Wheel", "zoom"},
                                   {"Drag", "pan"}, {"T", next_theme(th).name}, {"H", "hide panels"}, {"R", "reset view"}};
                float total = 0;
                for (const auto& [k, l] : keys) total += key_hint(0, 0, k, l, th, false);
                while (total > W - 40 && keys.size() > 4) {
                    total -= key_hint(0, 0, keys.back().first, keys.back().second, th, false);
                    keys.pop_back();
                }
                float kx = std::max(16.0f, (W - total) / 2), ky = H - 32;
                Rectangle bar{kx - 10, ky - 7, total + 12, 34};
                card(bar, th, 10);
                for (const auto& [k, l] : keys) kx += key_hint(kx, ky, k, l, th);
            }
        } else {
            text("H  show panels", 16, H - 28, 12, REG, th.muted);
        }
        EndDrawing();

        if (!a.screenshot.empty()) {
            static int frames = 0;
            if (++frames == 3) {
                Image img = LoadImageFromScreen();
                ExportImage(img, a.screenshot.c_str());
                UnloadImage(img);
                break;
            }
        }
    }
    mini.unload();
    UnloadTexture(halo);
    g_fonts.unload();
    CloseWindow();
    return 0;
}
