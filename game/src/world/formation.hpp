#pragma once

#include <cstdint>
#include <vector>

namespace aoe {

enum class FormationMode : uint8_t {
	line,      // wide rows that face the direction of travel
	staggered, // open order, every other row is shifted
	clump,     // as tight as possible
	max,
};

/** Place in a formation, relative to its front center. */
struct FormationSlot final {
	float side; // to the right of the direction of travel
	float back; // behind the front row
	unsigned row;
};

static constexpr unsigned formation_row_min = 6, formation_row_max = 10;

const char *formation_name(FormationMode mode) noexcept;
/** Distance between two neighbours, as multiple of the space one unit takes up. */
float formation_spacing(FormationMode mode) noexcept;
/** Row by row, front to back. Slots in a row go from left to right. \a unit_size is the diameter of the biggest unit. */
std::vector<FormationSlot> formation_slots(FormationMode mode, unsigned count, float unit_size);

}
