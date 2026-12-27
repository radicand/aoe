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
bool gather_stand(Terrain &t, EntityType mover, float vx, float vy, float rx, float ry, float &ox, float &oy);
bool gather_stand(WorldView &wv, EntityType mover, float vx, float vy, float rx, float ry, float &ox, float &oy, IdPoolRef ignore = invalid_ref);

}
