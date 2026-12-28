#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace aoe {

/**
 * Framed binary channel abstraction used by Client for non-TCP transports
 * (e.g., WebRTC DataChannel P2P behind NAT routers).
 */
class IClientChannel {
public:
	virtual ~IClientChannel() = default;
	virtual void send_frame(const uint8_t *data, size_t len) = 0;
	virtual bool recv_frame(std::vector<uint8_t> &out) = 0;
	virtual void shutdown() = 0;
	virtual std::string label() const { return "Online P2P"; }
};

}
