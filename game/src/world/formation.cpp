#include "formation.hpp"

#include <algorithm>
#include <cmath>

namespace aoe {

const char *formation_name(FormationMode mode) noexcept {
	switch (mode) {
	case FormationMode::staggered: return "Staggered";
	case FormationMode::clump: return "Clump";
	default: return "Line";
	}
}

float formation_spacing(FormationMode mode) noexcept {
	switch (mode) {
	case FormationMode::staggered: return 2.2f;
	case FormationMode::clump: return 1.1f;
	default: return 1.5f;
	}
}

std::vector<FormationSlot> formation_slots(FormationMode mode, unsigned count, float unit_size) {
	std::vector<FormationSlot> slots;
	if (!count)
		return slots;
	slots.reserve(count);

	const float gap = unit_size * formation_spacing(mode);
	const float root = std::sqrt((float)count);
	unsigned width;
	switch (mode) {
	case FormationMode::line:
		width = std::clamp((unsigned)std::ceil(root * 1.6f), formation_row_min, formation_row_max);
		break;
	case FormationMode::staggered:
		width = (unsigned)std::ceil(root * 1.2f);
		break;
	default:
		width = (unsigned)std::ceil(root);
		break;
	}
	width = std::clamp(width, 1u, count);

	const unsigned rows = (count + width - 1) / width;
	// A line arrives with its front at the destination, the others surround it.
	const float front = mode == FormationMode::line ? 0.0f : (rows - 1) * gap * 0.5f;

	for (unsigned i = 0; i < count; ++i) {
		const unsigned row = i / width, col = i % width;
		const unsigned in_row = std::min(width, count - row * width);
		float side = (col - (in_row - 1) * 0.5f) * gap;
		if (mode == FormationMode::staggered && in_row == width && rows > 1)
			side += (row & 1 ? 0.25f : -0.25f) * gap;
		slots.push_back({ side, row * gap - front, row });
	}
	return slots;
}

}
