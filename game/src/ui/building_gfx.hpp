#pragma once

#include <set>
#include <vector>

#include "../world/entity_info.hpp"

namespace aoe {

/** One sprite layer of a finished building, see RGE_Sprite::draw_list in the original. */
struct BldLayer final {
	int slp;
	unsigned frame;
	int dx, dy;
	bool ground; // drawn below all units (original draw level < 20)
	bool animated = false; // wrap frame modulo set.count() with per-entity phase
};

/**
 * Layers of a finished building in draw order.
 * The original bakes culture art into each civ's objects and swaps art and facet through the age techs.
 * All ids are from the base game's EMPIRES.DAT.
 * seconds drives animated layers, wall_facet is only used by walls.
 */
std::vector<BldLayer> building_layers(EntityType type, unsigned civ, unsigned age, double seconds, unsigned wall_facet, bool native_pack = false);

/** Sprite that is shown while the building is under construction. */
int building_construction(EntityType type, unsigned age);

/** Wall facet for the neighbours that are present, see TRIBE_Building_Object::connect. */
unsigned wall_facet(bool x_prev, bool x_next, bool y_prev, bool y_next);

/** Every sprite the functions above can return. */
std::set<int> building_slps(bool native_pack = false);

/** Culture sheet for building buttons: INTERFAC 50704 + culture (50708 for Roman on native packs). */
int building_icon_sheet(unsigned civ, bool native_pack = false);

/** button_pict + building_facet for this building at the player's age. */
unsigned building_icon(EntityType type, unsigned age);

}
