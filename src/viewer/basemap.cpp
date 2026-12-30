// basemap.cpp — see basemap.hpp.
#include "basemap.hpp"

#include <raymath.h>
#include <rlgl.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

#include "third_party/earcut.hpp"

namespace cm {

namespace {
constexpr float kZ = -0.5f;                                    // inside the 2D orthographic depth range
const Vector2 kSun = Vector2Normalize({1.0f, 0.8f});          // shadows fall to the south-east (drawing coords)
constexpr float kShadowPerLevel = 1.2f;                        // shadow length [m] per building level
}

float Basemap::rnd() {   // xorshift64*: same trees every run
    rng_ ^= rng_ >> 12, rng_ ^= rng_ << 25, rng_ ^= rng_ >> 27;
    return static_cast<float>((rng_ * 2685821657736338717ULL) >> 40) / static_cast<float>(1ULL << 24);
}

void Basemap::Buf::vert(float x, float y, unsigned char shade, float u, float w) {
    v.insert(v.end(), {x, y, kZ});
    t.insert(t.end(), {u, w});
    c.insert(c.end(), {shade, shade, shade, 255});
}

Basemap::Tile& Basemap::tile_at(float x, float y) {
    int ix = std::clamp(static_cast<int>((x - x0_) / tile_), 0, nx_ - 1);
    int iy = std::clamp(static_cast<int>((y - y0_) / tile_), 0, ny_ - 1);
    return tiles_[static_cast<size_t>(iy) * nx_ + ix];
}

void Basemap::grow(Tile& t, float x, float y) {
    if (t.empty) {
        t.box = {x, y, 0, 0};
        t.empty = false;
        return;
    }
    float x1 = std::max(t.box.x + t.box.width, x), y1 = std::max(t.box.y + t.box.height, y);
    t.box.x = std::min(t.box.x, x), t.box.y = std::min(t.box.y, y);
    t.box.width = x1 - t.box.x, t.box.height = y1 - t.box.y;
}

void Basemap::add_tree(float x, float y, float r, unsigned char shade) {
    Tile& t = tile_at(x, y);
    auto quad = [&](Buf& b, float cx, float cy, float rr, unsigned char s) {
        b.vert(cx - rr, cy - rr, s, 0, 0), b.vert(cx + rr, cy - rr, s, 1, 0), b.vert(cx + rr, cy + rr, s, 1, 1);
        b.vert(cx - rr, cy - rr, s, 0, 0), b.vert(cx + rr, cy + rr, s, 1, 1), b.vert(cx - rr, cy + rr, s, 0, 1);
    };
    quad(t.buf[L_TREE_SHADOW], x + kSun.x * r * 0.55f, y + kSun.y * r * 0.55f, r * 1.02f, 255);
    quad(t.buf[L_TREE], x, y, r, shade);
    grow(t, x - r, y - r);
    grow(t, x + r * 1.6f, y + r * 1.6f);
    ++n_trees_;
}

void Basemap::add_area(const std::string& kind, double levels, std::vector<std::vector<Vector2>>& rings) {
    Layer layer = kind == "building" ? L_BUILDING : kind == "water" ? L_WATER : kind == "wood" ? L_WOOD
                : kind == "plaza" ? L_PLAZA : L_GREEN;
    // triangulate (outer ring + holes)
    std::vector<std::vector<std::array<double, 2>>> poly;
    std::vector<Vector2> flat;
    for (const auto& r : rings) {
        poly.emplace_back();
        for (const auto& p : r) poly.back().push_back({p.x, p.y}), flat.push_back(p);
    }
    std::vector<uint32_t> idx = mapbox::earcut<uint32_t>(poly);
    if (idx.empty()) return;
    float cx = 0, cy = 0;
    for (const auto& p : rings[0]) cx += p.x, cy += p.y;
    cx /= rings[0].size(), cy /= rings[0].size();
    Tile& t = tile_at(cx, cy);
    unsigned char shade = layer == L_BUILDING ? static_cast<unsigned char>(236 + 19 * rnd())
                        : layer == L_WATER ? 255 : static_cast<unsigned char>(238 + 17 * rnd());
    for (uint32_t i : idx) {
        t.buf[layer].vert(flat[i].x, flat[i].y, shade);
        grow(t, flat[i].x, flat[i].y);
    }
    ++n_areas_;

    if (layer == L_WATER) {
        for (const auto& r : rings) t.shores.push_back(r);
        return;
    }
    if (layer == L_GREEN || layer == L_WOOD) {   // trees scattered inside parks and woods
        const float spacing = layer == L_WOOD ? 9.0f : 17.0f, keep = layer == L_WOOD ? 0.9f : 0.5f;
        int budget = layer == L_WOOD ? 6000 : 3000;
        for (size_t k = 0; k + 2 < idx.size() && budget > 0; k += 3) {
            Vector2 a = flat[idx[k]], b = flat[idx[k + 1]], c = flat[idx[k + 2]];
            float area = std::fabs((b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y)) / 2;
            float expect = area / (spacing * spacing) * keep;
            int n = static_cast<int>(expect) + (rnd() < expect - std::floor(expect) ? 1 : 0);
            for (int j = 0; j < n && budget > 0; ++j, --budget) {
                float u = rnd(), v = rnd();
                if (u + v > 1) u = 1 - u, v = 1 - v;
                float r = layer == L_WOOD ? 2.6f + 1.0f * rnd() : 3.0f + 1.6f * rnd();
                add_tree(a.x + u * (b.x - a.x) + v * (c.x - a.x), a.y + u * (b.y - a.y) + v * (c.y - a.y), r,
                         static_cast<unsigned char>((layer == L_WOOD ? 200 : 215) + 40 * rnd()));
            }
        }
        return;
    }
    if (layer != L_BUILDING) return;

    // shadow: the strip swept by every wall that faces away from the sun
    ++n_buildings_;
    const float L = std::min(45.0f, static_cast<float>(levels) * kShadowPerLevel);
    for (size_t ri = 0; ri < rings.size(); ++ri) {
        const auto& r = rings[ri];
        double A = 0;
        for (size_t i = 0; i < r.size(); ++i) {
            const Vector2 &p = r[i], &q = r[(i + 1) % r.size()];
            A += static_cast<double>(p.x) * q.y - static_cast<double>(q.x) * p.y;
        }
        // left side of an edge is the ring's inside when A > 0; holes have the building outside
        bool left_is_building = (A > 0) == (ri == 0);
        for (size_t i = 0; i < r.size(); ++i) {
            Vector2 p = r[i], q = r[(i + 1) % r.size()];
            Vector2 d{q.x - p.x, q.y - p.y};
            Vector2 out = left_is_building ? Vector2{d.y, -d.x} : Vector2{-d.y, d.x};
            if (out.x * kSun.x + out.y * kSun.y <= 0) continue;
            Vector2 p2{p.x + kSun.x * L, p.y + kSun.y * L}, q2{q.x + kSun.x * L, q.y + kSun.y * L};
            Buf& s = t.buf[L_SHADOW];
            s.vert(p.x, p.y, 255), s.vert(q.x, q.y, 255), s.vert(q2.x, q2.y, 255);
            s.vert(p.x, p.y, 255), s.vert(q2.x, q2.y, 255), s.vert(p2.x, p2.y, 255);
            grow(t, p2.x, p2.y);
        }
        t.outlines.push_back(r);
        Rectangle bb{r[0].x, r[0].y, 0, 0};
        for (const auto& p : r) {
            float x1 = std::max(bb.x + bb.width, p.x), y1 = std::max(bb.y + bb.height, p.y);
            bb.x = std::min(bb.x, p.x), bb.y = std::min(bb.y, p.y);
            bb.width = x1 - bb.x, bb.height = y1 - bb.y;
        }
        t.outline_box.push_back(bb);
    }
}

void Basemap::load(const std::string& areas_csv, const StreetGraph& g, const std::vector<uint8_t>& tree_street,
                   const std::vector<float>& road_width, const Projection& proj) {
    // tile grid: the street network plus a margin (areas outside go to the border tiles)
    Vec2 lo = g.min_corner(), hi = g.max_corner();
    x0_ = static_cast<float>(lo.x) - 3000, y0_ = static_cast<float>(-hi.y) - 3000;
    nx_ = static_cast<int>((hi.x - lo.x + 6000) / tile_) + 1;
    ny_ = static_cast<int>((hi.y - lo.y + 6000) / tile_) + 1;
    tiles_.assign(static_cast<size_t>(nx_) * ny_, Tile{});

    std::ifstream in(areas_csv);
    std::string line;
    if (in && std::getline(in, line)) {   // header: kind,levels,rings
        std::vector<std::vector<Vector2>> rings;
        while (std::getline(in, line)) {
            size_t c1 = line.find(','), c2 = line.find(',', c1 + 1);
            if (c1 == std::string::npos || c2 == std::string::npos) continue;
            std::string kind = line.substr(0, c1);
            double levels = std::atof(line.substr(c1 + 1, c2 - c1 - 1).c_str());
            rings.clear();
            rings.emplace_back();
            const char* s = line.c_str() + c2 + 1;
            while (*s) {
                char* end;
                double lat = std::strtod(s, &end);
                if (end == s) break;
                double lon = std::strtod(end, &end);
                Vec2 p = proj.to_xy(lat, lon);
                rings.back().push_back({static_cast<float>(p.x), static_cast<float>(-p.y)});
                s = end;
                if (*s == ';') ++s;
                else if (*s == '|') ++s, rings.emplace_back();
                else if (*s == '\r' || *s == '\n') break;
            }
            rings.erase(std::remove_if(rings.begin(), rings.end(), [](auto& r) { return r.size() < 3; }), rings.end());
            if (!rings.empty()) add_area(kind, levels, rings);
        }
    }

    // street trees: a row on both sides of wide streets, inside wide pedestrian streets
    for (size_t k = 0; k < g.edges().size(); ++k) {
        if (!tree_street[k]) continue;
        const Edge& e = g.edges()[k];
        Vector2 a{static_cast<float>(g.node(e.u).x), static_cast<float>(-g.node(e.u).y)};
        Vector2 b{static_cast<float>(g.node(e.v).x), static_cast<float>(-g.node(e.v).y)};
        float len = Vector2Distance(a, b);
        if (len < 16) continue;
        Vector2 dir{(b.x - a.x) / len, (b.y - a.y) / len}, nrm{-dir.y, dir.x};
        float off = tree_street[k] == 2 ? road_width[k] / 2 - 1.8f : road_width[k] / 2 + 2.6f;
        if (off < 1.5f) continue;
        float step = tree_street[k] == 2 ? 13.0f : 11.0f;
        for (float s = 7; s < len - 7; s += step)
            for (float side : {-1.0f, 1.0f})
                add_tree(a.x + dir.x * s + nrm.x * off * side, a.y + dir.y * s + nrm.y * off * side, 2.8f + 1.2f * rnd(),
                         static_cast<unsigned char>(220 + 35 * rnd()));
    }
}

void Basemap::upload() {
    // tree symbol of site plans: a light crown with a darker rim and a trunk dot
    Image img = GenImageColor(128, 128, BLANK);
    ImageDrawCircle(&img, 64, 64, 62, {178, 178, 178, 255});
    ImageDrawCircle(&img, 64, 64, 56, {255, 255, 255, 255});
    ImageDrawCircle(&img, 64, 64, 7, {170, 170, 170, 255});
    tree_tex_ = LoadTextureFromImage(img);
    UnloadImage(img);
    GenTextureMipmaps(&tree_tex_);
    SetTextureFilter(tree_tex_, TEXTURE_FILTER_TRILINEAR);
    plain_ = LoadMaterialDefault();
    treemat_ = LoadMaterialDefault();
    treemat_.maps[MATERIAL_MAP_DIFFUSE].texture = tree_tex_;

    for (auto& t : tiles_)
        for (int l = 0; l < L_LAYERS; ++l) {
            Buf& b = t.buf[l];
            if (b.v.empty()) continue;
            Mesh m{};
            m.vertexCount = static_cast<int>(b.v.size() / 3);
            m.triangleCount = m.vertexCount / 3;
            m.vertices = static_cast<float*>(MemAlloc(static_cast<unsigned>(b.v.size() * sizeof(float))));
            m.texcoords = static_cast<float*>(MemAlloc(static_cast<unsigned>(b.t.size() * sizeof(float))));
            m.colors = static_cast<unsigned char*>(MemAlloc(static_cast<unsigned>(b.c.size())));
            std::memcpy(m.vertices, b.v.data(), b.v.size() * sizeof(float));
            std::memcpy(m.texcoords, b.t.data(), b.t.size() * sizeof(float));
            std::memcpy(m.colors, b.c.data(), b.c.size());
            UploadMesh(&m, false);
            // the GPU has the data now: drop the CPU copies (city-size maps are large)
            MemFree(m.vertices), MemFree(m.texcoords), MemFree(m.colors);
            m.vertices = m.texcoords = nullptr;
            m.colors = nullptr;
            t.mesh[l] = m;
            t.has[l] = true;
            b = Buf{};
        }
    uploaded_ = true;
}

void Basemap::unload() {
    if (!uploaded_) return;
    for (auto& t : tiles_)
        for (int l = 0; l < L_LAYERS; ++l)
            if (t.has[l]) UnloadMesh(t.mesh[l]), t.has[l] = false;
    UnloadTexture(tree_tex_);
    MemFree(plain_.maps), MemFree(treemat_.maps);   // shaders are raylib's defaults: not unloaded
    uploaded_ = false;
}

void Basemap::draw_layer(Layer l, Rectangle view, Color tint, bool textured) const {
    Material m = textured ? treemat_ : plain_;
    m.maps[MATERIAL_MAP_DIFFUSE].color = tint;
    for (const auto& t : tiles_)
        if (t.has[l] && CheckCollisionRecs(t.box, view)) DrawMesh(t.mesh[l], m, MatrixIdentity());
}

void Basemap::draw_ground(Rectangle view, float zoom, const BasemapColors& c) const {
    if (!uploaded_) return;
    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();
    draw_layer(L_WATER, view, c.water, false);
    draw_layer(L_WOOD, view, c.wood, false);
    draw_layer(L_GREEN, view, c.green, false);
    draw_layer(L_PLAZA, view, c.plaza, false);
    rlEnableBackfaceCulling();
    (void)zoom;
    for (const auto& t : tiles_)   // river banks
        if (!t.shores.empty() && CheckCollisionRecs(t.box, view))
            for (const auto& r : t.shores)
                for (size_t i = 0; i < r.size(); ++i) DrawLineV(r[i], r[(i + 1) % r.size()], c.water_edge);
}

void Basemap::draw_buildings(Rectangle view, float zoom, const BasemapColors& c) const {
    if (!uploaded_) return;
    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();
    if (zoom > 0.12f) {
        BeginBlendMode(BLEND_MULTIPLIED);
        draw_layer(L_SHADOW, view, c.shadow, false);
        EndBlendMode();
    }
    draw_layer(L_BUILDING, view, c.building, false);
    rlEnableBackfaceCulling();
    if (zoom > 0.9f)   // close up: thin outlines like a drawing
        for (const auto& t : tiles_) {
            if (t.outlines.empty() || !CheckCollisionRecs(t.box, view)) continue;
            for (size_t k = 0; k < t.outlines.size(); ++k) {
                if (!CheckCollisionRecs(t.outline_box[k], view)) continue;
                const auto& r = t.outlines[k];
                for (size_t i = 0; i < r.size(); ++i) DrawLineV(r[i], r[(i + 1) % r.size()], c.building_edge);
            }
        }
}

void Basemap::draw_trees(Rectangle view, float zoom, const BasemapColors& c) const {
    if (!uploaded_ || zoom < 0.22f) return;
    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();
    BeginBlendMode(BLEND_MULTIPLIED);
    draw_layer(L_TREE_SHADOW, view, c.tree_shadow, true);
    EndBlendMode();
    // fade in while zooming in, so the city view does not turn into green noise
    Color tc = c.tree;
    tc.a = static_cast<unsigned char>(tc.a * std::clamp((zoom - 0.22f) / 0.3f, 0.0f, 1.0f));
    draw_layer(L_TREE, view, tc, true);
    rlEnableBackfaceCulling();
}

}  // namespace cm
