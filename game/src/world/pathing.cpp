#include "pathing.hpp"

#include "../server.hpp"
#include "terrain.hpp"

#include <algorithm>
#include <cmath>
#include <queue>

namespace aoe {

float unit_radius(EntityType t) noexcept {
	if (is_worker(t))
		return 0.2f;
	if (is_boat(t))
		return 0.5f;
	if (t >= EntityType::scout && t <= EntityType::heavy_catapult)
		return 0.4f;
	return 0.3f;
}

static bool water_tile(TileType t) {
	return is_water(t) || t == TileType::water_desert;
}

bool tile_passable(Terrain &t, EntityType mover, int x, int y) {
	if (x < 0 || y < 0 || (unsigned)x >= t.w || (unsigned)y >= t.h)
		return false;

	TileType tile = Terrain::tile_type(t.tile_at((unsigned)x, (unsigned)y));
	bool water = water_tile(tile);
	if (is_boat(mover)) {
		if (!water)
			return false;
	} else if (water) {
		return false;
	}

	if (t.occupied((unsigned)x, (unsigned)y))
		return false;
	if (t.resource_at((unsigned)x, (unsigned)y))
		return false;
	return true;
}

bool tile_passable(WorldView &wv, EntityType mover, int x, int y) {
	return tile_passable(wv.terrain(), mover, x, y);
}

bool snap_goal(WorldView &wv, EntityType mover, float &x, float &y, IdPoolRef ignore) {
	if (tile_passable(wv, mover, (int)std::floor(x), (int)std::floor(y)) && wv.unit_space_free(x, y, mover, ignore, false))
		return true;

	int gx = (int)std::floor(x), gy = (int)std::floor(y);
	if (tile_passable(wv, mover, gx, gy)) {
		float fx = x, fy = y;
		if (wv.find_free_spot(gx + 0.5f, gy + 0.5f, mover, ignore, fx, fy)) {
			x = fx;
			y = fy;
			return true;
		}
	}

	int best = 1 << 30, bx = gx, by = gy;
	int radius = 12;
	for (int dy = -radius; dy <= radius; ++dy) {
		for (int dx = -radius; dx <= radius; ++dx) {
			int nx = gx + dx, ny = gy + dy;
			if (!tile_passable(wv, mover, nx, ny))
				continue;
			int d = dx * dx + dy * dy;
			if (d < best) {
				float fx = nx + 0.5f, fy = ny + 0.5f;
				if (wv.unit_space_free(fx, fy, mover, ignore, false)) {
					best = d;
					bx = nx;
					by = ny;
				}
			}
		}
	}
	if (best == (1 << 30))
		return false;
	x = bx + 0.5f;
	y = by + 0.5f;
	return true;
}

static bool snap_goal(Terrain &t, EntityType mover, float &x, float &y) {
	int gx = (int)std::floor(x), gy = (int)std::floor(y);
	if (tile_passable(t, mover, gx, gy)) {
		x = gx + 0.5f;
		y = gy + 0.5f;
		return true;
	}

	int best = 1 << 30, bx = gx, by = gy;
	int radius = 12;
	for (int dy = -radius; dy <= radius; ++dy) {
		for (int dx = -radius; dx <= radius; ++dx) {
			int nx = gx + dx, ny = gy + dy;
			if (!tile_passable(t, mover, nx, ny))
				continue;
			int d = dx * dx + dy * dy;
			if (d < best) {
				best = d;
				bx = nx;
				by = ny;
			}
		}
	}
	if (best == (1 << 30))
		return false;
	x = bx + 0.5f;
	y = by + 0.5f;
	return true;
}

// tiles that the last search has visited
static thread_local std::vector<uint32_t> closed_stamp;
static thread_local uint32_t stamp = 0;
static thread_local bool flooded = false; // the last search failed, so it has visited everything that can be reached

namespace {

/**
 * Checks for many goals whether they can be reached from the same spot.
 * A failed search visits all tiles that can be reached, so one of them answers the question for all other goals.
 * Don't call find_tile_path in between.
 */
class Reach final {
	Terrain &t;
	EntityType mover;
	float sx, sy;
	bool known = false;
	std::vector<std::pair<int, int>> path;
public:
	Reach(Terrain &t, EntityType mover, float sx, float sy) : t(t), mover(mover), sx(sx), sy(sy), path() {}

