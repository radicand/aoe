#include "../server.hpp"

#include "../engine.hpp"
#include "../debug.hpp"

namespace aoe {

IClient::IClient()
	: m(), me(invalid_ref), scn(), modflags(-1), playerindex(0), team_me(0)
	, victory(false), gameover(false), m_connected(false), g() {}

LocalClient::LocalClient()
	: IClient(), IServer(), w() {}

LocalClient::~LocalClient() {
	// the game may still be in the middle of a tick
	m_connected = false;
	if (loop_done.valid())
		loop_done.wait();
}

bool LocalClient::save(SaveData &data) {
	if (w.over())
		return false;

	SaveIO world, hist;
	w.serialize(world);
	g.serialize_history(hist);
	data.world = world.data();
	data.history = hist.data();
	return true;
}

void LocalClient::load(const SaveData &data) {
	SaveIO world(data.world);
	w.serialize(world);

	// make sure it's good before the current match is replaced
	SaveIO hist(data.history);
	Game().serialize_history(hist);
	history = data.history;
}

void LocalClient::close() {
	set_active(false);
	stop();
}

void LocalClient::set_scn_vars(const ScenarioSettings &scn) {
	lock lk(m);

	this->scn.fixed_start = scn.fixed_start;
	this->scn.explored = scn.explored;
	this->scn.all_technologies = scn.all_technologies;
	this->scn.cheating = scn.cheating;
	this->scn.square = scn.square;
	this->scn.wrap = scn.wrap;
	this->scn.restricted = scn.restricted;

	this->scn.width = scn.width;
	this->scn.height = scn.height;
	this->scn.popcap = scn.popcap;
	this->scn.age = scn.age;
	this->scn.seed = scn.seed;
	this->scn.villagers = scn.villagers;
	this->scn.type = scn.type;
	this->scn.difficulty = scn.difficulty;

	this->scn.res = scn.res;
	this->modflags |= (unsigned)ClientModFlags::scn;

	g.resize(scn);
}

void LocalClient::broadcast_entity_updates(const std::vector<EntityView> &evs) {
	g.entities_update_batch(evs);
}

void LocalClient::broadcast(NetPkg &pkg, bool include_host) {
	switch (pkg.type()) {
	case NetPkgType::start_game:
		if (pkg.get_start_type() == NetStartGameType::now)
		{
			g.set_players(w.scn.players.empty() ? sp_scn.players : w.scn.players);
			if (!history.empty()) {
				SaveIO io(std::move(history));
				history.clear();
				g.serialize_history(io);
			}
			playerindex = first_player_idx;
			g.set_local_player(playerindex);
			EngineView ev;
			ev.goto_menu(MenuState::singleplayer_game);
		}
		break;
	case NetPkgType::set_scn_vars:
		set_scn_vars(pkg.get_scn_vars());
		break;
	case NetPkgType::terrainmod: {
		NetTerrainMod tm = pkg.get_terrain_mod();
		g.terrain_set(tm.tiles, tm.hmap, tm.x, tm.y, tm.w, tm.h);
		break;
	}
	case NetPkgType::entity_mod: {
		NetEntityMod em = pkg.get_entity_mod();
		switch (em.type) {
		case NetEntityControlType::add:
			g.entity_add(std::get<EntityView>(em.data));
			break;
		case NetEntityControlType::spawn:
			g.entity_spawn(std::get<EntityView>(em.data));
			break;
		case NetEntityControlType::update:
			g.entity_update(std::get<EntityView>(em.data));
			break;
		case NetEntityControlType::update_batch:
			g.entities_update_batch(std::get<std::vector<EntityView>>(em.data));
			break;
		case NetEntityControlType::kill:
			g.entity_kill(std::get<IdPoolRef>(em.data));
			break;
		default:
			break;
		}
		break;
	}
	case NetPkgType::gameticks:
		g.tick(pkg.get_gameticks());
		break;
	case NetPkgType::gamespeed_control: {
		NetGamespeedControl ctl = pkg.get_gamespeed();
		const bool changed = ctl.speed != shown_speed;
		if (ctl.type == NetGamespeedType::increase || ctl.type == NetGamespeedType::decrease) {
			shown_speed = ctl.speed;
			if (!changed)
				break; // already at the limit, or the announcement when the game starts
		}
		char buf[64];
		if (ctl.type == NetGamespeedType::pause)
			snprintf(buf, sizeof buf, "Game paused");
		else if (ctl.type == NetGamespeedType::toggle_pause)
			snprintf(buf, sizeof buf, "Game resumed");
		else
			snprintf(buf, sizeof buf, "Game speed set to %.2fx", ctl.speed * World::gamespeed_step);
		lock lk(m_eng);
		if (eng)
			eng->add_chat_entry("", buf, ChatChannel::system, 0);
		break;
	}
	case NetPkgType::resmod:
		{
			PlayerView status = pkg.get_player_status();
			g.set_player_status(status.index, status);
		}
		break;
	case NetPkgType::particle_mod:
		g.particle_spawn(pkg.get_particle());
		break;
	case NetPkgType::playermod: {
		NetPlayerControl ctl = pkg.get_player_control();
		switch (ctl.type) {
		case NetPlayerControlType::died: {
			unsigned pos = std::get<uint16_t>(ctl.data);
			g.player_died(pos);
			if (pos == playerindex) {
				bool first_end = false;
				{
					std::lock_guard<std::mutex> lk(m);
					if (!gameover) {
						victory = false;
						gameover = true;
						first_end = true;
					}
				}
				if (first_end) {
					EngineView ev;
					ev.play_sfx(SfxId::gameover_defeat);
				}
			}
			break;
		}
		case NetPlayerControlType::set_score: {
			auto p = std::get<NetPlayerScore>(ctl.data);
			g.set_player_score(p.playerid, p);
			break;
		}
		default:
			break;
		}
		break;
	}
	case NetPkgType::gameover: {
		bool first_end = false;
		bool won = false;
		{
			std::lock_guard<std::mutex> lk(m);
			g.gameover(pkg.get_gameover());
			auto maybe_pv = g.try_pv(playerindex);
			if (maybe_pv.has_value())
				victory = maybe_pv.value().init.team == g.winning_team();
			else
				victory = false;
			first_end = !gameover;
			won = victory;
			gameover = true;
		}
		if (first_end) {
			EngineView ev;
			if (won)
				ev.play_sfx(SfxId::gameover_victory);
			else
				ev.play_sfx(SfxId::gameover_defeat);
		}
		break;
	}
	default:
		break;
	}
}

void LocalClient::stop() {
	lock lk(m);
	m_connected = false;
}

void LocalClient::event_loop(const ScenarioSettings &scn, UI_TaskInfo &info) {
	ZoneScoped;
	std::promise<void> done; // ready when this function returns
	loop_done = done.get_future().share();
	m_connected = true;

	playerindex = first_player_idx;
	if (!w.is_restored()) {
		w.load_sp_players();
		w.load_scn(scn);
	}
	w.eventloop(*this, &info);
}

void LocalClient::claim_player(unsigned idx) {}
void LocalClient::cam_move(float x, float y, float w, float h) {}

void LocalClient::send_gamespeed_control(NetGamespeedType type) {
	unsigned speed = w.logic_gamespeed.load();
	if (type == NetGamespeedType::increase)
		++speed;
	else if (type == NetGamespeedType::decrease && speed > 0)
		--speed;
	w.add_event(invalid_ref, WorldEventType::gamespeed_control, NetGamespeedControl(type, (uint8_t)speed));
}

unsigned LocalClient::gamespeed_steps() const noexcept {
	return w.running.load() ? w.logic_gamespeed.load() : 0;
}

void LocalClient::send_chat_text(const std::string &s, ChatChannel ch) {
	w.add_event(invalid_ref, WorldEventType::chat, EventChat(playerindex, s));
	if (eng)
		eng->add_chat_entry("You", s, ch, (uint8_t)playerindex);
}

void LocalClient::send_start_game() {}
void LocalClient::send_ready(bool) {}
void LocalClient::send_players_resize(unsigned n) {}
void LocalClient::send_set_player_name(unsigned idx, const std::string &s) {}
void LocalClient::send_set_player_civ(unsigned idx, unsigned civ) {}
void LocalClient::send_set_player_team(unsigned idx, unsigned team) {}
void LocalClient::send_set_player_slot_kind(unsigned idx, SlotKind kind) {}
void LocalClient::send_kick_peer(IdPoolRef ref) {}
void LocalClient::send_scn_vars(const ScenarioSettings &scn) {}
void LocalClient::send_username(const std::string &s) {}

void LocalClient::entity_move(IdPoolRef ref, float x, float y) {
	w.add_event(invalid_ref, WorldEventType::entity_task, EntityTask(ref, (uint32_t)x, (uint32_t)y));
}

void LocalClient::entity_infer(IdPoolRef r1, IdPoolRef r2) {
	w.add_event(invalid_ref, WorldEventType::entity_task, EntityTask(EntityTaskType::infer, r1, r2));
}

void LocalClient::send_group_order(const GroupOrder &o) {
	w.add_event(invalid_ref, WorldEventType::group_order, o);
}

void LocalClient::entity_train(IdPoolRef ref, EntityType type) {
	w.add_event(invalid_ref, WorldEventType::entity_task, EntityTask(ref, type));
}

void LocalClient::entity_cancel_train(IdPoolRef ref, unsigned slot) {
	w.add_event(invalid_ref, WorldEventType::entity_task, EntityTask::cancel_train_task(ref, slot));
}

void LocalClient::entity_rally(IdPoolRef ref, bool set, unsigned x, unsigned y) {
	w.add_event(invalid_ref, WorldEventType::entity_task, EntityTask::rally_task(ref, set, x, y));
}

void LocalClient::entity_place(IdPoolRef ref, EntityType type, unsigned x, unsigned y) {
	w.add_event(invalid_ref, WorldEventType::entity_task, EntityTask(ref, type, x, y));
}

void LocalClient::entity_research(IdPoolRef ref, unsigned tech) {
	w.add_event(invalid_ref, WorldEventType::entity_task, EntityTask::research_task(ref, tech));
}

void LocalClient::sandbox_seed(unsigned player, const Resources &res) {
	w.add_event(invalid_ref, WorldEventType::sandbox, EventSandbox(SandboxKind::seed, player, res, false));
}

void LocalClient::sandbox_cheats(bool on) {
	w.add_event(invalid_ref, WorldEventType::sandbox, EventSandbox(SandboxKind::cheats, 0, Resources(), on));
}

void LocalClient::sandbox(const EventSandbox &box) {
	w.add_event(invalid_ref, WorldEventType::sandbox, box);
}

void LocalClient::sandbox_hurt(unsigned player) {
	w.add_event(invalid_ref, WorldEventType::sandbox, EventSandbox(SandboxKind::hurt, player, Resources(), false));
}

void LocalClient::entity_kill(IdPoolRef ref) {
	w.add_event(invalid_ref, WorldEventType::entity_kill, ref);
}

Client::Client(const std::string &username)
	: IClient()
	, s(), channel(), host(), port(0), starting(false), recv_thread(), ping_thread(), peers()
	, sendbuf(), initial_username(username), gamespeed(0) {}

void Client::pingloop() {
	while (m_connected.load()) {
		for (int i = 0; i < 20 && m_connected.load(); ++i)
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
		if (!m_connected.load())
			break;
		try {
			uint32_t seq = ++ping_seq;
			{
				std::lock_guard<std::mutex> lk(m_ping);
				last_ping_seq = seq;
				last_ping_sent = std::chrono::steady_clock::now();
			}
			NetPkg pkg;
			pkg.set_ping(seq, false, my_ping_ms.load(std::memory_order_relaxed));
			send(pkg);
		} catch (...) {
			break;
		}
	}
}

void Client::handle_ping(const NetPing &p) {
	if (!p.is_reply)
		return;
	std::lock_guard<std::mutex> lk(m_ping);
	if (p.seq == last_ping_seq) {
		auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::steady_clock::now() - last_ping_sent).count();
		uint16_t rtt = (uint16_t)std::clamp<long long>(elapsed, 0, 9999);
		my_ping_ms.store(rtt, std::memory_order_relaxed);
		std::lock_guard<std::mutex> lk2(m);
		auto it = peers.find(me);
		if (it != peers.end())
			it->second.ping_ms = rtt;
	}
}

