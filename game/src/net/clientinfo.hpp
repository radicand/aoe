#pragma once

#include <cstdint>
#include <string>

#include <idpool.hpp>

namespace aoe {

enum class ClientInfoFlags {
	ready = 1 << 0,
	host  = 1 << 1,
};

class ClientInfo final {
public:
	std::string username;
	unsigned flags;
	IdPoolRef ref;
	uint16_t ping_ms;

	ClientInfo() : username(), flags(0), ref(invalid_ref), ping_ms(0) {}
	ClientInfo(IdPoolRef ref, const std::string &username, unsigned flags = 0)
		: username(username), flags(flags), ref(ref), ping_ms(0) {}

	bool is_ready() const noexcept { return (flags & (unsigned)ClientInfoFlags::ready) != 0; }
	bool is_host() const noexcept { return (flags & (unsigned)ClientInfoFlags::host) != 0; }
};

}
