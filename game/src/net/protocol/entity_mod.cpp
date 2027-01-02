#include "../../server.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <except.hpp>

namespace aoe {

static uint32_t queue_word(const EntityView &e, unsigned i) {
	const uint8_t *q = &e.train_queue[i * 4];
	return (uint32_t)q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16 | (uint32_t)q[3] << 24;
}

static void unpack_queue(EntityView &e, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
	const uint32_t words[4] = { a, b, c, d };
	for (unsigned i = 0; i < 16; ++i) {
		uint8_t v = (uint8_t)(words[i / 4] >> (i % 4 * 8));
		// never trust types from the network, they are used to look things up
		e.train_queue[i] = v < (uint8_t)EntityType::max ? v : 0;
	}
}

static void refcheck(const IdPoolRef &ref) {
	if (ref == invalid_ref)
		throw std::runtime_error("invalid ref");
}

void NetPkg::set_entity_add(const Entity &e) {
	EntityView ev(e);
	set_entity_add(ev);
}

void NetPkg::set_entity_add(const EntityView &e) {
	entity_add(e, NetEntityControlType::add);
}

void NetPkg::set_entity_spawn(const Entity &e) {
	EntityView ev(e);
	set_entity_spawn(ev);
}

void NetPkg::set_entity_spawn(const EntityView &e) {
	entity_add(e, NetEntityControlType::spawn);
}

void NetPkg::set_entity_update(const Entity &e) {
	entity_add(EntityView(e), NetEntityControlType::update);
}

void NetPkg::set_entity_update(const EntityView &e) {
	entity_add(e, NetEntityControlType::update);
}

void NetPkg::entity_add(const EntityView &e, NetEntityControlType type) {
	static_assert(sizeof(float) <= sizeof(uint32_t));

	refcheck(e.ref);
	PkgWriter out(*this, NetPkgType::entity_mod);

	clear();
	writef("2H2I2F", (uint16_t)type, (uint16_t)e.type,
		e.ref.first, e.ref.second, e.x, e.y);
	writef("HHHB", (uint16_t)(e.angle * UINT16_MAX / (2 * M_PI)),
		e.playerid, e.subimage, (uint8_t)e.state);
	writef("bbBHH",
		(int8_t)(INT8_MAX * fmodf(e.x, 1)), (int8_t)(INT8_MAX * fmodf(e.y, 1)),
		e.stats.attack, e.stats.hp, e.stats.maxhp);
	writef("HHB", (uint16_t)e.train_left, (uint16_t)e.train_count, (uint8_t)e.train_type);
	writef("HH", (uint16_t)e.research_left, (uint16_t)e.research_id);
	writef("BI", (uint8_t)(e.built ? 1 : 0), (uint32_t)e.food_left);
	writef("2I", (uint32_t)e.target_ref.first, (uint32_t)e.target_ref.second);
	writef("H2F", (uint16_t)std::clamp((int)std::round(e.attack_cd), 0, 65535), e.proj_tx, e.proj_ty);
	writef("4IB2H2B", queue_word(e, 0), queue_word(e, 1), queue_word(e, 2), queue_word(e, 3), (uint8_t)(e.has_rally ? 1 : 0), e.rally_x, e.rally_y, e.flags, e.garrison);
}

void NetPkg::set_entity_update_batch(const std::vector<EntityView> &evs, size_t offset, size_t count) {
	PkgWriter out(*this, NetPkgType::entity_mod);
	clear();
	writef("2H", (uint16_t)NetEntityControlType::update_batch, (uint16_t)count);
	for (size_t i = 0; i < count; ++i) {
		const EntityView &e = evs[offset + i];
		refcheck(e.ref);
		writef("H2I2F", (uint16_t)e.type, e.ref.first, e.ref.second, e.x, e.y);
		writef("HHHB", (uint16_t)(e.angle * UINT16_MAX / (2 * M_PI)),
			e.playerid, e.subimage, (uint8_t)e.state);
		writef("bbBHH",
			(int8_t)(INT8_MAX * fmodf(e.x, 1)), (int8_t)(INT8_MAX * fmodf(e.y, 1)),
			e.stats.attack, e.stats.hp, e.stats.maxhp);
		writef("HHB", (uint16_t)e.train_left, (uint16_t)e.train_count, (uint8_t)e.train_type);
		writef("HH", (uint16_t)e.research_left, (uint16_t)e.research_id);
		writef("BI", (uint8_t)(e.built ? 1 : 0), (uint32_t)e.food_left);
		writef("2I", (uint32_t)e.target_ref.first, (uint32_t)e.target_ref.second);
		writef("H2F", (uint16_t)std::clamp((int)std::round(e.attack_cd), 0, 65535), e.proj_tx, e.proj_ty);
		writef("4IB2H2B", queue_word(e, 0), queue_word(e, 1), queue_word(e, 2), queue_word(e, 3), (uint8_t)(e.has_rally ? 1 : 0), e.rally_x, e.rally_y, e.flags, e.garrison);
	}
}

void NetPkg::set_entity_kill(IdPoolRef ref) {
	static_assert(sizeof(RefCounter) <= sizeof(uint32_t));
	refcheck(ref);
	PkgWriter out(*this, NetPkgType::entity_mod);

	clear();
	writef("H2I", NetEntityControlType::kill, ref.first, ref.second);
}

void NetPkg::entity_move(IdPoolRef ref, float x, float y) {
	refcheck(ref);
	PkgWriter out(*this, NetPkgType::entity_mod);

	clear();
	writef("2H2I2F", NetEntityControlType::task, EntityTaskType::move,
		ref.first, ref.second, x, y);
}

void NetPkg::entity_task(IdPoolRef r1, IdPoolRef r2, EntityTaskType type) {
	assert(type != EntityTaskType::move);
	refcheck(r1);
	refcheck(r2);
	PkgWriter out(*this, NetPkgType::entity_mod);

	clear();
	writef("2H4I", NetEntityControlType::task, type, r1.first, r1.second, r2.first, r2.second);
}

void NetPkg::entity_place(IdPoolRef src, EntityType type, unsigned x, unsigned y) {
	ZoneScoped;
	refcheck(src);
	PkgWriter out(*this, NetPkgType::entity_mod);

	clear();
	writef("2H2IH2I",
		NetEntityControlType::task,
		EntityTaskType::place_building,
		src.first, src.second, type, x, y);
}

void NetPkg::entity_research(IdPoolRef src, unsigned tech) {
	ZoneScoped;
	refcheck(src);
	PkgWriter out(*this, NetPkgType::entity_mod);

	clear();
	writef("2H2IH",
		NetEntityControlType::task,
		EntityTaskType::research,
		src.first, src.second, tech);
}

void NetPkg::entity_train(IdPoolRef src, EntityType type) {
	ZoneScoped;
	refcheck(src);
	PkgWriter out(*this, NetPkgType::entity_mod);

	clear();
	writef("2H2IH",
		NetEntityControlType::task,
		EntityTaskType::train_unit,
		src.first, src.second, type); // TODO add more info to message when technologies are supported
}

void NetPkg::entity_rally(IdPoolRef src, bool set, unsigned x, unsigned y) {
	ZoneScoped;
	refcheck(src);
	PkgWriter out(*this, NetPkgType::entity_mod);

	clear();
	writef("2H2IH2I",
		NetEntityControlType::task,
		EntityTaskType::set_rally,
		src.first, src.second, set ? 1u : 0u, x, y);
}

void NetPkg::entity_cancel_train(IdPoolRef src, unsigned slot) {
	ZoneScoped;
	refcheck(src);
	PkgWriter out(*this, NetPkgType::entity_mod);

	clear();
	writef("2H2IH",
		NetEntityControlType::task,
		EntityTaskType::cancel_train,
		src.first, src.second, slot);
}

void NetPkg::set_group_order(const GroupOrder &o) {
	ZoneScoped;
	const size_t count = std::min<size_t>(o.refs.size(), GroupOrder::max_refs);
	PkgWriter out(*this, NetPkgType::entity_mod);

	clear();
	writef("H5B3H", NetEntityControlType::group_order,
		(unsigned)o.type, o.player, (unsigned)o.formation, (unsigned)o.priority, (unsigned)o.flags,
		o.x, o.y, (unsigned)count);
	for (size_t i = 0; i < count; ++i)
		writef("2I", o.refs[i].first, o.refs[i].second);
}

NetEntityMod NetPkg::get_entity_mod() {
	ZoneScoped;
	unsigned pos = read(NetPkgType::entity_mod, "H");
	NetEntityControlType type = (NetEntityControlType)u16(0);

	switch (type) {
	case NetEntityControlType::add:
	case NetEntityControlType::spawn:
	case NetEntityControlType::update: {
		EntityView ev;
		args.clear();

		pos += read("H2I2FHHHBbbBHHHHBHHBI2IH2F4IB2H2B", args, pos);

		ev.type = (EntityType)u16(0);
		ev.ref.first = u32(1); ev.ref.second = u32(2);
		ev.x = F32(3); ev.y = F32(4);

		ev.angle = u16(5) * (2 * M_PI) / UINT16_MAX;
		ev.playerid = u16(6);
		ev.subimage = u16(7);

		ev.state = (EntityState)u8(8);
		int8_t dx = i8(9), dy = i8(10);

		if (dx || dy) {
			ev.x += dx / (float)INT8_MAX;
			ev.y += dy / (float)INT8_MAX;
		}

		ev.stats.attack = u8(11);
		ev.stats.hp     = u16(12);
		ev.stats.maxhp  = u16(13);
		ev.train_left   = u16(14);
		ev.train_count  = u16(15);
		ev.train_type   = (EntityType)u8(16);
		ev.research_left = u16(17);
		ev.research_id = u16(18);
		ev.built = u8(19) != 0;
		ev.food_left = u32(20);
		ev.target_ref.first = u32(21);
		ev.target_ref.second = u32(22);
		ev.attack_cd = (float)u16(23);
		ev.proj_tx = F32(24);
		ev.proj_ty = F32(25);
		unpack_queue(ev, u32(26), u32(27), u32(28), u32(29));
		ev.has_rally = u8(30) != 0;
		ev.rally_x = u16(31);
		ev.rally_y = u16(32);
		ev.flags = u8(33);
		ev.garrison = u8(34);

		return NetEntityMod(ev, type);
	}
	case NetEntityControlType::update_batch: {
		args.clear();
		pos += read("H", args, pos);
		uint16_t count = u16(0);
		std::vector<EntityView> batch;
		batch.reserve(count);
		for (uint16_t i = 0; i < count; ++i) {
			EntityView ev;
			args.clear();
			pos += read("H2I2FHHHBbbBHHHHBHHBI2IH2F4IB2H2B", args, pos);
			ev.type = (EntityType)u16(0);
			ev.ref.first = u32(1); ev.ref.second = u32(2);
			ev.x = F32(3); ev.y = F32(4);
			ev.angle = u16(5) * (2 * M_PI) / UINT16_MAX;
			ev.playerid = u16(6);
			ev.subimage = u16(7);
			ev.state = (EntityState)u8(8);
			int8_t dx = i8(9), dy = i8(10);
			if (dx || dy) {
				ev.x += dx / (float)INT8_MAX;
				ev.y += dy / (float)INT8_MAX;
			}
			ev.stats.attack = u8(11);
			ev.stats.hp     = u16(12);
			ev.stats.maxhp  = u16(13);
			ev.train_left   = u16(14);
			ev.train_count  = u16(15);
			ev.train_type   = (EntityType)u8(16);
			ev.research_left = u16(17);
			ev.research_id = u16(18);
			ev.built = u8(19) != 0;
			ev.food_left = u32(20);
			ev.target_ref.first = u32(21);
			ev.target_ref.second = u32(22);
			ev.attack_cd = (float)u16(23);
			ev.proj_tx = F32(24);
			ev.proj_ty = F32(25);
			unpack_queue(ev, u32(26), u32(27), u32(28), u32(29));
			ev.has_rally = u8(30) != 0;
			ev.rally_x = u16(31);
			ev.rally_y = u16(32);
			ev.flags = u8(33);
			ev.garrison = u8(34);
			batch.emplace_back(ev);
		}
		return NetEntityMod(std::move(batch));
	}
	case NetEntityControlType::group_order: {
		GroupOrder o;
		args.clear();
		pos += read("5B3H", args, pos);
		const unsigned count = u16(7);
		if (u8(0) >= (unsigned)GroupOrderType::max || u8(2) >= (unsigned)FormationMode::max
			|| u8(3) >= (unsigned)AttackPriority::max || count > GroupOrder::max_refs)
			throw std::runtime_error("bad group order");
		o.type = (GroupOrderType)u8(0);
		o.player = u8(1);
		o.formation = (FormationMode)u8(2);
		o.priority = (AttackPriority)u8(3);
		o.flags = u8(4);
		o.x = u16(5);
		o.y = u16(6);
		o.refs.reserve(count);
		for (unsigned i = 0; i < count; ++i) {
			args.clear();
			pos += read("2I", args, pos);
			o.refs.emplace_back(u32(0), u32(1));
		}
		return NetEntityMod(o);
	}
	case NetEntityControlType::kill: {
		IdPoolRef ref;
		args.clear();

		pos += read("2I", args, pos);
		ref.first  = u32(0);
		ref.second = u32(1);

		return NetEntityMod(ref);
	}
	case NetEntityControlType::task: {
		args.clear();
		pos += read("H", args, pos);
		EntityTaskType type = (EntityTaskType)u16(0);

		switch (type) {
			case EntityTaskType::move: {
				pos += read("4I", args, pos);

				return NetEntityMod(EntityTask(IdPoolRef(u32(1), u32(2)), u32(3), u32(4)));
			}
			case EntityTaskType::attack:
			case EntityTaskType::infer: {
				pos += read("4I", args, pos);

				return NetEntityMod(EntityTask(type, IdPoolRef(u32(1), u32(2)), IdPoolRef(u32(3), u32(4))));
			}
			case EntityTaskType::train_unit: {
				pos += read("2IH", args, pos);

				IdPoolRef src;
				src.first  = u32(1);
				src.second = u32(2);

				EntityType train = (EntityType)u16(3);

				return NetEntityMod(EntityTask(src, train));
			}
			case EntityTaskType::research: {
				pos += read("2IH", args, pos);

				IdPoolRef src;
				src.first  = u32(1);
				src.second = u32(2);

				return NetEntityMod(EntityTask::research_task(src, u16(3)));
			}
			case EntityTaskType::place_building: {
				pos += read("2IH2I", args, pos);

				IdPoolRef src;
				src.first  = u32(1);
				src.second = u32(2);

				EntityType building = (EntityType)u16(3);
				return NetEntityMod(EntityTask(src, building, u32(4), u32(5)));
			}
			case EntityTaskType::cancel_train: {
				pos += read("2IH", args, pos);

				IdPoolRef src;
				src.first  = u32(1);
				src.second = u32(2);
				return NetEntityMod(EntityTask::cancel_train_task(src, u16(3)));
			}
			case EntityTaskType::set_rally: {
				pos += read("2IH2I", args, pos);

				IdPoolRef src;
				src.first  = u32(1);
				src.second = u32(2);
				return NetEntityMod(EntityTask::rally_task(src, u16(3) != 0, u32(4), u32(5)));
			}
			default:
				break;
		}

		throw std::runtime_error("unknown entity task type");
	}
	default:
		throw std::runtime_error("unknown entity control packet");
	}
}


}