void Client::mainloop() {
	bool version_mismatch = false;
	std::string disconnect_reason = "Game session ended";

	try {
		send_protocol(PROTOCOL_VERSION);
		starting = false;

		while (m_connected) {
			NetPkg pkg = recv();

			switch (pkg.type()) {
				case NetPkgType::set_protocol: {
					uint16_t srv_prot = pkg.protocol_version();
					LOGF("prot=%u\n", srv_prot);
					if (srv_prot != PROTOCOL_VERSION) {
						version_mismatch = true;
						disconnect_reason = "Protocol version mismatch (server v" + std::to_string(srv_prot) + ", client v" + std::to_string(PROTOCOL_VERSION) + ")";
						m_connected = false;
						break;
					}
					send_username(initial_username);
					break;
				}
				case NetPkgType::chat_text: {
					NetChatMessage msg = pkg.chat_message();
					add_chat_message(msg);
					break;
				}
				case NetPkgType::start_game: {
					switch (pkg.get_start_type()) {
					case NetStartGameType::now:
						start_game();
						break;
					case NetStartGameType::announce:
						starting = true;
						{
							NetChatMessage m_sys;
							m_sys.sender = invalid_ref;
							m_sys.channel = ChatChannel::system;
							m_sys.text = "Starting game — generating world...";
							add_chat_message(m_sys);
						}
						break;
					}
					break;
				}
				case NetPkgType::gameover: {
					bool won = false;
					{
						std::lock_guard<std::mutex> lk(m);
						g.gameover(pkg.get_gameover());

						auto maybe_pv = g.try_pv(playerindex);
						if (maybe_pv.has_value()) {
							unsigned me_team = maybe_pv.value().init.team;
							victory = me_team == g.winning_team();
						} else {
							LOGF("%s: unable to determine winning team: playerindex=%u\n", __func__, playerindex);
							victory = false;
						}
						won = victory;
						gameover = true;
					}

					EngineView ev;
					if (won)
						ev.play_sfx(SfxId::gameover_victory);
					else
						ev.play_sfx(SfxId::gameover_defeat);
					break;
				}
				case NetPkgType::set_scn_vars:
					set_scn_vars(pkg.get_scn_vars());
					break;
				case NetPkgType::set_username:
					set_username(pkg.username());
					break;
				case NetPkgType::playermod:
					playermod(pkg.get_player_control());
					break;
				case NetPkgType::peermod:
					peermod(pkg.get_peer_control());
					break;
				case NetPkgType::terrainmod:
					terrainmod(pkg.get_terrain_mod());
					break;
				case NetPkgType::entity_mod:
					entitymod(pkg.get_entity_mod());
					break;
				case NetPkgType::gameticks:
					gameticks(pkg.get_gameticks());
					break;
				case NetPkgType::gamespeed_control:
					gamespeed_control(pkg.get_gamespeed());
					break;
				case NetPkgType::particle_mod:
					particlemod(pkg);
					break;
				case NetPkgType::resmod:
					resource_ctl(pkg);
					break;
				case NetPkgType::ping:
					handle_ping(pkg.get_ping());
					break;
				default:
					LOGF("%s: unknown type %u\n", __func__, (unsigned)pkg.type());
					break;
			}
		}
	} catch (const std::exception &e) {
		if (m_connected) {
			LOGF(stderr, "%s: client stopped: %s\n", __func__, e.what());
			disconnect_reason = "Disconnected from host";
		}
	}

	bool was_connected = m_connected.exchange(false);
	std::lock_guard<std::mutex> lk(m_eng);
	if (eng) {
		eng->trigger_multiplayer_stop();
		if (version_mismatch || (was_connected && !eng->is_hosting()))
			eng->push_error(disconnect_reason);
	}
}

