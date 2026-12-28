#include "../../server.hpp"

#include <algorithm>
#include <except.hpp>

namespace aoe {

std::string NetPkg::username() {
	read(NetPkgType::set_username, "40s");
	return str(0);
}

void NetPkg::set_username(const std::string &s) {
	PkgWriter out(*this, NetPkgType::set_username);
	clear();
	size_t len = std::min<size_t>(s.size(), 40);
	writef("40s", len, s.c_str());
}

}
