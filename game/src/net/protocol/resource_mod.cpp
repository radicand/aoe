#include "../../server.hpp"

#include <cassert>
#include <except.hpp>

#include "../../debug.hpp"

namespace aoe {

void NetPkg::set_resources(const Resources &res) {
	PlayerView view{PlayerSetting()};
	view.res = res;
	set_player_status(view);
}

Resources NetPkg::get_resources() {
	return get_player_status().res;
}

void NetPkg::set_player_status(const PlayerView &p) {
	ZoneScoped;
	PkgWriter out(*this, NetPkgType::resmod);

	clear();
	writef("i", (int)p.index);
	writef("4i", p.res.wood, p.res.food, p.res.gold, p.res.stone);
	writef("4i", (int)p.age, (int)p.pop, (int)p.pop_cap,
		(p.steroids ? 1 : 0) | (p.explored ? 2 : 0) | (p.no_fog ? 4 : 0) | (p.smart_seek ? 8 : 0) | (p.auto_shelter ? 16 : 0));
	writef("4I", p.techs[0], p.techs[1], p.techs[2], p.techs[3]);
}

PlayerView NetPkg::get_player_status() {
	ZoneScoped;
	ntoh();

	if ((NetPkgType)hdr.type != NetPkgType::resmod)
		throw std::runtime_error("not a resources control packet");

	args.clear();
	read("i4i4i4I", args);
	PlayerView view{PlayerSetting()};
	view.index = (unsigned)i32(0);
	view.res.wood = i32(1);
	view.res.food = i32(2);
	view.res.gold = i32(3);
	view.res.stone = i32(4);
	view.age = (unsigned)i32(5);
	view.pop = (unsigned)i32(6);
	view.pop_cap = (unsigned)i32(7);
	int flags = i32(8);
	view.steroids = flags & 1;
	view.explored = flags & 2;
	view.no_fog = flags & 4;
	view.smart_seek = flags & 8;
	view.auto_shelter = flags & 16;
	view.techs[0] = u32(9);
	view.techs[1] = u32(10);
	view.techs[2] = u32(11);
	view.techs[3] = u32(12);
	return view;
}

}