	bool can(float x, float y) {
		if (known) {
			int tx = (int)std::floor(x), ty = (int)std::floor(y);
			return tile_passable(t, mover, tx, ty) && closed_stamp[(size_t)ty * t.w + (size_t)tx] == stamp;
		}
		if (find_tile_path(t, mover, sx, sy, x, y, path))
			return true;
		known = flooded;
		return false;
	}
};

}

bool find_tile_path(Terrain &t, EntityType mover, float sx, float sy, float gx, float gy, std::vector<std::pair<int, int>> &path) {
	path.clear();
	flooded = false;
	int x0 = (int)std::floor(sx), y0 = (int)std::floor(sy);
	int x1 = (int)std::floor(gx), y1 = (int)std::floor(gy);
	if (!tile_passable(t, mover, x1, y1))
		return false;
	if (!tile_passable(t, mover, x0, y0)) {
		float px = sx, py = sy;
		if (!snap_goal(t, mover, px, py))
			return false;
		x0 = (int)std::floor(px);
		y0 = (int)std::floor(py);
	}
	if (x0 == x1 && y0 == y1) {
		path.emplace_back(x1, y1);
		return true;
	}

	// Fast stamped octile A* so 120x120 maps never allocate or flood-fill 14,400 tiles per call.
	const int w = (int)t.w, h = (int)t.h;
	const size_t total = (size_t)w * (size_t)h;
	thread_local std::vector<int> prev_buf;
	thread_local std::vector<int> g_buf;
	thread_local std::vector<uint32_t> seen_stamp;

	if (prev_buf.size() < total) {
		prev_buf.resize(total);
		g_buf.resize(total);
		seen_stamp.assign(total, 0);
		closed_stamp.assign(total, 0);
		stamp = 0;
	}
	stamp++;
	if (stamp == 0) {
		std::fill(seen_stamp.begin(), seen_stamp.end(), 0);
		std::fill(closed_stamp.begin(), closed_stamp.end(), 0);
		stamp = 1;
	}

	auto idx = [w](int x, int y) { return y * w + x; };
	auto heur = [x1, y1](int x, int y) {
		int dx = std::abs(x - x1), dy = std::abs(y - y1);
		int mn = std::min(dx, dy), mx = std::max(dx, dy);
		return 10 * mx + 4 * mn;
	};

	struct Node { int f; int id; };
	struct Cmp { bool operator()(const Node &a, const Node &b) const { return a.f > b.f; } };
	std::priority_queue<Node, std::vector<Node>, Cmp> q;

	const int start_id = idx(x0, y0);
	const int goal_id = idx(x1, y1);
	seen_stamp[(size_t)start_id] = stamp;
	g_buf[(size_t)start_id] = 0;
	prev_buf[(size_t)start_id] = -1;
	q.push({heur(x0, y0), start_id});

	static const int dirs[8][3] = {
		{1,0,10},{-1,0,10},{0,1,10},{0,-1,10},
		{1,1,14},{1,-1,14},{-1,1,14},{-1,-1,14}
	};

	bool found = false;
	while (!q.empty()) {
		int cur = q.top().id;
		q.pop();
		if (cur == goal_id) {
			found = true;
			break;
		}
		if (closed_stamp[(size_t)cur] == stamp)
			continue;
		closed_stamp[(size_t)cur] = stamp;

		int x = cur % w, y = cur / w;
		int cg = g_buf[(size_t)cur];
		for (auto &d : dirs) {
			int nx = x + d[0], ny = y + d[1];
			if (!tile_passable(t, mover, nx, ny))
				continue;
			if (d[0] && d[1]) {
				if (!tile_passable(t, mover, x + d[0], y) || !tile_passable(t, mover, x, y + d[1]))
					continue;
			}
			int ni = idx(nx, ny);
			if (closed_stamp[(size_t)ni] == stamp)
				continue;
			int ng = cg + d[2];
			if (seen_stamp[(size_t)ni] != stamp || ng < g_buf[(size_t)ni]) {
				seen_stamp[(size_t)ni] = stamp;
				g_buf[(size_t)ni] = ng;
				prev_buf[(size_t)ni] = cur;
				q.push({ng + heur(nx, ny), ni});
			}
		}
	}
	if (!found) {
		flooded = true;
		return false;
	}

	std::vector<std::pair<int, int>> rev;
	int cur = goal_id;
	while (cur != start_id && cur >= 0) {
		rev.emplace_back(cur % w, cur / w);
		cur = prev_buf[(size_t)cur];
	}
	std::reverse(rev.begin(), rev.end());
	path.swap(rev);
	return !path.empty();
}

bool find_tile_path(WorldView &wv, EntityType mover, float sx, float sy, float gx, float gy, std::vector<std::pair<int, int>> &path, IdPoolRef ignore) {
	(void)ignore;
	// Moving units may pass through tiles containing other units; radius separation is enforced at the final stand.
	return find_tile_path(wv.terrain(), mover, sx, sy, gx, gy, path);
}

bool stand_tile(const Terrain &t, int x, int y) {
	if (x < 0 || y < 0 || x >= (int)t.w || y >= (int)t.h)
		return false;
	if (t.occupied((unsigned)x, (unsigned)y) || t.resource_at((unsigned)x, (unsigned)y))
		return false;
	TileType tile = Terrain::tile_type(const_cast<Terrain &>(t).tile_at((unsigned)x, (unsigned)y));
	return tile == TileType::grass || tile == TileType::desert || tile == TileType::grass_desert;
}

/** Only tiles that touch the building will do, because nobody can work on it from further away. */
static bool reachable_stand(Terrain &t, Reach &reach, float vx, float vy, int bx, int by, int span, float &ox, float &oy) {
	int x0 = bx - span / 2, y0 = by - span / 2;
	struct Cand { float d; float x; float y; };
	std::vector<Cand> cands;

	for (int iy = y0 - 1; iy <= y0 + span; ++iy) {
		for (int ix = x0 - 1; ix <= x0 + span; ++ix) {
			if (ix >= x0 && ix < x0 + span && iy >= y0 && iy < y0 + span)
				continue;
			if (!stand_tile(t, ix, iy))
				continue;
			float cx = ix + 0.5f, cy = iy + 0.5f;
			float dx = cx - vx, dy = cy - vy;
			cands.push_back({dx * dx + dy * dy, cx, cy});
		}
	}

	std::sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) { return a.d < b.d; });
	for (const Cand &c : cands) {
		if (!reach.can(c.x, c.y))
			continue;
		ox = c.x;
		oy = c.y;
		return true;
	}
	return false;
}

