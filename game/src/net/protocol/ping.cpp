#include "../../server.hpp"

#include <except.hpp>

namespace aoe {

void NetPkg::set_ping(uint32_t seq, bool is_reply, uint16_t rtt_ms) {
	PkgWriter out(*this, NetPkgType::ping);
	clear();
	writef("IBH", seq, (uint8_t)(is_reply ? 1 : 0), rtt_ms);
}

NetPing NetPkg::get_ping() {
	read(NetPkgType::ping, "IBH");
	NetPing p;
	p.seq = u32(0);
	p.is_reply = u8(1);
	p.rtt_ms = u16(2);
	return p;
}

}