void Client::gameticks(unsigned n) {
	ZoneScoped;
	g.set_local_player(playerindex);
	g.tick(n);
}

void Client::gamespeed_control(const NetGamespeedControl &ctl) {
	ZoneScoped;

	uint8_t old_speed = this->gamespeed, new_speed = ctl.speed;
	this->gamespeed = new_speed;

	bool new_running = new_speed != 0;
	g.running = new_running;

	if (old_speed == new_speed)
		return;

	lock lk(m_eng);
	if (!eng)
		return;

	if (new_speed == 0) {
		eng->add_chat_entry("", "Game paused", ChatChannel::system, 0);
	} else if (old_speed == 0) {
		eng->add_chat_entry("", "Game resumed", ChatChannel::system, 0);
	} else {
		char buf[80];
		float speed = ctl.speed * World::gamespeed_step;
		snprintf(buf, sizeof buf, "Game speed set to %.2fx", speed);
		eng->add_chat_entry("", buf, ChatChannel::system, 0);
	}
}

void Client::send_players_resize(unsigned n) {
	NetPkg pkg;
	pkg.set_player_resize(n);
	send(pkg);
}

void Client::send_set_player_name(unsigned idx, const std::string &s) {
	NetPkg pkg;
	pkg.set_player_name((uint16_t)idx, s);
	send(pkg);
}