bool reachable_stand(Terrain &t, EntityType mover, float vx, float vy, int bx, int by, int span, float &ox, float &oy) {
	Reach reach(t, mover, vx, vy);
	return reachable_stand(t, reach, vx, vy, bx, by, span, ox, oy);
}

bool reachable_stand(WorldView &wv, EntityType mover, float vx, float vy, int bx, int by, int span, float &ox, float &oy, IdPoolRef ignore) {
	Terrain &t = wv.terrain();
	int x0 = bx - span / 2, y0 = by - span / 2;
	struct Cand { float d; float x; float y; };
	std::vector<Cand> cands;

	// Sample sub-tile positions along the perimeter ring so multiple builders spread without stacking.
	for (int iy = y0 - 1; iy <= y0 + span; ++iy) {
		for (int ix = x0 - 1; ix <= x0 + span; ++ix) {
			if (ix >= x0 && ix < x0 + span && iy >= y0 && iy < y0 + span)
				continue;
			if (!stand_tile(t, ix, iy))
				continue;
			static const float offs[3] = {0.25f, 0.50f, 0.75f};
			for (float oy_f : offs) {
				for (float ox_f : offs) {
					float cx = ix + ox_f, cy = iy + oy_f;
					float ex = std::clamp(cx, (float)x0, (float)(x0 + span));
					float ey = std::clamp(cy, (float)y0, (float)(y0 + span));
					float edx = cx - ex, edy = cy - ey;
					if (edx * edx + edy * edy > 0.85f * 0.85f)
						continue;
					if (!wv.unit_space_free(cx, cy, mover, ignore, true))
						continue;
					float dx = cx - vx, dy = cy - vy;
					cands.push_back({dx * dx + dy * dy, cx, cy});
				}
			}
		}
	}

	std::sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) { return a.d < b.d; });
	Reach reach(t, mover, vx, vy);
	for (const Cand &c : cands) {
		if (!reach.can(c.x, c.y))
			continue;
		ox = c.x;
		oy = c.y;
		return true;
	}
	return reachable_stand(t, reach, vx, vy, bx, by, span, ox, oy);
}

