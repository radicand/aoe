#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace aoe {

enum class NatStatus {
	idle,
	probing,
	mapped_upnp,
	mapped_natpmp,
	failed,
};

struct NatInfo {
	NatStatus status = NatStatus::idle;
	std::string external_ip;
	uint16_t external_port = 0;
	std::string detail;
};

/**
 * Automatic router port-mapping via UPnP IGD (SSDP + SOAP) with NAT-PMP fallback.
 * Zero external library dependencies; runs asynchronously and unmaps on stop/destruction.
 */
class NatMapper final {
	mutable std::mutex m;
	NatInfo info;
	std::thread worker;
	std::atomic<bool> stop_flag{false};

	// Saved UPnP control URL / service type for clean DeletePortMapping on teardown
	std::string upnp_host;
	uint16_t upnp_port = 0;
	std::string upnp_control_path;
	std::string upnp_service_type;
	uint16_t mapped_internal_port = 0;
	bool mapped_via_upnp = false;
	bool mapped_via_natpmp = false;
	std::string natpmp_gateway;

public:
	NatMapper() = default;
	~NatMapper();

	NatMapper(const NatMapper&) = delete;
	NatMapper &operator=(const NatMapper&) = delete;

	void start_map_tcp(uint16_t port, const char *description = "Dawn of Antiquity");
	void stop_and_unmap();
	NatInfo snapshot() const;

private:
	bool try_upnp(uint16_t port, const char *description);
	bool try_natpmp(uint16_t port);
	void unmap_upnp();
	void unmap_natpmp();
};

/** Best-effort discovery of a non-loopback local IPv4 address for LAN display. */
std::string get_local_ipv4();

}
