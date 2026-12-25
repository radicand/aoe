#include "../../server.hpp"

#include "../../engine.hpp"

namespace aoe {

void Client::resource_ctl(NetPkg &pkg) {
	PlayerView status = pkg.get_player_status();
	g.set_player_status(status.index, status);
}

}