void Client::send_set_player_civ(unsigned idx, unsigned civ) {
	NetPkg pkg;
	pkg.set_player_civ((uint16_t)idx, (uint16_t)civ);
	send(pkg);
}

void Client::send_set_player_team(unsigned idx, unsigned team) {
	NetPkg pkg;
	pkg.set_player_team((uint16_t)idx, (uint16_t)team);
	send(pkg);
}

void Client::send_set_player_slot_kind(unsigned idx, SlotKind kind) {
	NetPkg pkg;
	pkg.set_player_slot_kind((uint16_t)idx, kind);
	send(pkg);
}

void Client::send_kick_peer(IdPoolRef ref) {
	NetPkg pkg;
	pkg.set_peer_kick(ref);
	send(pkg);
}

void Client::send_group_order(const GroupOrder &o) {
	NetPkg pkg;
	pkg.set_group_order(o);
	send(pkg);
}

void Client::entity_train(IdPoolRef src, EntityType type) {
	NetPkg pkg;
	pkg.entity_train(src, type);
	send(pkg);
}

void Client::entity_cancel_train(IdPoolRef src, unsigned slot) {
	NetPkg pkg;
	pkg.entity_cancel_train(src, slot);
	send(pkg);
}

void Client::entity_rally(IdPoolRef src, bool set, unsigned x, unsigned y) {
	NetPkg pkg;
	pkg.entity_rally(src, set, x, y);
	send(pkg);
}