bool attack_stand(WorldView &wv, EntityType mover, float vx, float vy, int bx, int by, int span, float max_gap, float &ox, float &oy, IdPoolRef ignore) {
	struct Cand { float d; float x; float y; };
	Terrain &t = wv.terrain();
	const float x0 = (float)(bx - span / 2), y0 = (float)(by - span / 2), s = (float)span;
	const float r = unit_radius(mover);
	const float row0 = std::max(0.25f, r);
	const float rows[2] = { row0, std::min(max_gap, row0 + 2.0f * r * 0.9f) };

	std::vector<Cand> cands;
	std::vector<std::pair<int, int>> path, bad;
	unsigned fails = 0;

	for (float spacing : { 0.9f, siege_spacing_tight }) {
		cands.clear();
		for (int row = 0; row < 2; ++row) {
			// walk along the footprint, which is a rectangle with rounded corners at this distance
			const float gap = rows[row], arc = gap * (float)M_PI * 0.5f;
			const float total = 4.0f * (s + arc);
			const int steps = std::max(8, (int)std::ceil(total / 0.2f));
			for (int i = 0; i < steps; ++i) {
				float p = total * i / steps;
				int side = std::min(3, (int)(p / (s + arc)));
				p -= side * (s + arc);
				float u = std::min(p, s), a = p > s ? (p - s) / gap : 0.0f;
				// position for side 0 (running along +x below the footprint), then rotate around the center
				float lx = u - s * 0.5f + gap * std::sin(a), ly = -s * 0.5f - gap * std::cos(a);
				for (int k = 0; k < side; ++k) {
					float tmp = lx;
					lx = -ly;
					ly = tmp;
				}
				float cx = x0 + s * 0.5f + lx, cy = y0 + s * 0.5f + ly;
				if (!tile_passable(t, mover, (int)std::floor(cx), (int)std::floor(cy)))
					continue;
				if (!wv.unit_space_free(cx, cy, mover, ignore, true, spacing))
					continue;
				float dx = cx - vx, dy = cy - vy;
				// fill up the first row, unless that means a long walk around
				cands.push_back({ std::sqrt(dx * dx + dy * dy) + 3.0f * row, cx, cy });
			}
		}
		std::sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) { return a.d < b.d; });
		for (const Cand &c : cands) {
			std::pair<int, int> tile((int)std::floor(c.x), (int)std::floor(c.y));
			if (std::find(bad.begin(), bad.end(), tile) != bad.end())
				continue;
			if (find_tile_path(t, mover, vx, vy, c.x, c.y, path)) {
				ox = c.x;
				oy = c.y;
				return true;
			}
			// a failed search floods everything we can reach, so don't repeat it for each spot
			bad.push_back(tile);
			if (++fails >= 3)
				return false;
		}
	}
	return false;
}

static bool clear_line(Terrain &t, EntityType mover, float x0, float y0, float x1, float y1) {
	float dx = x1 - x0, dy = y1 - y0;
	float len = std::sqrt(dx * dx + dy * dy);
	if (len < 0.01f)
		return true;
	const float w = 0.25f; // keep some distance from corners
	float px = -dy / len * w, py = dx / len * w;
	int n = (int)std::ceil(len / 0.2f);
	for (int i = 0; i <= n; ++i) {
		float cx = x0 + dx * i / n, cy = y0 + dy * i / n;
		if (!tile_passable(t, mover, (int)std::floor(cx), (int)std::floor(cy))
			|| !tile_passable(t, mover, (int)std::floor(cx + px), (int)std::floor(cy + py))
			|| !tile_passable(t, mover, (int)std::floor(cx - px), (int)std::floor(cy - py)))
			return false;
	}
	return true;
}

