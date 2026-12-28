#include "../../server.hpp"

namespace aoe {

ClientView::ClientView()
	: me(invalid_ref), scn(), peers(), gameover(false), victory(false)
	, playerindex(0), my_ping_ms(0), transport_label("TCP/IP") {}

bool ClientView::try_read(IClient &c) {
	std::unique_lock lk(c.m, std::defer_lock);

	if (!lk.try_lock())
		return false;

	// only copy what has been changed
	if (c.modflags & (unsigned)ClientModFlags::scn)
		scn = c.scn;
	if (c.modflags & (unsigned)ClientModFlags::ref)
		me = c.me;

	if (Client *rc = dynamic_cast<Client*>(&c)) {
		peers = rc->peers;
		my_ping_ms = rc->my_ping_ms.load(std::memory_order_relaxed);
		transport_label = rc->transport_lbl;
	}

	gameover = c.gameover;
	victory = c.victory;
	playerindex = c.playerindex;

	c.modflags = 0;

	return true;
}

}