void Client::entity_place(IdPoolRef src, EntityType type, unsigned x, unsigned y) {
	NetPkg pkg;
	pkg.entity_place(src, type, x, y);
	send(pkg);
}

void Client::entity_research(IdPoolRef src, unsigned tech) {
	NetPkg pkg;
	pkg.entity_research(src, tech);
	send(pkg);
}

void Client::sandbox_seed(unsigned, const Resources &) {}
void Client::sandbox_cheats(bool) {}
void Client::sandbox_hurt(unsigned) {}
void Client::sandbox(const EventSandbox&) {}

void Client::playermod(const NetPlayerControl &ctl) {
	bool play_defeat_sfx = false;
	{
		std::lock_guard<std::mutex> lk(m);

		switch (ctl.type) {
			case NetPlayerControlType::resize:
				scn.players.resize(std::get<uint16_t>(ctl.data));
				break;
			case NetPlayerControlType::erase: {
				unsigned pos = std::get<uint16_t>(ctl.data);
				if (pos < scn.players.size())
					scn.players.erase(scn.players.begin() + pos);
				break;
			}
			case NetPlayerControlType::died: {
				unsigned pos = std::get<uint16_t>(ctl.data);
				g.player_died(pos);
				if (pos == playerindex && !gameover) {
					victory = false;
					gameover = true;
					play_defeat_sfx = true;
				}
				break;
			}
			case NetPlayerControlType::set_player_name: {
				auto p = std::get<std::pair<uint16_t, std::string>>(ctl.data);
				unsigned pos = p.first;
				if (pos < scn.players.size())
					scn.players[pos].name = p.second;
				break;
			}
			case NetPlayerControlType::set_civ: {
				auto p = std::get<std::pair<uint16_t, uint16_t>>(ctl.data);
				unsigned pos = p.first;
				if (pos < scn.players.size())
					scn.players[pos].civ = p.second;
				break;
			}
			case NetPlayerControlType::set_team: {
				auto p = std::get<std::pair<uint16_t, uint16_t>>(ctl.data);
				unsigned pos = p.first;
				if (pos < scn.players.size())
					scn.players[pos].team = p.second;
				break;
			}
			case NetPlayerControlType::set_slot_kind: {
				auto p = std::get<std::pair<uint16_t, uint16_t>>(ctl.data);
				unsigned pos = p.first;
				if (pos < scn.players.size()) {
					scn.players[pos].slot_kind = (SlotKind)p.second;
					scn.players[pos].type = (scn.players[pos].slot_kind == SlotKind::cpu) ? PlayerType::cpu : PlayerType::human;
				}
				break;
			}
			case NetPlayerControlType::set_score: {
				auto p = std::get<NetPlayerScore>(ctl.data);
				g.set_player_score(p.playerid, p);
				break;
			}
			default:
				fprintf(stderr, "%s: unknown type: %u\n", __func__, (unsigned)ctl.type);
				break;
		}

		modflags |= (unsigned)ClientModFlags::scn;
	}

	if (play_defeat_sfx) {
		EngineView ev;
		ev.play_sfx(SfxId::gameover_defeat);
	}
}

