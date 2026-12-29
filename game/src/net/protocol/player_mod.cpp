#include "../../server.hpp"

#include <cassert>
#include <except.hpp>

#include "../../debug.hpp"

namespace aoe {

void NetPkg::set_player_resize(size_t size) {
	if (size > UINT16_MAX)
		throw std::runtime_error("overflow player resize");

	PkgWriter out(*this, NetPkgType::playermod);
	clear();
	writef("2H", NetPlayerControlType::resize, size);
}

void NetPkg::claim_player_setting(uint16_t idx) {
	PkgWriter out(*this, NetPkgType::playermod);
	clear();
	writef("2H", NetPlayerControlType::set_ref, idx);
}

void NetPkg::set_player_died(uint16_t idx) {
	PkgWriter out(*this, NetPkgType::playermod);
	clear();
	writef("2H", NetPlayerControlType::died, idx);
}

void NetPkg::set_player_score(uint16_t idx, const PlayerAchievements &pa) {
	PkgWriter out(*this, NetPkgType::playermod);

	unsigned flags = 0;

	if (pa.alive)
		flags |= 1u << 0;
	flags |= (pa.age & 7u) << 1;
	if (pa.most_technologies)
		flags |= 1u << 4;
	if (pa.bronze_first)
		flags |= 1u << 5;
	if (pa.iron_first)
		flags |= 1u << 6;

	auto clamp32 = [](uint64_t v) -> uint32_t {
		return v > UINT32_MAX ? UINT32_MAX : (uint32_t)v;
	};
	auto clamp16 = [](size_t v) -> uint16_t {
		return v > UINT16_MAX ? UINT16_MAX : (uint16_t)v;
	};

	clear();
	writef("2H10Il7HB",
		NetPlayerControlType::set_score,
		idx,
		pa.military_score,
		(uint32_t)pa.economy_score,
		pa.religion_score,
		pa.technology_score,
		pa.kills,
		pa.losses,
		pa.razings,
		clamp32(pa.food),
		clamp32(pa.wood),
		clamp32(pa.stone),
		pa.score,
		clamp16(pa.military_size),
		clamp16(pa.villager_count),
		clamp16(pa.unit_count),
		clamp16(pa.conversions),
		clamp16(pa.temples),
		clamp16(pa.wonders),
		clamp16(pa.technologies),
		flags);
	writef("I", clamp32(pa.gold));
}

NetPlayerControl NetPkg::get_player_control() {
	ntoh();

	// TODO check data size
	if ((NetPkgType)hdr.type != NetPkgType::playermod)
		throw std::runtime_error("not a player control packet");

	args.clear();
	unsigned pos = 0;

	pos += read("H", args, pos);
	NetPlayerControlType type = (NetPlayerControlType)u16(0);

	switch (type) {
		case NetPlayerControlType::resize:
			pos += read("H", args, pos);
			return NetPlayerControl(type, u16(1));
		case NetPlayerControlType::erase:
		case NetPlayerControlType::died:
		case NetPlayerControlType::set_ref:
			pos += read("H", args, pos);
			return NetPlayerControl(type, u16(1));
		case NetPlayerControlType::set_player_name:
			pos += read("H40s", args, pos);
			return NetPlayerControl(type, u16(1), str(2));
		case NetPlayerControlType::set_civ:
		case NetPlayerControlType::set_team:
		case NetPlayerControlType::set_slot_kind:
			pos += read("2H", args, pos);
			return NetPlayerControl(type, u16(1), u16(2));
		case NetPlayerControlType::set_score: {
			NetPlayerScore ps{};
			unsigned flags;

			pos += read("H10IL7HBI", args, pos);
			ps.playerid      = u16(1);
			ps.military      = u32(2);
			ps.economy       = (int32_t)u32(3);
			ps.religion      = u32(4);
			ps.technology    = u32(5);
			ps.kills         = u32(6);
			ps.losses        = u32(7);
			ps.razings       = u32(8);
			ps.food          = u32(9);
			ps.wood          = u32(10);
			ps.stone         = u32(11);
			ps.score         = (int64_t)u64(12);
			ps.military_size = u16(13);
			ps.villagers     = u16(14);
			ps.units         = u16(15);
			ps.conversions   = u16(16);
			ps.temples       = u16(17);
			ps.wonders       = u16(18);
			ps.technologies  = u16(19);
			flags            = u8(20);
			ps.gold          = u32(21);

			ps.alive             = !!(flags & (1u << 0));
			ps.age               = (uint8_t)((flags >> 1) & 7u);
			ps.most_technologies = !!(flags & (1u << 4));
			ps.bronze_first      = !!(flags & (1u << 5));
			ps.iron_first        = !!(flags & (1u << 6));

			return NetPlayerControl(ps);
		}
		default:
			throw std::runtime_error("bad player control type");
	}
}

void NetPkg::playermod2(NetPlayerControlType type, uint16_t idx, uint16_t pos) {
	PkgWriter out(*this, NetPkgType::playermod);
	clear();
	writef("3H", type, idx, pos);
}

void NetPkg::set_player_civ(uint16_t idx, uint16_t civ) {
	playermod2(NetPlayerControlType::set_civ, idx, civ);
}

void NetPkg::set_player_team(uint16_t idx, uint16_t team) {
	playermod2(NetPlayerControlType::set_team, idx, team);
}

void NetPkg::set_player_slot_kind(uint16_t idx, SlotKind kind) {
	playermod2(NetPlayerControlType::set_slot_kind, idx, (uint16_t)kind);
}

void NetPkg::set_player_name(uint16_t idx, const std::string &s) {
	PkgWriter out(*this, NetPkgType::playermod);
	clear();
	size_t len = std::min<size_t>(s.size(), 40);
	writef("2H40s", NetPlayerControlType::set_player_name, idx, len, s.c_str());
}

}
