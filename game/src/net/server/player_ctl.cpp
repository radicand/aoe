#include "../../server.hpp"

#include <algorithm>
#include <cstdio>
#include <random>

namespace aoe {

bool Server::process_playermod(const Peer &p, NetPlayerControl &ctl, std::deque<uint8_t> &out) {
	NetPkg pkg;

	if (m_running) {
		// filter types that cannot be changed while the game is running
		switch (ctl.type) {
		case NetPlayerControlType::resize:
		case NetPlayerControlType::erase:
		case NetPlayerControlType::set_ref:
		case NetPlayerControlType::set_player_name:
		case NetPlayerControlType::set_civ:
		case NetPlayerControlType::set_team:
		case NetPlayerControlType::set_slot_kind:
			return true;
		default:
			break;
		}
	}

	std::lock_guard<std::mutex> lk(m_peers);
	auto pit = peers.find(p);
	if (pit == peers.end())
		return false;
	IdPoolRef ref = pit->second.ref;

	auto can_edit_slot = [&](unsigned idx) -> bool {
		if (p.is_host)
			return true;
		auto oit = w.scn.owners.find(ref);
		return oit != w.scn.owners.end() && oit->second == idx;
	};

	switch (ctl.type) {
		case NetPlayerControlType::resize: {
			if (!p.is_host)
				return true;
			uint16_t size = std::clamp<uint16_t>(std::get<uint16_t>(ctl.data), first_player_idx + 1, MAX_PLAYERS);
			size_t old_size = w.scn.players.size();
			w.scn.players.resize(size);

			// Unclaim any peers assigned to slots that were removed
			for (auto it = w.scn.owners.begin(); it != w.scn.owners.end();) {
				if (it->second >= size) {
					IdPoolRef r = it->first;
					it = w.scn.owners.erase(it);
					pkg.set_claim_player(r, 0);
					broadcast(pkg);
				} else {
					++it;
				}
			}

			// Initialize newly added slots cleanly
			std::random_device rd;
			std::mt19937 gen(rd());
			unsigned ncivs = std::max(1u, (unsigned)civnames.size());
			std::uniform_int_distribution<unsigned> rngCiv(0, ncivs - 1);
			for (size_t i = old_size; i < size; ++i) {
				PlayerSetting &ps = w.scn.players[i];
				ps.color = (unsigned)(i - first_player_idx);
				ps.civ = (int)rngCiv(gen);
				ps.team = 0;
				ps.slot_kind = SlotKind::open;
				ps.type = PlayerType::human;
				ps.active = true;
			}

			pkg.set_player_resize(size);
			broadcast(pkg);

			for (size_t i = old_size; i < size; ++i) {
				const PlayerSetting &ps = w.scn.players[i];
				pkg.set_player_slot_kind((uint16_t)i, ps.slot_kind);
				broadcast(pkg);
				pkg.set_player_civ((uint16_t)i, (uint16_t)ps.civ);
				broadcast(pkg);
				pkg.set_player_team((uint16_t)i, (uint16_t)ps.team);
				broadcast(pkg);
			}
			unready_all_locked();
			return true;
		}
		case NetPlayerControlType::set_ref: {
			unsigned idx = std::get<uint16_t>(ctl.data);

			if (idx >= w.scn.players.size())
				return true;

			if (idx == 0) {
				w.scn.owners.erase(ref);
				pkg.set_claim_player(ref, 0);
				broadcast(pkg);
				return true;
			}

			// Cannot claim closed or Computer slots until host opens them
			if (w.scn.players[idx].slot_kind != SlotKind::open)
				return true;

			// Claim slot. CRITICAL FOR CO-OP: multiple peers can claim the SAME slot `idx`!
			w.scn.owners[ref] = idx;
			w.scn.players[idx].type = PlayerType::human;

			pkg.set_claim_player(ref, (uint16_t)idx);
			broadcast(pkg);
			return true;
		}
		case NetPlayerControlType::set_slot_kind: {
			if (!p.is_host)
				return true;
			auto pair = std::get<std::pair<uint16_t, uint16_t>>(ctl.data);
			unsigned idx = pair.first;
			if (idx < first_player_idx || idx >= w.scn.players.size())
				return true;
			uint16_t raw = pair.second;
			if (raw > (uint16_t)SlotKind::closed)
				return true;

			SlotKind kind = (SlotKind)raw;
			w.scn.players[idx].slot_kind = kind;

			if (kind != SlotKind::open) {
				// Release any human peers currently occupying this slot
				for (auto it = w.scn.owners.begin(); it != w.scn.owners.end();) {
					if (it->second == idx) {
						IdPoolRef r = it->first;
						it = w.scn.owners.erase(it);
						pkg.set_claim_player(r, 0);
						broadcast(pkg);
					} else {
						++it;
					}
				}
			}

			if (kind == SlotKind::cpu) {
				w.scn.players[idx].type = PlayerType::cpu;
				if (w.scn.players[idx].name.empty()) {
					w.scn.players[idx].name = "Computer";
					pkg.set_player_name((uint16_t)idx, w.scn.players[idx].name);
					broadcast(pkg);
				}
			} else {
				w.scn.players[idx].type = PlayerType::human;
				if (w.scn.players[idx].name == "Computer") {
					w.scn.players[idx].name.clear();
					pkg.set_player_name((uint16_t)idx, "");
					broadcast(pkg);
				}
			}

			pkg.set_player_slot_kind((uint16_t)idx, kind);
			broadcast(pkg);
			unready_all_locked();
			return true;
		}
		case NetPlayerControlType::set_civ: {
			auto pair = std::get<std::pair<uint16_t, uint16_t>>(ctl.data);
			unsigned idx = pair.first;

			if (idx < first_player_idx || idx >= w.scn.players.size())
				return true;
			if (!can_edit_slot(idx))
				return true;

			unsigned civ = pair.second;
			unsigned max_civ = civnames.empty() ? 16u : (unsigned)civnames.size();
			if (civ >= max_civ)
				return true;

			w.scn.players[idx].civ = (int)civ;

			pkg.set_player_civ((uint16_t)idx, (uint16_t)civ);
			broadcast(pkg);
			return true;
		}
		case NetPlayerControlType::set_team: {
			auto pair = std::get<std::pair<uint16_t, uint16_t>>(ctl.data);
			unsigned idx = pair.first;

			if (idx < first_player_idx || idx >= w.scn.players.size())
				return true;
			if (!can_edit_slot(idx))
				return true;

			unsigned team = std::min<unsigned>(pair.second, 4u);
			w.scn.players[idx].team = team;

			pkg.set_player_team((uint16_t)idx, (uint16_t)team);
			broadcast(pkg);
			return true;
		}
		case NetPlayerControlType::set_player_name: {
			auto pair = std::get<std::pair<uint16_t, std::string>>(ctl.data);
			unsigned idx = pair.first;

			if (idx < first_player_idx || idx >= w.scn.players.size())
				return true;
			if (!can_edit_slot(idx))
				return true;

			w.scn.players[idx].name = pair.second.substr(0, 40);

			pkg.set_player_name((uint16_t)idx, w.scn.players[idx].name);
			broadcast(pkg);
			return true;
		}
		default:
			fprintf(stderr, "%s: bad playermod type: %u\n", __func__, (unsigned)ctl.type);
			break;
	}

	return false;
}

}