void Client::start_game() {
	{
		std::lock_guard<std::mutex> lk(m);
		g.set_players(scn.players);
		g.set_local_player(playerindex);
	}

	std::lock_guard<std::mutex> lk(m_eng);
	puts("start game");
	if (eng)
		eng->trigger_async_flags(EngineAsyncTask::multiplayer_started);
}

void Client::entity_kill(IdPoolRef ref) {
	NetPkg pkg;
	pkg.set_entity_kill(ref);
	send(pkg);
}

void Client::send_protocol(uint16_t version) {
	NetPkg pkg;
	pkg.set_protocol(version);
	send(pkg);
}

uint16_t Client::recv_protocol() {
	NetPkg pkg = recv();
	return pkg.protocol_version();
}

void Client::send_chat_text(const std::string &s, ChatChannel ch) {
	NetPkg pkg;
	{
		lock lk(m);
		pkg.set_chat_text(me, s, ch, (uint8_t)playerindex);
	}
	send(pkg);
}

void Client::send_ready(bool v) {
	NetPkg pkg;
	pkg.set_ready(v);
	send(pkg);
}

void Client::send_start_game() {
	NetPkg pkg;
	pkg.set_start_game(NetStartGameType::now);
	send(pkg);
}

void Client::send_username(const std::string &s) {
	NetPkg pkg;
	pkg.set_username(s);
	send(pkg);
}

void Client::claim_player(unsigned idx) {
	NetPkg pkg;
	pkg.claim_player_setting((uint16_t)idx);
	send(pkg);
}

void Client::cam_move(float x, float y, float w, float h) {
	NetPkg pkg;
	pkg.cam_set(x, y, w, h);
	send(pkg);
}

unsigned Client::gamespeed_steps() const noexcept {
	return this->gamespeed;
}

