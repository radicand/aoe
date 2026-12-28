#include "../../server.hpp"

#include <cstdio>

namespace aoe {

bool Server::process_clientinfo(const Peer &p, NetPkg &pkg) {
	NetClientInfoControl ctl(pkg.get_client_info());
	bool ready = ctl.v != 0;

	IdPoolRef ref = invalid_ref;
	{
		lock lk(m_peers);
		auto it = peers.find(p);
		if (it == peers.end())
			return false;
		ClientInfo &ci = it->second;
		ref = ci.ref;

		if (ready)
			ci.flags |= (unsigned)ClientInfoFlags::ready;
		else
			ci.flags &= ~(unsigned)ClientInfoFlags::ready;
	}

	// Broadcast peer ready state to all clients so everyone sees lobby checkmarks
	NetPkg out;
	out.set_peer_ready(ref, ready);
	broadcast(out);

	return true;
}

}
