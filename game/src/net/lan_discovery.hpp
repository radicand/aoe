#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace aoe {

static constexpr uint16_t LAN_DISCOVERY_PORT = 32769;

struct LanGameInfo {
	std::string host_name;
	std::string ip;
	uint16_t tcp_port = 32768;
	uint8_t human_count = 1;
	uint8_t slot_count = 4;
	uint16_t map_size = 120;
	std::chrono::steady_clock::time_point last_seen{};
};

/** Periodically broadcasts lobby presence on the LAN while hosting. */
class LanBeacon final {
	std::atomic<bool> running{false};
	std::thread worker;
	mutable std::mutex m;
	std::string host_name;
	uint16_t tcp_port = 32768;
	uint8_t human_count = 1;
	uint8_t slot_count = 4;
	uint16_t map_size = 120;

public:
	LanBeacon() = default;
	~LanBeacon();

	LanBeacon(const LanBeacon&) = delete;
	LanBeacon &operator=(const LanBeacon&) = delete;

	void start(const std::string &host_name, uint16_t tcp_port, uint8_t humans, uint8_t slots, uint16_t map_size);
	void update(const std::string &host_name, uint8_t humans, uint8_t slots, uint16_t map_size);
	void stop();
};

/** Listens for LAN game beacons while the user is browsing the Multiplayer screen. */
class LanBrowser final {
	std::atomic<bool> running{false};
	std::thread worker;
	mutable std::mutex m;
	std::vector<LanGameInfo> games;

public:
	LanBrowser() = default;
	~LanBrowser();

	LanBrowser(const LanBrowser&) = delete;
	LanBrowser &operator=(const LanBrowser&) = delete;

	void start();
	void stop();
	std::vector<LanGameInfo> snapshot() const;
};

}
