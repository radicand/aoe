#pragma once

#include "transport.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace aoe {

class Server;

struct WebRtcConfig {
	std::string signaling_broker = "wss://broker.emqx.io:8084/mqtt";
	std::string stun_server = "stun:stun.l.google.com:19302";
	std::string turn_server;
};

enum class WebRtcState {
	idle,
	connecting_signaling,
	listening,
	punching_nat,
	connected,
	failed,
};

struct WebRtcStatus {
	WebRtcState state = WebRtcState::idle;
	std::string room_code;
	std::string detail;
	unsigned p2p_peers = 0;
};

/** Generate a human-friendly room code like "BRONZE-7429". */
std::string generate_room_code();

/** Returns true if this binary was compiled with libdatachannel WebRTC P2P support. */
bool webrtc_p2p_supported() noexcept;

/**
 * Host-side WebRTC P2P bridge: listens on decentralized signaling for a room code,
 * performs ICE/STUN NAT traversal per joining client, and feeds framed NetPkg messages
 * directly into Server::external_incoming / external_recv / external_dropped.
 */
class WebRtcHost final {
	struct Impl;
	std::unique_ptr<Impl> impl;
public:
	WebRtcHost();
	~WebRtcHost();

	WebRtcHost(const WebRtcHost&) = delete;
	WebRtcHost &operator=(const WebRtcHost&) = delete;

	bool start(Server &srv, const std::string &room_code, const WebRtcConfig &cfg, std::string &out_err);
	void stop();
	WebRtcStatus status() const;
};

/**
 * Client-side WebRTC P2P dialer: exchanges encrypted SDP + ICE candidates via
 * decentralized signaling for `room_code` and returns a connected IClientChannel.
 */
std::shared_ptr<IClientChannel> webrtc_dial_room(
	const std::string &room_code,
	const WebRtcConfig &cfg,
	std::function<void(const std::string&)> on_progress,
	std::string &out_err,
	unsigned timeout_ms = 15000);

}
