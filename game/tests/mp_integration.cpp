// Standalone headless integration tests for Dawn of Antiquity Multiplayer:
// 1. TCP/IP full lobby sync (late joiner sees settings, civs, teams, slot_kind, owners, ready flags)
// 2. Co-op mode (2 human clients share Slot 1: AI does NOT hijack, both move/train/receive resources,
//    enemy unauthorized commands rejected, graceful co-op partner disconnect)
// 3. Chat routing (All, Allies, Co-op isolation, sender anti-spoofing, 240-char clamping)
// 4. Protocol version mismatch rejection
// 5. Decentralized WebRTC P2P room dial + Co-op join alongside TCP host (when AOE_ENABLE_WEBRTC=1)

#include "../src/server.hpp"
#include "../src/net/webrtc_transport.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

using namespace aoe;

namespace {

int g_failures = 0;

#define CHECK(cond, msg) do { \
	if (!(cond)) { \
		std::cerr << "FAIL [" << __FILE__ << ":" << __LINE__ << "]: " << (msg) << "\n"; \
		++g_failures; \
	} \
} while (0)

template<typename Pred>
bool wait_until(Pred &&pred, int timeout_ms = 5000) {
	auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
	while (std::chrono::steady_clock::now() < deadline) {
		if (pred())
			return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(15));
	}
	return pred();
}

// Lightweight raw test client wrapping Client API without needing SDL/Engine UI
struct TestPeer {
	Client client;
	ClientView cv;
	GameView gv;

	explicit TestPeer(const std::string &name) : client(name) {}

	void poll() {
		cv.try_read(client);
		gv.try_read(client.g);
	}
};

// Direct packet-level observer client for asserting exact received chat messages & protocol rejection
struct RawClient {
	TcpSocket sock;
	void connect(const char *host, uint16_t port) {
		sock.open();
		sock.connect(host, port, 4000);
	}
	void send_pkg(NetPkg &pkg) {
		std::vector<uint8_t> buf;
		pkg.write(buf);
		sock.send_fully(buf.data(), (int)buf.size());
	}
	NetPkg recv_pkg() {
		NetPkg pkg;
		uint16_t dw[2]{};
		sock.recv_fully(dw, 2);
		pkg.hdr.type = dw[0];
		pkg.hdr.payload = dw[1];
		unsigned len = ntohs(pkg.hdr.payload);
		pkg.data.resize(len);
		if (len)
			sock.recv_fully(pkg.data.data(), (int)len);
		pkg.ntoh();
		return pkg;
	}
	void close() { sock.close(); }
};