void smooth_path(WorldView &wv, EntityType mover, float sx, float sy, float gx, float gy, std::vector<std::pair<int, int>> &path) {
	static constexpr size_t look_ahead = 16;
	if (path.size() < 2)
		return;
	Terrain &t = wv.terrain();
	std::vector<std::pair<int, int>> out;
	float x = sx, y = sy;
	size_t i = 0;
	if (!clear_line(t, mover, x, y, path[0].first + 0.5f, path[0].second + 0.5f)) {
		// too close to a corner, so step to the middle of our tile first
		std::pair<int, int> own((int)std::floor(x), (int)std::floor(y));
		if (tile_passable(t, mover, own.first, own.second)) {
			if (path[0] != own)
				out.push_back(own);
			x = own.first + 0.5f;
			y = own.second + 0.5f;
		}
	}
	while (i < path.size()) {
		size_t best = i;
		for (size_t j = std::min(path.size() - 1, i + look_ahead); j > i; --j) {
			bool last = j + 1 == path.size();
			float tx = last ? gx : path[j].first + 0.5f, ty = last ? gy : path[j].second + 0.5f;
			if (clear_line(t, mover, x, y, tx, ty)) {
				best = j;
				break;
			}
		}
		out.push_back(path[best]);
		x = path[best].first + 0.5f;
		y = path[best].second + 0.5f;
		i = best + 1;
	}
	path.swap(out);
}

bool gather_stand(Terrain &t, EntityType mover, float vx, float vy, float rx, float ry, float &ox, float &oy) {
	int tx = (int)std::floor(rx), ty = (int)std::floor(ry);
	struct Cand { float d; float x; float y; };
	std::vector<Cand> cands;
	static const int dirs[8][2] = {{1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1}};

	for (int radius = 1; radius <= 2; ++radius) {
		for (auto &d : dirs) {
			int nx = tx + d[0] * radius, ny = ty + d[1] * radius;
			if (!tile_passable(t, mover, nx, ny))
				continue;
			float cx = nx + 0.5f, cy = ny + 0.5f;
			float dx = cx - vx, dy = cy - vy;
			cands.push_back({dx * dx + dy * dy, cx, cy});
		}
		if (!cands.empty())
			break;
	}

	std::sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) { return a.d < b.d; });
	std::vector<std::pair<int, int>> path;
	for (const Cand &c : cands) {
		if (!find_tile_path(t, mover, vx, vy, c.x, c.y, path))
			continue;
		ox = c.x;
		oy = c.y;
		return true;
	}
	return false;
}

bool gather_stand(WorldView &wv, EntityType mover, float vx, float vy, float rx, float ry, float &ox, float &oy, IdPoolRef ignore) {
	struct Cand { float d; float x; float y; };
	Terrain &t = wv.terrain();

	// Fast path: if the gatherer is already standing right next to this resource on a passable, free spot, stay put!
	{
		float rdx = vx - rx, rdy = vy - ry;
		if (rdx * rdx + rdy * rdy <= 0.90f * 0.90f
			&& tile_passable(t, mover, (int)std::floor(vx), (int)std::floor(vy))
			&& wv.unit_space_free(vx, vy, mover, ignore, false)) {
			ox = vx;
			oy = vy;
			return true;
		}
	}

	// Sample dense sub-tile rings inside gather range. Test reachability per ring so an unreachable
	// trapped pocket on an inner ring never prevents trying outer rings, and fall back to ignoring
	// transient target reservations if crowded gatherers would otherwise deadlock.
	Reach reach(t, mover, vx, vy);
	static const float radii[3] = {0.72f, 1.02f, 1.32f};
	for (int pass = 0; pass < 2; ++pass) {
		const bool include_targets = (pass == 0);
		for (float r : radii) {
			std::vector<Cand> cands;
			const int steps = r < 0.85f ? 12 : (r < 1.15f ? 16 : 24);
			for (int i = 0; i < steps; ++i) {
				float a = (2.0f * (float)M_PI * i) / steps;
				float cx = rx + r * std::cos(a);
				float cy = ry + r * std::sin(a);
				int nx = (int)std::floor(cx), ny = (int)std::floor(cy);
				if (!tile_passable(t, mover, nx, ny))
					continue;
				if (!wv.unit_space_free(cx, cy, mover, ignore, include_targets))
					continue;
				float dx = cx - vx, dy = cy - vy;
				cands.push_back({dx * dx + dy * dy, cx, cy});
			}
			std::sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) { return a.d < b.d; });
			for (const Cand &c : cands) {
				if (!reach.can(c.x, c.y))
					continue;
				ox = c.x;
				oy = c.y;
				return true;
			}
		}
	}
	return false;
}

}
