// basemap.hpp — the map under the pedestrians in the live window: water, parks, woods, squares,
// buildings with shadows, and trees (along wide streets and inside parks).
//
// Only the viewer uses it; the simulation never reads areas.csv. Polygons come from OpenStreetMap
// (src/prepare_data.py areas ...), are triangulated once (earcut) and uploaded to the GPU as
// meshes grouped in 500 m tiles, so the whole city draws with a few hundred draw calls and tiles
// outside the window are skipped.
#pragma once

#include <raylib.h>

#include <cstdint>
#include <string>
#include <vector>

#include "city.hpp"

namespace cm {

struct BasemapColors {
    Color water, water_edge, green, wood, plaza, building, building_edge, shadow, tree, tree_shadow;
};

class Basemap {
public:
    // areas_csv may be missing: then only street trees are made. tree_street[k] = 1 for streets
    // that get a row of trees on both sides, 2 for pedestrian streets (trees inside);
    // road_width[k] is the drawn width of street k [m].
    void load(const std::string& areas_csv, const StreetGraph& g, const std::vector<uint8_t>& tree_street,
              const std::vector<float>& road_width, const Projection& proj);
    void upload();   // GPU meshes; needs the window (InitWindow) to exist
    void unload();

    // view = visible rectangle in drawing coordinates (x east, y south), zoom = pixels per meter
    void draw_ground(Rectangle view, float zoom, const BasemapColors& c) const;      // water, green, wood, squares
    void draw_buildings(Rectangle view, float zoom, const BasemapColors& c) const;   // shadows, roofs, outlines
    void draw_trees(Rectangle view, float zoom, const BasemapColors& c) const;

    bool has_areas() const { return n_areas_ > 0; }
    size_t building_count() const { return n_buildings_; }
    size_t tree_count() const { return n_trees_; }

private:
    enum Layer { L_WATER, L_GREEN, L_WOOD, L_PLAZA, L_SHADOW, L_BUILDING, L_TREE_SHADOW, L_TREE, L_LAYERS };
    struct Buf {   // vertices waiting for upload
        std::vector<float> v, t;
        std::vector<unsigned char> c;
        void vert(float x, float y, unsigned char shade, float u = 0, float w = 0);
    };
    struct Tile {
        Rectangle box{0, 0, 0, 0};
        bool empty = true;
        Buf buf[L_LAYERS];
        Mesh mesh[L_LAYERS]{};
        bool has[L_LAYERS]{};
        std::vector<std::vector<Vector2>> outlines;   // building rings (drawn as lines close up)
        std::vector<Rectangle> outline_box;
        std::vector<std::vector<Vector2>> shores;     // water rings
    };
    Tile& tile_at(float x, float y);
    void grow(Tile& t, float x, float y);
    void add_area(const std::string& kind, double levels, std::vector<std::vector<Vector2>>& rings);
    void add_tree(float x, float y, float r, unsigned char shade);
    void draw_layer(Layer l, Rectangle view, Color tint, bool textured) const;

    float tile_ = 500, x0_ = 0, y0_ = 0;
    int nx_ = 0, ny_ = 0;
    std::vector<Tile> tiles_;
    size_t n_areas_ = 0, n_buildings_ = 0, n_trees_ = 0;
    uint64_t rng_ = 0x9E3779B97F4A7C15ULL;
    float rnd();   // 0..1, deterministic
    Texture2D tree_tex_{};
    Material plain_{}, treemat_{};
    bool uploaded_ = false;
};

}  // namespace cm