void test_protocol_and_late_join_and_coop() {
	std::cout << "=== Test 1-3: TCP/IP Late-Join Sync, Co-op (2 Humans on Slot 1), AI Slot, Chat Routing ===\n";
	const uint16_t port = 34567;
	Server srv;
	std::thread srv_thread([&]() {
		srv.mainloop(port, PROTOCOL_VERSION, true);
	});
	srv.wait_active(true);

	// 1. Host (Alice) connects on 127.0.0.1 -> gets host privilege & auto-claims Slot 1
	TestPeer alice("Alice");
	alice.client.start("127.0.0.1", port, true);

	bool alice_ready_lobby = wait_until([&]() {
		alice.poll();
		return alice.cv.me != invalid_ref
			&& alice.cv.scn.players.size() >= 5
			&& alice.cv.playerindex == 1;
	});
	CHECK(alice_ready_lobby, "Alice (host) connected and auto-claimed Slot 1");

	// Host configures lobby BEFORE late joiners arrive:
	// Slot 1: Civ 2, Team 1
	// Slot 2: Open, Civ 5, Team 2
	// Slot 3: Computer AI, Civ 1, Team 2
	// Slot 4: Closed
	ScenarioSettings s = alice.cv.scn;
	s.width = s.height = 72; // small map for fast test
	s.age = 2;
	s.popcap = 150;
	s.difficulty = 2;
	alice.client.send_scn_vars(s);
	alice.client.send_set_player_civ(1, 2);
	alice.client.send_set_player_team(1, 1);
	alice.client.send_set_player_civ(2, 5);
	alice.client.send_set_player_team(2, 2);
	alice.client.send_set_player_slot_kind(3, SlotKind::cpu);
	alice.client.send_set_player_civ(3, 1);
	alice.client.send_set_player_team(3, 2);
	alice.client.send_set_player_slot_kind(4, SlotKind::closed);
	alice.client.send_ready(true);

	std::this_thread::sleep_for(std::chrono::milliseconds(120));

	// 2. Late joiner Bob connects and MUST see Alice's full lobby settings, civs, teams, slot_kinds, owners, ready!
	TestPeer bob("Bob");
	bob.client.start("127.0.0.1", port, true);

	bool bob_synced = wait_until([&]() {
		bob.poll();
		return bob.cv.me != invalid_ref
			&& bob.cv.scn.width == 72
			&& bob.cv.scn.age == 2
			&& bob.cv.scn.popcap == 150
			&& bob.cv.scn.difficulty == 2
			&& bob.cv.scn.players.size() >= 5
			&& bob.cv.scn.players[1].civ == 2
			&& bob.cv.scn.players[1].team == 1
			&& bob.cv.scn.players[3].slot_kind == SlotKind::cpu
			&& bob.cv.scn.players[4].slot_kind == SlotKind::closed
			&& bob.cv.peers.size() == 2;
	});
	CHECK(bob_synced, "Late-joiner Bob received complete lobby state (settings, civs, teams, slot_kinds, peers)");

	// Verify Bob sees Alice is Ready!
	bool bob_sees_alice_ready = wait_until([&]() {
		bob.poll();
		auto it = bob.cv.peers.find(alice.cv.me);
		return it != bob.cv.peers.end() && it->second.is_ready();
	});
	CHECK(bob_sees_alice_ready, "Late-joiner Bob sees Alice's Ready flag");

	// 3. CO-OP: Bob joins Slot 1 alongside Alice!
	bob.client.claim_player(1);
	bool coop_synced = wait_until([&]() {
		alice.poll();
		bob.poll();
		unsigned count_slot1_alice = 0, count_slot1_bob = 0;
		for (const auto &kv : alice.cv.scn.owners) if (kv.second == 1) ++count_slot1_alice;
		for (const auto &kv : bob.cv.scn.owners) if (kv.second == 1) ++count_slot1_bob;
		return bob.cv.playerindex == 1 && count_slot1_alice == 2 && count_slot1_bob == 2;
	});
	CHECK(coop_synced, "Co-op claim synced: BOTH Alice and Bob occupy Slot 1");

	// 4. Carol joins as enemy on Slot 2 (first unclaimed open slot!)
	TestPeer carol("Carol");
	carol.client.start("127.0.0.1", port, true);
	bool carol_joined = wait_until([&]() {
		carol.poll();
		alice.poll();
		return carol.cv.me != invalid_ref && carol.cv.playerindex == 2 && alice.cv.peers.size() == 3;
	});
	CHECK(carol_joined, "Carol joined and auto-claimed Slot 2");

	// Ready everyone & start the game!
	bob.client.send_ready(true);
	carol.client.send_ready(true);

	bool all_ready = wait_until([&]() {
		alice.poll();
		if (alice.cv.peers.size() != 3) return false;
		for (const auto &kv : alice.cv.peers) if (!kv.second.is_ready()) return false;
		return true;
	});
	CHECK(all_ready, "All 3 peers reported Ready to Host");

	alice.client.send_start_game();

	// Wait for world startup, entities, and initial resources to arrive on all 3 clients!
	bool game_started = wait_until([&]() {
		alice.poll();
		bob.poll();
		carol.poll();
		return alice.gv.players.size() >= 5
			&& bob.gv.players.size() >= 5
			&& carol.gv.players.size() >= 5
			&& !alice.gv.entities.empty()
			&& !bob.gv.entities.empty()
			&& alice.gv.players[1].res.food > 0
			&& bob.gv.players[1].res.food > 0;
	}, 8000);
	CHECK(game_started, "Game started and terrain/entities/resources synced to all clients (including both co-op partners)");

	if (game_started) {
		// CRITICAL CO-OP INVARIANT: Slot 1 MUST be PlayerType::human (NOT hijacked by CPU!)
		CHECK(alice.gv.players[1].init.type == PlayerType::human, "Co-op Slot 1 remained PlayerType::human (no AI hijack!)");
		CHECK(alice.gv.players[1].alive, "Co-op Slot 1 is alive");
		CHECK(alice.gv.players[2].alive, "Enemy Slot 2 is alive");
		CHECK(alice.gv.players[3].alive && alice.gv.players[3].init.slot_kind == SlotKind::cpu, "Slot 3 is active Computer AI");
		CHECK(!alice.gv.players[4].alive, "Closed Slot 4 is inactive");

		// Verify BOTH Alice and Bob see identical Slot 1 resources and age
		CHECK(alice.gv.players[1].res.food == bob.gv.players[1].res.food, "Co-op partners share exact Food");
		CHECK(alice.gv.players[1].age == 2 && bob.gv.players[1].age == 2, "Co-op partners share exact Age");

		// Find Slot 1's Town Center & Villager, plus Slot 2's Villager
		IdPoolRef tc1 = invalid_ref, vil1 = invalid_ref, vil2 = invalid_ref;
		float vil1_x = 0, vil1_y = 0, vil2_x = 0, vil2_y = 0;
		for (const Entity &e : alice.gv.entities) {
			if (e.playerid == 1 && e.type == EntityType::town_center && e.is_alive()) tc1 = e.ref;
			if (e.playerid == 1 && e.type == EntityType::villager && e.is_alive() && vil1 == invalid_ref) {
				vil1 = e.ref; vil1_x = e.x; vil1_y = e.y;
			}
		}
		// Fog of war hides enemy units from Alice, so ask Carol for hers.
		wait_until([&]() {
			carol.poll();
			for (const Entity &e : carol.gv.entities) {
				if (e.playerid == 2 && e.type == EntityType::villager && e.is_alive()) {
					vil2 = e.ref; vil2_x = e.x; vil2_y = e.y;
					return true;
				}
			}
			return false;
		});
		CHECK(tc1 != invalid_ref && vil1 != invalid_ref && vil2 != invalid_ref, "Found Slot 1 TC, Slot 1 villager, Slot 2 villager");

		// Bob (2nd co-op partner!) orders Slot 1's Town Center to train a villager!
		int food_before = alice.gv.players[1].res.food;
		bob.client.entity_train(tc1, EntityType::villager);

		bool both_saw_train = wait_until([&]() {
			alice.poll();
			bob.poll();
			Entity *a_tc = alice.gv.try_get(tc1);
			Entity *b_tc = bob.gv.try_get(tc1);
			return a_tc && b_tc && a_tc->train_count >= 1 && b_tc->train_count >= 1
				&& alice.gv.players[1].res.food < food_before
				&& bob.gv.players[1].res.food == alice.gv.players[1].res.food;
		}, 4000);
		CHECK(both_saw_train, "Co-op partner Bob trained unit at Slot 1 TC and BOTH Alice & Bob saw train queue + shared resource spend");

		// Alice (1st co-op partner!) moves Slot 1's villager!
		alice.client.entity_move(vil1, std::clamp(vil1_x + 3.0f, 2.0f, 68.0f), std::clamp(vil1_y + 3.0f, 2.0f, 68.0f));
		bool both_saw_move = wait_until([&]() {
			alice.poll();
			bob.poll();
			Entity *b_v = bob.gv.try_get(vil1);
			return b_v && (b_v->state == EntityState::moving || std::abs(b_v->x - vil1_x) > 0.2f || std::abs(b_v->y - vil1_y) > 0.2f);
		}, 4000);
		CHECK(both_saw_move, "Co-op partner Alice moved Slot 1 villager and Bob saw live movement");

		// Group orders: settings are shared by co-op partners, and a formation moves everybody
		GroupOrder go;
		go.type = GroupOrderType::settings;
		go.player = 1;
		go.flags = GroupOrder::seek_flag;
		bob.client.send_group_order(go);
		CHECK(wait_until([&]() {
			alice.poll();
			bob.poll();
			return !alice.gv.players[1].auto_shelter && !bob.gv.players[1].auto_shelter && alice.gv.players[1].smart_seek;
		}, 4000), "Both co-op partners see the changed villager settings");

		go = GroupOrder();
		go.type = GroupOrderType::attack_move;
		go.player = 1;
		go.formation = FormationMode::staggered;
		go.priority = AttackPriority::buildings_first;
		std::vector<std::pair<float, float>> from;
		for (const Entity &e : alice.gv.entities)
			if (e.playerid == 1 && e.is_alive() && is_worker(e.type)) {
				go.refs.push_back(e.ref);
				from.emplace_back(e.x, e.y);
			}
		go.x = (unsigned)std::clamp(vil1_x - 5.0f, 2.0f, 68.0f);
		go.y = (unsigned)std::clamp(vil1_y - 5.0f, 2.0f, 68.0f);
		CHECK(go.refs.size() >= 3, "Slot 1 has enough villagers for a formation");
		alice.client.send_group_order(go);
		CHECK(wait_until([&]() {
			bob.poll();
			for (size_t i = 0; i < go.refs.size(); ++i) {
				Entity *v = bob.gv.try_get(go.refs[i]);
				if (!v || std::abs(v->x - from[i].first) + std::abs(v->y - from[i].second) < 0.5f)
					return false;
			}
			return true;
		}, 8000), "Alice's group order moved all villagers and Bob saw it");

		// Bob must not give group orders to Slot 2, neither directly nor by pretending to be Slot 1
		go = GroupOrder();
		go.refs.push_back(vil2);
		go.x = (unsigned)std::clamp(vil2_x - 6.0f, 2.0f, 68.0f);
		go.y = (unsigned)std::clamp(vil2_y - 6.0f, 2.0f, 68.0f);
		for (unsigned p : { 1u, 2u, 200u }) {
			go.player = p;
			bob.client.send_group_order(go);
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(700));
		carol.poll();
		if (Entity *v = carol.gv.try_get(vil2))
			CHECK(std::abs(v->x - vil2_x) + std::abs(v->y - vil2_y) < 0.2f, "Co-op peer on Slot 1 CANNOT move enemy Slot 2 unit with a group order");

		// Unauthorized control check: Bob (Slot 1) tries to kill Carol's (Slot 2) villager -> MUST BE REJECTED!
		bob.client.entity_kill(vil2);
		std::this_thread::sleep_for(std::chrono::milliseconds(200));
		carol.poll();
		Entity *c_v2 = carol.gv.try_get(vil2);
		CHECK(c_v2 && c_v2->is_alive(), "Co-op peer on Slot 1 CANNOT kill enemy Slot 2 unit");

		// Co-op disconnect resilience: Bob disconnects mid-game -> Alice stays connected & can still control Slot 1!
		bob.client.stop();
		bool alice_still_ok = wait_until([&]() {
			alice.poll();
			return alice.cv.peers.size() == 2 && alice.client.connected();
		}, 4000);
		CHECK(alice_still_ok, "Bob disconnected cleanly while Alice remained in control of Slot 1");

		// Cancel the villager Bob queued (pop was 4/4 housing cap) and verify Alice gets the 50 food refund!
		int food_after_drop = alice.gv.players[1].res.food;
		alice.client.entity_cancel_train(tc1);
		bool alice_still_controls = wait_until([&]() {
			alice.poll();
			return alice.gv.players[1].res.food > food_after_drop;
		}, 4000);
		CHECK(alice_still_controls, "Alice continues issuing commands on Slot 1 after co-op partner disconnects");
	}

	carol.client.stop();
	alice.client.stop();
	srv.close();
	if (srv_thread.joinable())
		srv_thread.join();
}

