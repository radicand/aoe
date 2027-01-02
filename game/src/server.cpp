#include "server.hpp"

#include "engine.hpp"
#include "engine/audio.hpp"

#include <random>
#include <string.hpp>

namespace aoe {

IServer::IServer() : cv_active(), lk_active(), m_active(false) {}

bool IServer::active() noexcept {
	std::lock_guard<std::mutex> lk(lk_active);
	return m_active;
}

void IServer::set_active(bool v) {
	{
		std::lock_guard<std::mutex> lk(lk_active);
		m_active = v;
	}
	cv_active.notify_all();
}

void IServer::wait_active(bool exp) {
	std::unique_lock<std::mutex> lk(lk_active);
	while (m_active != exp)
		cv_active.wait(lk);
}

Server::Server()
	: ServerSocketController(), IServer()
	, s(), m_running(false), m_peers(), port(0), protocol(PROTOCOL_VERSION), peers(), refs(), w(), civs()
	, world_thread(), m_ext(), ext_socks(), ext_send(), ext_drop() {}

Server::~Server() {
	close();
}

void Server::set_external_transport(
	std::function<void(SOCKET, const uint8_t*, size_t)> send_fn,
	std::function<void(SOCKET)> drop_fn)
{
	std::lock_guard<std::mutex> lk(m_ext);
	ext_send = std::move(send_fn);
	ext_drop = std::move(drop_fn);
}

void Server::init_default_lobby() {
	if (w.scn.players.size() > first_player_idx)
		return;
	std::random_device rd;
	std::mt19937 gen(rd());
	unsigned ncivs = std::max(1u, (unsigned)civnames.size());
	std::uniform_int_distribution<unsigned> rngCiv(0, ncivs - 1);

	w.scn.players.resize(first_player_idx + 4);
	for (unsigned i = first_player_idx; i < w.scn.players.size(); ++i) {
		PlayerSetting &ps = w.scn.players[i];
		ps.color = i - first_player_idx;
		ps.civ = (int)rngCiv(gen);
		ps.team = 0;
		ps.active = true;
		if (i <= first_player_idx + 1) {
			ps.slot_kind = SlotKind::open;
			ps.type = PlayerType::human;
			ps.name.clear();
		} else {
			ps.slot_kind = SlotKind::cpu;
			ps.type = PlayerType::cpu;
			ps.name = "Computer";
		}
	}
}

/** External (e.g. WebRTC P2P) peers use made-up socket ids below -1. NOTE SOCKET is unsigned on Windows. */
static bool is_external(SOCKET sock) noexcept {
	return (intptr_t)sock < -1;
}

bool Server::accept_peer(const Peer &p) {
	std::lock_guard<std::mutex> lk(m_peers);

	if (peers.size() >= max_peers || m_running)
		return false;

	init_default_lobby();

	std::string name(p.host + ":" + p.server);
	auto ins = refs.emplace(p.sock);
	IdPoolRef ref(ins.first->first);
	unsigned init_flags = p.is_host ? (unsigned)ClientInfoFlags::host : 0u;
	peers[p] = ClientInfo(ref, name, init_flags);

	NetPkg pkg;

	// Announce new peer to everyone
	pkg.set_incoming(ref);
	broadcast(pkg);

	pkg.set_chat_text(invalid_ref, name + " joined the lobby", ChatChannel::system, 0);
	broadcast(pkg);

	// Identify self to the joining peer
	pkg.set_peer_ref(ref);
	send(p, pkg);

	pkg.set_username(name);
	send(p, pkg);

	// Send complete lobby snapshot to the joining peer so late joiners see
	// exact scenario settings, all slots (name/civ/team/slot_kind), all peers
	// (username/ready/ping), and all existing co-op slot claims!
	pkg.set_scn_vars(w.scn);
	send(p, pkg);

	pkg.set_player_resize(w.scn.players.size());
	send(p, pkg);

	for (unsigned i = first_player_idx; i < w.scn.players.size(); ++i) {
		const PlayerSetting &ps = w.scn.players[i];
		pkg.set_player_slot_kind((uint16_t)i, ps.slot_kind);
		send(p, pkg);
		pkg.set_player_name((uint16_t)i, ps.name);
		send(p, pkg);
		pkg.set_player_civ((uint16_t)i, (uint16_t)ps.civ);
		send(p, pkg);
		pkg.set_player_team((uint16_t)i, (uint16_t)ps.team);
		send(p, pkg);
	}

	for (const auto &kv : peers) {
		IdPoolRef r = kv.second.ref;
		if (ref == r)
			continue;
		pkg.set_incoming(r);
		send(p, pkg);
		pkg.set_ref_username(r, kv.second.username);
		send(p, pkg);
		pkg.set_peer_ready(r, kv.second.is_ready());
		send(p, pkg);
		pkg.set_peer_ping(r, kv.second.ping_ms);
		send(p, pkg);
	}

	for (const auto &kv : w.scn.owners) {
		pkg.set_claim_player(kv.first, (uint16_t)kv.second);
		send(p, pkg);
	}

	// Auto-claim first unclaimed open slot for convenience (host gets slot 1, joiners get next open slot).
	// If no open slot is free, leave unassigned (0) so they can click "+ Co-op" on any human slot!
	unsigned auto_slot = 0;
	for (unsigned i = first_player_idx; i < w.scn.players.size(); ++i) {
		if (w.scn.players[i].slot_kind != SlotKind::open)
			continue;
		bool taken = false;
		for (const auto &okv : w.scn.owners) {
			if (okv.second == i) {
				taken = true;
				break;
			}
		}
		if (!taken) {
			auto_slot = i;
			break;
		}
	}
	if (auto_slot >= first_player_idx) {
		w.scn.owners[ref] = auto_slot;
		pkg.set_claim_player(ref, (uint16_t)auto_slot);
		broadcast(pkg);
	}

	return true;
}

bool Server::incoming(ServerSocket &s, const Peer &p) {
	return accept_peer(p);
}

bool Server::external_incoming(SOCKET synth_sock, const std::string &label) {
	{
		std::lock_guard<std::mutex> lk(m_ext);
		ext_socks.insert(synth_sock);
	}
	Peer p(synth_sock, label.c_str(), "p2p", false);
	if (!accept_peer(p)) {
		std::lock_guard<std::mutex> lk(m_ext);
		ext_socks.erase(synth_sock);
		return false;
	}
	return true;
}

bool Server::external_recv(SOCKET synth_sock, const uint8_t *data, size_t len) {
	Peer key(synth_sock, "", "", false);
	std::optional<Peer> peer_copy;
	{
		std::lock_guard<std::mutex> lk(m_peers);
		auto it = peers.find(key);
		if (it == peers.end())
			return false;
		peer_copy.emplace(it->first);
	}

	std::deque<uint8_t> in(data, data + len);
	std::deque<uint8_t> out;
	bool keep = true;
	while (proper_packet(s, in) > 0) {
		try {
			NetPkg pkg(in);
			keep = process(*peer_copy, pkg, out);
		} catch (const std::exception &e) {
			fprintf(stderr, "%s: failed to process packet: %s\n", __func__, e.what());
			keep = true;
		}
		if (!keep)
			break;
	}

	if (!out.empty()) {
		std::vector<uint8_t> buf(out.begin(), out.end());
		std::lock_guard<std::mutex> lk(m_ext);
		if (ext_send)
			ext_send(synth_sock, buf.data(), buf.size());
	}
	return keep;
}

void Server::drop_peer_internal(const Peer &p) {
	std::string name;
	IdPoolRef ref = invalid_ref;
	unsigned prev_slot = 0;
	unsigned remaining_coop = 0;

	{
		lock lk(m_peers);
		auto it = peers.find(p);
		if (it == peers.end())
			return;
		ClientInfo ci = it->second;
		name = ci.username;
		ref = ci.ref;

		auto oit = w.scn.owners.find(ref);
		if (oit != w.scn.owners.end())
			prev_slot = oit->second;

		refs.erase(ci.ref);
		peers.erase(it);
		w.scn.remove(ci.ref);

		if (prev_slot >= first_player_idx) {
			for (const auto &kv : w.scn.owners) {
				if (kv.second == prev_slot)
					++remaining_coop;
			}
		}
	}

	NetPkg pkg;
	pkg.set_dropped(ref);
	broadcast(pkg);

	std::string msg = name + " left";
	if (m_running && prev_slot >= first_player_idx && remaining_coop > 0)
		msg = name + " disconnected (co-op partner remains in control)";
	pkg.set_chat_text(invalid_ref, msg, ChatChannel::system, 0);
	broadcast(pkg);
}

void Server::dropped(ServerSocket &s, const Peer &p) {
	drop_peer_internal(p);
}

void Server::external_dropped(SOCKET synth_sock) {
	{
		std::lock_guard<std::mutex> lk(m_ext);
		ext_socks.erase(synth_sock);
	}
	Peer key(synth_sock, "", "", false);
	drop_peer_internal(key);
}

void Server::stopped() {
	std::lock_guard<std::mutex> lk(m_peers);
	peers.clear();
}

void Server::unready_all_locked() {
	NetPkg pkg;
	for (auto &kv : peers) {
		if (kv.second.is_ready()) {
			kv.second.flags &= ~(unsigned)ClientInfoFlags::ready;
			pkg.set_peer_ready(kv.second.ref, false);
			broadcast(pkg);
		}
	}
}

void Server::kick_peer(const Peer &requester, IdPoolRef target_ref) {
	if (!requester.is_host)
		return;
	SOCKET target_sock = INVALID_SOCKET;
	std::string target_name;
	{
		std::lock_guard<std::mutex> lk(m_peers);
		for (const auto &kv : peers) {
			if (kv.second.ref == target_ref && !kv.first.is_host) {
				target_sock = kv.first.sock;
				target_name = kv.second.username;
				break;
			}
		}
	}
	if (target_sock == INVALID_SOCKET)
		return;

	NetPkg pkg;
	pkg.set_chat_text(invalid_ref, target_name + " was kicked by host", ChatChannel::system, 0);
	broadcast(pkg);

	if (is_external(target_sock)) {
		std::lock_guard<std::mutex> lk(m_ext);
		if (ext_drop)
			ext_drop(target_sock);
	} else {
		s.drop_peer(target_sock);
	}
}

int Server::proper_packet(ServerSocket &s, const std::deque<uint8_t> &q) {
	if (q.size() < NetPkgHdr::size)
		return 0;

	union hdr {
		uint16_t v[2];
		uint8_t b[4];
	} data;

	static_assert(sizeof(data) == NetPkgHdr::size);

	for (unsigned i = 0; i < NetPkgHdr::size; ++i)
		data.b[i] = q[i];

	NetPkgHdr h(data.v[0], data.v[1], false);
	h.ntoh();

	return q.size() - NetPkgHdr::size >= h.payload;
}

void Server::broadcast(NetPkg &pkg, bool include_host) {
	std::vector<uint8_t> v;
	pkg.write(v);
	s.broadcast(v.data(), (int)v.size(), include_host);

	// Also deliver to any connected external (e.g. WebRTC P2P) peers without touching m_peers
	std::lock_guard<std::mutex> lk(m_ext);
	if (ext_send && !ext_socks.empty()) {
		for (SOCKET es : ext_socks)
			ext_send(es, v.data(), v.size());
	}
}

void Server::broadcast_entity_updates(const std::vector<EntityView> &evs) {
	static constexpr size_t kBatchMax = 48;
	NetPkg pkg;
	for (size_t off = 0; off < evs.size(); off += kBatchMax) {
		size_t cnt = std::min(kBatchMax, evs.size() - off);
		pkg.set_entity_update_batch(evs, off, cnt);
		broadcast(pkg);
	}
}

/**
 * Send packet to all peers except \a exclude.
 */
void Server::broadcast(NetPkg &pkg, const Peer &exclude)
{
	std::vector<uint8_t> v;
	pkg.write(v);

	std::vector<SOCKET> ext_socks;
	for (const auto &kv : peers) {
		const Peer &p = kv.first;
		if (p.sock == exclude.sock)
			continue;
		if (is_external(p.sock))
			ext_socks.push_back(p.sock);
		else
			s.send(p, v.data(), (int)v.size());
	}
	if (!ext_socks.empty()) {
		std::lock_guard<std::mutex> lk(m_ext);
		if (ext_send) {
			for (SOCKET es : ext_socks)
				ext_send(es, v.data(), v.size());
		}
	}
}

void Server::send(const Peer &p, NetPkg &pkg) {
	std::vector<uint8_t> v;
	pkg.write(v);
	if (is_external(p.sock)) {
		std::lock_guard<std::mutex> lk(m_ext);
		if (ext_send)
			ext_send(p.sock, v.data(), v.size());
	} else {
		s.send(p, v.data(), (int)v.size());
	}
}

bool Server::chk_protocol(const Peer &p, std::deque<uint8_t> &out, NetPkg &in) {
	uint16_t req = in.protocol_version();
	printf("%s: (%s,%s) requests protocol %u. answer protocol %u\n", __func__, p.host.c_str(), p.server.c_str(), req, protocol);

	NetPkg pkg;
	pkg.set_protocol(protocol);
	pkg.write(out);

	return true;
}

void Server::change_username(const Peer &p, std::deque<uint8_t> &out, const std::string &name) {
	auto it = peers.find(p);
	assert(it != peers.end());

	NetPkg pkg;
	ClientInfo &ci = it->second;
	pkg.set_username(ci.username = name);
	pkg.write(out);

	pkg.set_ref_username(ci.ref, name);
	broadcast(pkg, p);
}

bool Server::chk_username(const Peer &p, std::deque<uint8_t> &out, const std::string &name) {
	std::lock_guard<std::mutex> lk(m_peers);

	auto it = peers.find(p);
	if (it == peers.end())
		return false;

	std::string old(it->second.username);

	// disallow name change while game is running
	if (m_running) {
		NetPkg pkg;
		pkg.set_username(old);
		pkg.write(out);

		return true;
	}

	printf("%s: (%s,%s) wants to change username from \"%s\" to \"%s\"\n", __func__, p.host.c_str(), p.server.c_str(), old.c_str(), name.c_str());

	// allow anything when it's unique and doesn't contain `:'. we use : ourselves when generating names
	if (name.empty() || contains(name, ':')) {
		// : found or empty. ignore and send back old name
		NetPkg pkg;
		pkg.set_username(old);
		pkg.write(out);

		return true;
	}

	// check if name is unique
	for (const auto &kv : peers) {
		const std::string &n = kv.second.username;

		// ignore our old name
		if (n == old)
			continue;

		if (n == name) {
			// duplicate found. add `:' and port name, which is guaranteed to be unique
			change_username(p, out, name + ":" + p.server);
			return true;
		}
	}

	// success, send username back to client
	change_username(p, out, name);
	return true;
}

bool Server::set_scn_vars(const Peer &p, ScenarioSettings &scn) {
	if (!p.is_host) {
		fprintf(stderr, "non-host client %s:%s attempted set_scn_vars: ignoring\n", p.host.c_str(), p.server.c_str());
		return true;
	}
	if (m_running) {
		fprintf(stderr, "ignoring set_scn_vars while game is running\n");
		return true;
	}

	NetPkg pkg;
	w.load_scn(scn);
	pkg.set_scn_vars(w.scn);
	broadcast(pkg);

	{
		std::lock_guard<std::mutex> lk(m_peers);
		unready_all_locked();
	}

	return true;
}

bool Server::process_packet(ServerSocket &s, const Peer &p, std::deque<uint8_t> &in, std::deque<uint8_t> &out, int processed) {
	NetPkg pkg(in);
	return process(p, pkg, out);
}

int Server::mainloop(uint16_t port, uint16_t protocol, bool testing) {
	this->port = port;
	this->protocol = protocol;

	if (!testing) {
		civs = old_lang.civs;
		old_lang.collect_civs(civnames);
	}

	return s.mainloop(port, 10, *this);
}

void Server::started() {
	set_active(true);
}

void Server::stop() {
	m_running = false;
	set_active(false);
}

void Server::close() {
	stop();
	s.close();
	if (world_thread.joinable() && world_thread.get_id() != std::this_thread::get_id())
		world_thread.join();
}

}