void Client::send_gamespeed_control(NetGamespeedType type) {
	NetPkg pkg;
	uint8_t speed = 0;

	{
		lock lk(m);
		switch (type) {
		case NetGamespeedType::increase:
			speed = this->gamespeed + 1;
			break;
		case NetGamespeedType::decrease:
			speed = this->gamespeed > 0 ? this->gamespeed - 1 : 0;
			break;
		default:
			break;
		}
	}

	pkg.set_gamespeed(type, speed);
	send(pkg);
}

void Client::entity_move(IdPoolRef ref, float x, float y) {
	NetPkg pkg;
	pkg.entity_move(ref, x, y);
	send(pkg);
}

void Client::entity_infer(IdPoolRef r1, IdPoolRef r2) {
	NetPkg pkg;
	pkg.entity_task(r1, r2);
	send(pkg);
}

void Client::send_scn_vars(const ScenarioSettings &scn) {
	NetPkg pkg;
	pkg.set_scn_vars(scn);
	send(pkg);
}

void Client::stop() {
	m_connected = false;
	{
		lock lk(m);
		if (channel)
			channel->shutdown();
		s.shutdown();
	}
	if (ping_thread.joinable() && ping_thread.get_id() != std::this_thread::get_id())
		ping_thread.join();
	if (recv_thread.joinable() && recv_thread.get_id() != std::this_thread::get_id())
		recv_thread.join();
	{
		lock lk(m);
		s.close();
	}
}

void Client::start(const char *host, uint16_t port, bool run) {
	stop();
	{
		lock lk(m);
		channel.reset();
		transport_lbl = "TCP/IP";
		peers.clear();
		me = invalid_ref;
		gameover = false;
		victory = false;
		playerindex = 0;
		starting = false;
		my_ping_ms.store(0, std::memory_order_relaxed);
		s.open();
		m_connected = false;
		s.connect(host, port);
		m_connected = true;
	}

	if (run) {
		recv_thread = std::thread(&Client::mainloop, std::ref(*this));
		ping_thread = std::thread(&Client::pingloop, std::ref(*this));
	}
}

void Client::start_channel(std::shared_ptr<IClientChannel> ch, bool run) {
	stop();
	{
		lock lk(m);
		channel = std::move(ch);
		transport_lbl = channel ? channel->label() : "Online P2P";
		peers.clear();
		me = invalid_ref;
		gameover = false;
		victory = false;
		playerindex = 0;
		starting = false;
		my_ping_ms.store(0, std::memory_order_relaxed);
		m_connected = (channel != nullptr);
	}

	if (run && m_connected) {
		recv_thread = std::thread(&Client::mainloop, std::ref(*this));
		ping_thread = std::thread(&Client::pingloop, std::ref(*this));
	}
}

void Client::add_chat_message(const NetChatMessage &msg) {
	std::string sender_name;
	if (msg.sender != invalid_ref) {
		lock lk(m);
		auto it = peers.find(msg.sender);
		if (it != peers.end() && !it->second.username.empty())
			sender_name = it->second.username;
		else
			sender_name = "(" + std::to_string(msg.sender.first) + "::" + std::to_string(msg.sender.second) + ")";
	}

	LOGF("(%u::%u) says: \"%s\"\n", msg.sender.first, msg.sender.second, msg.text.c_str());

	lock lk(m_eng);
	if (eng) {
		eng->add_chat_entry(sender_name, msg.text, msg.channel, msg.sender_player);

		auto maybe_taunt = eng->sfx.is_taunt(msg.text);
		if (maybe_taunt)
			eng->sfx.play_taunt(maybe_taunt.value());
	}
}

