#include "../server.hpp"

#include "../legacy/legacy.hpp"

namespace aoe {

std::optional<Peer> Server::try_peer_copy(IdPoolRef ref) {
	std::lock_guard<std::mutex> lk(m_peers);
	SocketRef *sr = refs.try_get(ref);
	if (!sr)
		return std::nullopt;
	Peer key(sr->sock, "", "", false);

	auto it = peers.find(key);
	if (it == peers.end())
		return std::nullopt;

	std::optional<Peer> out;
	out.emplace(it->first);
	return out;
}

const Peer *Server::try_peer(IdPoolRef ref) {
	thread_local std::optional<Peer> tl_peer;
	tl_peer.reset();
	if (auto copy = try_peer_copy(ref))
		tl_peer.emplace(*copy);
	return tl_peer ? &*tl_peer : nullptr;
}

ClientInfo &Server::get_ci(IdPoolRef ref) {
	Peer p(refs.at(ref).sock, "", "", false);
	return peers.at(p);
}

bool Server::process(const Peer &p, NetPkg &pkg, std::deque<uint8_t> &out) {
	pkg.ntoh();

	switch (pkg.type()) {
		case NetPkgType::set_protocol:
			return chk_protocol(p, out, pkg);
		case NetPkgType::chat_text: {
			NetChatMessage msg = pkg.chat_message();
			IdPoolRef sender = invalid_ref;
			unsigned sender_slot = 0;
			unsigned sender_team = 0;
			{
				std::lock_guard<std::mutex> lk(m_peers);
				auto it = peers.find(p);
				if (it == peers.end())
					return false;
				sender = it->second.ref;
				if (auto idx = w.ref2idx(sender)) {
					sender_slot = idx.value();
					if (sender_slot < w.scn.players.size())
						sender_team = w.scn.players[sender_slot].team;
				}
			}

			// Clamp message & prevent spoofing by stamping authoritative sender + player color
			std::string text = msg.text.substr(0, MAX_CHAT_LEN);
			ChatChannel ch = msg.channel;
			if (ch == ChatChannel::system)
				ch = ChatChannel::all; // clients cannot forge system messages

			NetPkg outgoing;
			outgoing.set_chat_text(sender, text, ch, (uint8_t)sender_slot);

			if (ch == ChatChannel::all) {
				broadcast(outgoing);
			} else {
				// Route to allies or co-op partners only (+ always echo back to sender)
				std::vector<Peer> targets;
				{
					std::lock_guard<std::mutex> lk(m_peers);
					for (const auto &kv : peers) {
						IdPoolRef r = kv.second.ref;
						if (r == sender) {
							targets.push_back(kv.first);
							continue;
						}
						auto rslot = w.ref2idx(r);
						if (!rslot.has_value())
							continue;
						unsigned slot = rslot.value();
						if (ch == ChatChannel::coop) {
							if (sender_slot >= first_player_idx && slot == sender_slot)
								targets.push_back(kv.first);
						} else if (ch == ChatChannel::allies) {
							bool same_slot = (sender_slot >= first_player_idx && slot == sender_slot);
							bool same_team = (sender_team > 0 && slot < w.scn.players.size() && w.scn.players[slot].team == sender_team);
							if (same_slot || same_team)
								targets.push_back(kv.first);
						}
					}
				}
				for (const Peer &tp : targets)
					send(tp, outgoing);
			}

			if (m_running && sender_slot >= first_player_idx) {
				w.add_event(sender, WorldEventType::chat, EventChat(sender_slot, text));
			}
			return true;
		}
		case NetPkgType::start_game:
			start_game(p);
			break;
		case NetPkgType::set_scn_vars: {
			auto scn = pkg.get_scn_vars();
			return set_scn_vars(p, scn);
		}
		case NetPkgType::set_username:
			return chk_username(p, out, pkg.username());
		case NetPkgType::client_info:
			return process_clientinfo(p, pkg);
		case NetPkgType::playermod: {
			auto cntl = pkg.get_player_control();
			return process_playermod(p, cntl, out);
		}
		case NetPkgType::peermod: {
			auto ctl = pkg.get_peer_control();
			if (ctl.type == NetPeerControlType::kick)
				kick_peer(p, ctl.ref);
			return true;
		}
		case NetPkgType::entity_mod: {
			auto ent = pkg.get_entity_mod();
			return process_entity_mod(p, ent, out);
		}
		case NetPkgType::cam_set: {
			auto cam = pkg.get_cam_set();
			return cam_set(p, cam);
		}
		case NetPkgType::gamespeed_control: {
			auto spd = pkg.get_gamespeed();
			gamespeed_control(p, spd);
			break;
		}
		case NetPkgType::ping: {
			NetPing ping = pkg.get_ping();
			if (!ping.is_reply) {
				// Reply immediately with pong so client can compute RTT
				NetPkg reply;
				reply.set_ping(ping.seq, true, ping.rtt_ms);
				reply.write(out);

				// Client piggybacks its latest measured RTT in ping.rtt_ms — store and broadcast
				IdPoolRef ref = invalid_ref;
				bool changed = false;
				{
					std::lock_guard<std::mutex> lk(m_peers);
					auto it = peers.find(p);
					if (it != peers.end()) {
						ref = it->second.ref;
						if (it->second.ping_ms != ping.rtt_ms) {
							it->second.ping_ms = ping.rtt_ms;
							changed = true;
						}
					}
				}
				if (changed && ref != invalid_ref) {
					NetPkg bpkg;
					bpkg.set_peer_ping(ref, ping.rtt_ms);
					broadcast(bpkg);
				}
			}
			return true;
		}
		default:
			fprintf(stderr, "bad type: %u\n", (unsigned)pkg.type());
			return false;
	}

	return true;
}

IdPoolRef Server::peer2ref(const Peer &p) {
	std::lock_guard<std::mutex> lk(m_peers);
	return peers.at(p).ref;
}

bool Server::cam_set(const Peer &p, NetCamSet &cam) {
	IdPoolRef ref = peer2ref(p);
	w.add_event(ref, WorldEventType::peer_cam_move, EventCameraMove(ref, cam));

	return true;
}

void Server::gamespeed_control(const Peer &p, const NetGamespeedControl &control) {
	IdPoolRef ref = peer2ref(p);
	w.add_event(ref, WorldEventType::gamespeed_control, control);
}

void Server::start_game(const Peer &p) {
	if (m_running || !p.is_host)
		return;

	// Verify all peers are ready and every connected peer has claimed a player slot (including co-op shared slots!)
	bool ready = true;
	bool all_claimed = true;
	std::string missing_ready_name;
	std::string missing_slot_name;
	{
		lock lk(m_peers);
		for (const auto &kv : peers) {
			const ClientInfo &ci = kv.second;
			if (!ci.is_ready()) {
				ready = false;
				missing_ready_name = ci.username;
				break;
			}
			auto oit = w.scn.owners.find(ci.ref);
			if (oit == w.scn.owners.end() || oit->second < first_player_idx || oit->second >= w.scn.players.size()) {
				all_claimed = false;
				missing_slot_name = ci.username;
			}
		}
	}

	if (!ready) {
		NetPkg pkg;
		pkg.set_chat_text(invalid_ref, "Waiting for " + missing_ready_name + " to click \"I'm Ready!\"", ChatChannel::system, 0);
		broadcast(pkg);
		return;
	}
	if (!all_claimed) {
		NetPkg pkg;
		pkg.set_chat_text(invalid_ref, missing_slot_name + " must claim or co-op a player slot before starting", ChatChannel::system, 0);
		broadcast(pkg);
		return;
	}

	if (world_thread.joinable())
		world_thread.join();

	m_running = true;
	world_thread = std::thread([this]() {
		w.eventloop(*this, nullptr);
		m_running = false;
	});
}

}
