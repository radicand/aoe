#pragma once

namespace aoe {

class Engine;

bool playtest_enabled();
void playtest_before_frame(Engine &e);
void playtest_apply_mouse();
void playtest_after_frame(Engine &e);

}