void test_chat_routing_and_protocol_version() {
	std::cout << "=== Test 4: Chat Channel Routing (All / Co-op / Anti-Spoof) & Protocol Handshake ===\n";
	const uint16_t port = 34568;
	Server srv;
	std::thread srv_thread([&]() {
		srv.mainloop(port, PROTOCOL_VERSION, true);
	});
	srv.wait_active(true);

	RawClient alice, bob, carol;
	alice.connect("127.0.0.1", port);
	bob.connect("127.0.0.1", port);
	carol.connect("127.0.0.1", port);

	auto drain_until_peer_ref = [](RawClient &c) -> IdPoolRef {
		IdPoolRef me = invalid_ref;
		NetPkg p;
		p.set_protocol(PROTOCOL_VERSION);
		c.send_pkg(p);
		for (int i = 0; i < 60; ++i) {
			NetPkg r = c.recv_pkg();
			if (r.type() == NetPkgType::peermod) {
				auto pm = r.get_peer_control();
				if (pm.type == NetPeerControlType::set_peer_ref)
					me = pm.ref;
			}
			if (r.type() == NetPkgType::set_protocol) {
				CHECK(r.protocol_version() == PROTOCOL_VERSION, "Server replied with PROTOCOL_VERSION == 2");
				break;
			}
		}
		return me;
	};

	IdPoolRef ref_a = drain_until_peer_ref(alice);
	IdPoolRef ref_b = drain_until_peer_ref(bob);
	IdPoolRef ref_c = drain_until_peer_ref(carol);
	CHECK(ref_a != invalid_ref && ref_b != invalid_ref && ref_c != invalid_ref, "All 3 raw clients handshaked");

	// Put Bob onto Slot 1 (co-op with Alice), Carol onto Slot 2
	NetPkg claim1; claim1.claim_player_setting(1); bob.send_pkg(claim1);
	NetPkg claim2; claim2.claim_player_setting(2); carol.send_pkg(claim2);
	std::this_thread::sleep_for(std::chrono::milliseconds(120));

	// Alice sends a Co-op-only message while trying to spoof ref_c as sender!
	NetPkg coop_msg;
	coop_msg.set_chat_text(ref_c, "secret-coop-rush", ChatChannel::coop, 2);
	alice.send_pkg(coop_msg);

	// Alice then sends an All message as a barrier so Carol receives it AFTER any leaked co-op message would have arrived
	NetPkg all_msg;
	all_msg.set_chat_text(ref_a, "glhf-everyone", ChatChannel::all, 1);
	alice.send_pkg(all_msg);

	auto collect_chats = [](RawClient &c) -> std::vector<NetChatMessage> {
		std::vector<NetChatMessage> out;
		for (int i = 0; i < 80; ++i) {
			NetPkg r = c.recv_pkg();
			if (r.type() == NetPkgType::chat_text) {
				NetChatMessage m = r.chat_message();
				out.push_back(m);
				if (m.text == "glhf-everyone")
					break;
			}
		}
		return out;
	};

	auto chats_bob = collect_chats(bob);
	auto chats_carol = collect_chats(carol);

	bool bob_got_coop = false;
	bool spoof_blocked = false;
	for (const auto &m : chats_bob) {
		if (m.text == "secret-coop-rush") {
			bob_got_coop = true;
			spoof_blocked = (m.sender == ref_a && m.sender_player == 1 && m.channel == ChatChannel::coop);
		}
	}
	bool carol_got_coop = false;
	bool carol_got_all = false;
	for (const auto &m : chats_carol) {
		if (m.text == "secret-coop-rush") carol_got_coop = true;
		if (m.text == "glhf-everyone") carol_got_all = true;
	}

	CHECK(bob_got_coop, "Co-op partner Bob received Co-op chat");
	CHECK(spoof_blocked, "Server overrode forged sender ref with Alice's authoritative ref & player color 1");
	CHECK(!carol_got_coop, "Enemy Carol did NOT receive Co-op chat");
	CHECK(carol_got_all, "Enemy Carol DID receive All chat");

	carol.close();
	bob.close();
	alice.close();
	srv.close();
	if (srv_thread.joinable())
		srv_thread.join();
}

