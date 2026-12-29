#include "building_gfx.hpp"

namespace aoe {

static constexpr unsigned civ_count = 16;

// Egyptian, Greek, Babylonian, Assyrian, Minoan, Hittite, Phoenician, Sumerian,
// Persian, Shang, Yamato, Choson, Roman, Carthaginian, Palmyran, Macedonian
// Cultures: 0=Egyptian, 1=Greek, 2=Babylonian, 3=East Asian, 4=Roman (uses Roman icon sheet 50721; falls back to Greek buildings when no dedicated Roman SLP)
static const unsigned civ_culture[civ_count] = { 0, 1, 2, 0, 1, 2, 1, 0, 2, 3, 3, 3, 4, 4, 4, 4 };
// distance between the Egyptian sprite and the same sprite of another culture
static const int culture_offset[5] = { 0, 44, 144, 88, 44 };
static const int culture_offset_native[5] = { 0, 44, 144, 88, 9000 };
static const int culture_offset_bronze_native[5] = { 0, 1000, 2000, 3000, 9000 };

std::vector<BldLayer> building_layers(EntityType type, unsigned civ, unsigned age, double seconds, unsigned wall_facet, bool native_pack) {
	const unsigned culture = civ_culture[civ % civ_count];
	const int off = native_pack ? culture_offset_native[culture] : culture_offset[culture];
	const int bronze_off = 10000 + culture_offset_bronze_native[culture];
	const bool bronze = age >= 3, iron = age >= 4;

	std::vector<BldLayer> layers;

	auto shared = [&](int base, int color, unsigned frame) {
		layers.push_back({base, frame, 0, 0, false, false});
		if (color && !native_pack)
			layers.push_back({color, frame, 0, 0, false, false});
	};
	auto local = [&](int base, int color, unsigned frame) {
		shared(base + off, color ? color + off : 0, frame);
	};
	auto local_age = [&](int base, int color, unsigned retail_frame) {
		if (native_pack)
			shared((iron ? off : bronze_off) + base, 0, 0);
		else
			local(base, color, retail_frame);
	};
	auto anim = [&](int slp, unsigned frames, double duration, int dx, int dy) {
		layers.push_back({slp, (unsigned)(seconds / duration) % frames, dx, dy, false, true});
	};

	const bool tool = age >= 2;

	switch (type) {
	case EntityType::town_center:
		if (bronze) {
			local_age(18, 36, iron ? 2 : 0);
			if (native_pack) {
				anim(347, 10, 0.08, 0, -24);
				anim(491, 12, 0.11, 0, -38);
			}
		} else if (native_pack && tool) {
			shared(9280, 0, 0);
			anim(347, 10, 0.08, 0, -22);
			anim(491, 12, 0.11, 0, -36);
		} else {
			shared(280, 230, tool ? 2 : 1);
			if (native_pack) {
				anim(347, 10, 0.08, 0, -18);
				anim(491, 12, 0.11, 0, -32);
			}
		}
		break;
	case EntityType::barracks:
		if (bronze)
			local_age(17, 35, iron);
		else if (native_pack && tool)
			shared(9254, 0, 0);
		else
			shared(254, 229, 0);
		if (native_pack)
			anim(9492, 8, 0.10, -22, -62);
		break;
	case EntityType::house:
		if (native_pack) {
			if (bronze) {
				local_age(21, 40, iron ? 2 : 1);
				anim(491, 12, 0.13, -6, -42);
			} else if (tool) {
				shared(9218, 0, 0);
				anim(491, 12, 0.13, -4, -38);
			} else {
				shared(218, 233, 0);
				anim(491, 12, 0.13, 2, -32);
			}
		} else if (age >= 2) {
			local(21, 40, age - 2);
		} else {
			shared(218, 233, 0);
			anim(491, 20, 0.075, 11, -13);
			anim(347, 20, 0.075, 11, 6);
		}
		break;
	case EntityType::granary:
		if (native_pack && !tool)
			shared(9220, 0, 0);
		else
			local_age(20, 39, iron);
		break;
	case EntityType::storage_pit:
		if (bronze)
			local_age(26, 45, iron);
		else if (native_pack && tool)
			shared(9527, 0, 0);
		else
			shared(527, 235, 0);
		if (native_pack && bronze)
			anim(491, 12, 0.12, 8, -42);
		break;
	case EntityType::dock:
		if (bronze)
			local_age(15, 37, iron);
		else if (native_pack && !tool)
			shared(9355, 0, 0);
		else
			shared(355, 231, 0);
		break;
	case EntityType::archery_range:
		if (native_pack && !bronze)
			shared(9227, 0, 0);
		else
			local_age(27, 46, iron);
		break;
	case EntityType::stable:
		if (bronze)
			local_age(28, 47, iron ? 1 : 0);
		else
			shared(609, 0, 0);
		break;
	case EntityType::farm:
		layers.push_back({447, 0, 0, 0, true, false});
		if (!native_pack)
			layers.push_back({232, 0, 0, 0, true, false});
		break;
	case EntityType::market:
		if (bronze)
			local_age(24, 43, iron);
		else
			shared(500, 234, 0);
		break;
	case EntityType::academy:
		local(16, 34, iron ? 1 : 0);
		break;
	case EntityType::siege_workshop:
		local_age(19, 38, iron ? 1 : 0);
		if (native_pack)
			anim(9492, 8, 0.10, -26, -54);
		break;
	case EntityType::temple:
		local_age(29, 48, iron);
		if (native_pack) {
			anim(347, 10, 0.08, -22, -16);
			anim(491, 12, 0.12, -22, -30);
		}
		break;
	case EntityType::government_center:
		local_age(22, 41, iron);
		break;
	case EntityType::watch_tower:
	case EntityType::sentry_tower:
		if (type == EntityType::watch_tower)
			shared(688, 237, 0);
		else
			shared(593, 236, 0);
		if (native_pack) {
			anim(9492, 8, 0.09, 2, -88);
		} else {
			anim(347, 10, 0.05, 0, -78);
			anim(347, 10, 0.05, 16, -84);
			anim(347, 10, 0.05, -24, -85);
			anim(347, 10, 0.05, -9, -94);
		}
		break;
	case EntityType::guard_tower:
	case EntityType::ballista_tower:
		local(31, 50, (native_pack && type == EntityType::ballista_tower) ? 1 : 0);
		if (native_pack)
			anim(9492, 8, 0.09, 2, -96);
		break;
	case EntityType::wall:
		if (!native_pack)
			layers.push_back({602, wall_facet, 0, 0, true, false});
		shared(599, 0, wall_facet);
		break;
	case EntityType::stone_wall:
	case EntityType::fortified_wall: {
		const bool medium = type == EntityType::stone_wall;
		if (!native_pack)
			layers.push_back({(medium ? 56 : 57) + off, wall_facet, 0, 0, true, false});
		local(medium ? 25 : 23, culture == 3 ? 0 : medium ? 44 : 42, wall_facet);
		break;
	}
	case EntityType::wonder:
		local(33, 0, 0);
		break;
	default:
		break;
	}

	return layers;
}

int building_construction(EntityType type, unsigned age) {
	switch (type) {
	case EntityType::house:
		return age >= 2 ? 258 : 489;
	case EntityType::dock:
		return age >= 3 ? 356 : 357;
	case EntityType::wonder:
		return 302;
	default:
		break;
	}

	if (is_tower(type))
		return 258;
	if (is_wall(type))
		return 256;
	return 261;
}

unsigned wall_facet(bool x_prev, bool x_next, bool y_prev, bool y_next) {
	// NOTE our x axis is the original's y axis and vice versa
	if (x_prev && x_next && !y_prev && !y_next)
		return 1;
	if (y_prev && y_next && !x_prev && !x_next)
		return 0;
	return 2;
}

std::set<int> building_slps(bool native_pack) {
	std::set<int> ids;
	// Base EMPIRES.DAT damage sprites 805/806/807 reference child flame SLPs 347/452/450 for 2x2 buildings.
	ids.emplace(347);
	ids.emplace(450);
	ids.emplace(452);

	for (unsigned i = 0; i < (unsigned)EntityType::max; ++i) {
		EntityType type = (EntityType)i;
		if (!is_building(type))
			continue;

		for (unsigned age = 1; age <= 4; ++age) {
			ids.emplace(building_construction(type, age));
			for (unsigned civ = 0; civ < civ_count; ++civ)
				for (const BldLayer &layer : building_layers(type, civ, age, 0, 0, native_pack))
					ids.emplace(layer.slp);
		}
	}

	return ids;
}

int building_icon_sheet(unsigned civ, bool native_pack) {
	unsigned c = civ_culture[civ % civ_count];
	return 50704 + (int)(c >= 4 ? (native_pack ? 4 : 1) : c);
}

unsigned building_icon(EntityType type, unsigned age) {
	// Base-game EMPIRES.DAT button_pict, then age techs 100-103.
	// Command 0 attribute 0x11 sets building_facet; command 3 copies the next master onto the live one.
	const bool tool = age >= 2, bronze = age >= 3, iron = age >= 4;

	switch (type) {
	case EntityType::town_center:
		if (iron) return 38;
		if (bronze) return 36;
		if (tool) return 35;
		return 34;
	case EntityType::house:
		if (iron) return 18;
		if (bronze) return 17;
		if (tool) return 16;
		return 15;
	case EntityType::barracks:
		if (iron) return 5;
		if (bronze) return 4;
		return 3;
	case EntityType::dock:
		if (iron) return 8;
		if (bronze) return 7;
		return 6;
	case EntityType::market:
		if (iron) return 23;
		if (bronze) return 22;
		return 21;
	case EntityType::storage_pit:
		if (iron) return 30;
		if (bronze) return 29;
		return 28;
	case EntityType::stable:
		return bronze ? 24 : 25;
	case EntityType::granary:
		return iron ? 12 : 11;
	case EntityType::temple:
		return iron ? 32 : 31;
	case EntityType::government_center:
		return iron ? 20 : 19;
	case EntityType::archery_range:
		return iron ? 2 : 1;
	case EntityType::academy: return 0;
	case EntityType::siege_workshop: return 9;
	case EntityType::farm: return 10;
	case EntityType::watch_tower: return 26;
	case EntityType::sentry_tower: return 14;
	case EntityType::guard_tower: return 13;
	case EntityType::ballista_tower: return 49;
	case EntityType::wall: return 42;
	case EntityType::stone_wall: return 45;
	case EntityType::fortified_wall: return 48;
	case EntityType::wonder: return 27;
	default: return 0;
	}
}

}
