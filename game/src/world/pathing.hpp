#pragma once

#include <utility>
#include <vector>

#include "entity.hpp"
#include "terrain.hpp"

namespace aoe {

class WorldView;

bool tile_passable(WorldView &wv, EntityType mover, int x, int y);
float unit_radius(EntityType t) noexcept;
bool snap_goal(WorldView &wv, EntityType mover, float &x, float &y, IdPoolRef ignore = invalid_ref);
bool find_tile_path(WorldView &wv, EntityType mover, float sx, float sy, float gx, float gy, std::vector<std::pair<int, int>> &path, IdPoolRef ignore = invalid_ref);

bool tile_passable(Terrain &t, EntityType mover, int x, int y);
bool find_tile_path(Terrain &t, EntityType mover, float sx, float sy, float gx, float gy, std::vector<std::pair<int, int>> &path);
bool stand_tile(const Terrain &t, int x, int y);
bool reachable_stand(Terrain &t, EntityType mover, float vx, float vy, int bx, int by, int span, float &ox, float &oy);
bool reachable_stand(WorldView &wv, EntityType mover, float vx, float vy, int bx, int by, int span, float &ox, float &oy, IdPoolRef ignore = invalid_ref);
/** Spacing between melee attackers when the spots around a building run out. */
static constexpr float siege_spacing_tight = 0.62f;
/** Find a free spot around a building, at most \a max_gap tiles from its edge. */
bool attack_stand(WorldView &wv, EntityType mover, float vx, float vy, int bx, int by, int span, float max_gap, float &ox, float &oy, IdPoolRef ignore = invalid_ref);
/** Drop waypoints that can be skipped by walking in a straight line. */
void smooth_path(WorldView &wv, EntityType mover, float sx, float sy, float gx, float gy, std::vector<std::pair<int, int>> &path);
bool gather_stand(Terrain &t, EntityType mover, float vx, float vy, float rx, float ry, float &ox, float &oy);
bool gather_stand(WorldView &wv, EntityType mover, float vx, float vy, float rx, float ry, float &ox, float &oy, IdPoolRef ignore = invalid_ref);

}
