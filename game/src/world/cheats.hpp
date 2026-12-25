#pragma once

#include <string>

namespace aoe {

class World;

// Returns true when the text is a recognized cheat and cheating is allowed.
bool apply_cheat(World &world, unsigned player, const std::string &text);

}