void Client::set_scn_vars(const ScenarioSettings &scn) {
	lock lk(m);

	this->scn.fixed_start = scn.fixed_start;
	this->scn.explored = scn.explored;
	this->scn.all_technologies = scn.all_technologies;
	this->scn.cheating = scn.cheating;
	this->scn.square = scn.square;
	this->scn.wrap = scn.wrap;
	this->scn.restricted = scn.restricted;

	this->scn.width = scn.width;
	this->scn.height = scn.height;
	this->scn.popcap = scn.popcap;
	this->scn.age = scn.age;
	this->scn.seed = scn.seed;
	this->scn.villagers = scn.villagers;
	this->scn.type = scn.type;
	this->scn.difficulty = scn.difficulty;

	this->scn.res = scn.res;
	this->modflags |= (unsigned)ClientModFlags::scn;

	g.resize(scn);
}

void Client::set_username(const std::string &s) {
	{
		lock lk(m);
		if (me != invalid_ref) {
			auto it = peers.find(me);
			if (it != peers.end())
				it->second.username = s;
			else
				peers.emplace(std::piecewise_construct, std::forward_as_tuple(me), std::forward_as_tuple(me, s));
		}
	}

	lock lk(m_eng);
	if (eng)
		eng->trigger_username(s);
}

/** set me to \a ref. NOTE assuming mutex \a m has already been acquired. */
void Client::set_me(IdPoolRef ref) {
	me = ref;
	modflags |= (unsigned)ClientModFlags::ref;
}

void Client::peermod(const NetPeerControl &ctl) {
	IdPoolRef ref(ctl.ref);
	bool notify_unready = false;
	{
		std::lock_guard<std::mutex> lk(m);

		switch (ctl.type) {
			case NetPeerControlType::incoming: {
				std::string name("(" + std::to_string(ref.first) + "::" + std::to_string(ref.second) + ")");
				peers.try_emplace(ref, ref, name);
				break;
			}
			case NetPeerControlType::dropped: {
				peers.erase(ref);
				// Clean up co-op/slot claim on client side so dropped peers don't linger!
				scn.remove(ref);
				modflags |= (unsigned)ClientModFlags::scn;

				if (me == ref)
					LOGF(stderr, "%s: dropping myself. ref (%u,%u)\n", __func__, ref.first, ref.second);
				break;
			}
			case NetPeerControlType::set_username: {
				auto it = peers.find(ref);
				std::string name(std::get<std::string>(ctl.data));
				if (it == peers.end())
					peers.emplace(std::piecewise_construct, std::forward_as_tuple(ref), std::forward_as_tuple(ref, name));
				else
					it->second.username = name;
				break;
			}
			case NetPeerControlType::set_player_idx: {
				unsigned pos = std::get<uint16_t>(ctl.data);
				if (pos == 0)
					scn.remove(ref);
				else
					scn.owners[ref] = pos;

				if (ref == me)
					playerindex = pos;

				modflags |= (unsigned)ClientModFlags::scn;
				break;
			}
			case NetPeerControlType::set_ready: {
				bool ready = std::get<uint16_t>(ctl.data) != 0;
				auto it = peers.find(ref);
				if (it != peers.end()) {
					if (ready)
						it->second.flags |= (unsigned)ClientInfoFlags::ready;
					else
						it->second.flags &= ~(unsigned)ClientInfoFlags::ready;
				}
				// Sync local UI checkbox if host reset our ready state!
				if (ref == me && !ready)
					notify_unready = true;
				break;
			}
			case NetPeerControlType::set_ping: {
				uint16_t ping = std::get<uint16_t>(ctl.data);
				auto it = peers.find(ref);
				if (it != peers.end())
					it->second.ping_ms = ping;
				break;
			}
			case NetPeerControlType::set_peer_ref:
				set_me(ref);
				break;
			default:
				fprintf(stderr, "%s: unknown type: %u\n", __func__, (unsigned)ctl.type);
				break;
		}
	}

	if (notify_unready) {
		lock lk2(m_eng);
		if (eng)
			eng->trigger_async_flags(EngineAsyncTask::player_mod);
	}
}

void Client::terrainmod(const NetTerrainMod &tm) {
	lock lk(m);
	modflags |= (unsigned)ClientModFlags::terrain;
	g.terrain_set(tm.tiles, tm.hmap, tm.x, tm.y, tm.w, tm.h);
}

}
