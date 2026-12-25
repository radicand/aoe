#pragma once

#include <idpool.hpp>
#include <string>

#include "../net/protocol.hpp"
#include "resources.hpp"

namespace aoe {

enum class WorldEventType {
	entity_add,
	entity_spawn,
	entity_kill,
	entity_task,
	player_kill,
	peer_cam_move,
	gameover,
	gamespeed_control,
	chat,
	sandbox,
};

enum class SandboxKind {
	seed,
	cheats,
	hurt,
};

class EventSandbox final {
public:
	SandboxKind kind;
	unsigned player;
	Resources res;
	bool flag;

	EventSandbox(SandboxKind kind, unsigned player, const Resources &res, bool flag)
		: kind(kind), player(player), res(res), flag(flag) {}
};

class EventChat final {
public:
	unsigned player;
	std::string text;

	EventChat(unsigned player, const std::string &text) : player(player), text(text) {}
};

class EventCameraMove final {
public:
	IdPoolRef ref;
	NetCamSet cam;

	EventCameraMove(IdPoolRef ref, const NetCamSet &cam) : ref(ref), cam(cam) {}
};

}