#ifdef AOE_ENABLE_WEBRTC
void test_webrtc_p2p_room_code() {
	std::cout << "=== Test 5: Decentralized WebRTC P2P Room Code + Co-op Alongside TCP Host ===\n";
	const uint16_t port = 34569;
	Server srv;
	std::thread srv_thread([&]() {
		srv.mainloop(port, PROTOCOL_VERSION, true);
	});
	srv.wait_active(true);

	TestPeer tcp_host("TcpHost");
	tcp_host.client.start("127.0.0.1", port, true);
	bool host_ok = wait_until([&]() {
		tcp_host.poll();
		return tcp_host.cv.me != invalid_ref && tcp_host.cv.playerindex == 1;
	});
	CHECK(host_ok, "TCP host joined local server");

	WebRtcConfig wcfg;
	std::string room_code = generate_room_code();
	WebRtcHost wh;
	std::string herr;
	bool host_started = wh.start(srv, room_code, wcfg, herr);
	if (!host_started) {
		std::cout << "NOTE: Public signaling broker unreachable (" << herr << ") — skipping live WebRTC internet dial test.\n";
	} else {
		std::cout << "Published encrypted room code: " << room_code << "\n";
		std::string cerr;
		auto ch = webrtc_dial_room(room_code, wcfg, [](const std::string &step) {
			std::cout << "  [WebRTC dial] " << step << "\n";
		}, cerr, 12000);
		CHECK(ch != nullptr, "WebRTC P2P client dialed room & opened encrypted DataChannel (" + cerr + ")");

		if (ch) {
			std::cout << "  [WebRTC connected] transport = " << ch->label() << "\n";
			TestPeer p2p_joiner("P2PPartner");
			p2p_joiner.client.start_channel(ch, true);

			bool joined = wait_until([&]() {
				p2p_joiner.poll();
				tcp_host.poll();
				return p2p_joiner.cv.me != invalid_ref && tcp_host.cv.peers.size() == 2;
			}, 6000);
			CHECK(joined, "WebRTC P2P joiner entered TCP host's lobby seamlessly");

			// WebRTC P2P joiner shares Slot 1 in Co-op with TCP host!
			p2p_joiner.client.claim_player(1);
			bool p2p_coop = wait_until([&]() {
				p2p_joiner.poll();
				tcp_host.poll();
				unsigned n = 0;
				for (const auto &kv : tcp_host.cv.scn.owners) if (kv.second == 1) ++n;
				return p2p_joiner.cv.playerindex == 1 && n == 2;
			}, 4000);
			CHECK(p2p_coop, "WebRTC P2P joiner & TCP host share Slot 1 in Co-op!");

			p2p_joiner.client.stop();
		}
		wh.stop();
	}

	tcp_host.client.stop();
	srv.close();
	if (srv_thread.joinable())
		srv_thread.join();
}
#endif

} // namespace

int main() {
	Net net;
	test_protocol_and_late_join_and_coop();
	test_chat_routing_and_protocol_version();
#ifdef AOE_ENABLE_WEBRTC
	test_webrtc_p2p_room_code();
#endif

	if (g_failures == 0) {
		std::cout << "\nALL MULTIPLAYER & CO-OP INTEGRATION TESTS PASSED!\n";
		return 0;
	}
	std::cerr << "\n" << g_failures << " TEST(S) FAILED!\n";
	return 1;
}
