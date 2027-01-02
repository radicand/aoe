#include "menu.hpp"
#include "../engine.hpp"

#include "../ui/fullscreenmenu.hpp"
#include "../ui.hpp"
#include "../world/production.hpp"

namespace aoe {

using namespace io;

const MenuInfo menu_info[] = {
	{ false, KeyboardMode::configure, DrsId::bkg_main_menu }, // init
	{ true, KeyboardMode::fullscreen_menu, DrsId::bkg_main_menu, &mainMenu }, // start
	{ true, KeyboardMode::fullscreen_menu, DrsId::bkg_singleplayer, &singleplayerMenu }, // sp menu
	{ true, KeyboardMode::fullscreen_menu, DrsId::bkg_singleplayer, &singleplayerHostMenu }, // sp host
	{ false, KeyboardMode::other, (DrsId)0 }, // sp game
	{ true, KeyboardMode::other, DrsId::bkg_multiplayer }, // mp menu
	{ true, KeyboardMode::other, DrsId::bkg_multiplayer }, // mp host
	{ true, KeyboardMode::other, DrsId::bkg_multiplayer }, // mp settings
	{ false, KeyboardMode::other, (DrsId)0 }, // mp game
	{ true, KeyboardMode::other, DrsId::bkg_defeat },
	{ true, KeyboardMode::other, DrsId::bkg_victory },
	{ true, KeyboardMode::fullscreen_menu, DrsId::bkg_editor_menu, &scenarioMenu }, // edit menu
	{ false, KeyboardMode::other, (DrsId)0 }, // edit scn
	{ true, KeyboardMode::fullscreen_menu, DrsId::bkg_singleplayer, &singleplayerSettingsMenu }, // sp settings
	{ true, KeyboardMode::other, DrsId::bkg_singleplayer }, // saved games
};

const MenuInfo &GetMenuInfo(MenuState state) {
	unsigned idx = (unsigned)state, end = (unsigned)MenuState::max;
	return menu_info[idx < end ? idx : 0];
}

const MenuInfo *HasMenuInfo(MenuState state) {
	unsigned idx = (unsigned)state, end = (unsigned)MenuState::max;
	return idx < end ? &menu_info[idx] : NULL;
}

enum class MainMenuButtonIdx {
	singleplayer,
	multiplayer,
	help,
	scenario_builder,
	quit,
};

enum class SingleplayerMenuButtonIdx {
	random_map,
	campaign,
	death_match,
	scenario,
	saved_game,
	cancel,
};

enum class SingleplayerHostButtonIdx {
	settings,
	//player_table,
	start_game,
	cancel,
	//tooltip, // XXX do we need this?
};

enum class SingleplayerHostPlayerButtonIdx {
	remove_player,
	add_player,
	randomize,
	cancel,
};

enum class EditorMenuButtonIdx {
	create_scenario,
	load_scenario,
	campaign_editor,
	cancel
};

void StartMenuButtonActivate(unsigned idx)
{
	MainMenuButtonIdx btn = (MainMenuButtonIdx)idx;

	switch (btn) {
	case MainMenuButtonIdx::singleplayer:
		next_menu_state = MenuState::singleplayer_menu;
		break;
	case MainMenuButtonIdx::multiplayer:
		next_menu_state = MenuState::multiplayer_menu;
		break;
	case MainMenuButtonIdx::help:
		eng->open_help();
		break;
	case MainMenuButtonIdx::scenario_builder:
		next_menu_state = MenuState::editor_menu;
		break;
	default:
		throw 0;
	}
}

void SingleplayerMenuButtonActivate(unsigned idx)
{
	if (idx == (unsigned)-1) {
		next_menu_state = MenuState::start;
		return;
	}

	SingleplayerMenuButtonIdx btn = (SingleplayerMenuButtonIdx)idx;

	switch (btn) {
	case SingleplayerMenuButtonIdx::random_map:
		sp_death_match = false;
		sp_setup_ready = false;
		next_menu_state = MenuState::singleplayer_host;
		break;
	case SingleplayerMenuButtonIdx::death_match:
		sp_death_match = true;
		sp_setup_ready = false;
		next_menu_state = MenuState::singleplayer_host;
		break;
	case SingleplayerMenuButtonIdx::campaign:
	case SingleplayerMenuButtonIdx::scenario:
		break;
	case SingleplayerMenuButtonIdx::saved_game:
		next_menu_state = MenuState::saved_games;
		break;
	case SingleplayerMenuButtonIdx::cancel:
		next_menu_state = MenuState::start;
		break;
	default:
		break;
	}
}

void SingleplayerHostTeamButtonActivate(unsigned idx)
{
	if (idx == (unsigned)-1) {
		next_menu_state = MenuState::singleplayer_menu;
		return;
	}
	if (idx >= max_legacy_players - first_player_idx)
		return;

	unsigned player = idx + first_player_idx;
	if (player >= sp_player_count)
		return;

	PlayerSetting &ps = sp_players.at(player);
	ui::MenuButton &btn = singleplayerHostTeamButtons[idx];

	ps.team = ps.team >= 4 ? 0 : ps.team + 1;
	btn.name = ps.team ? std::to_string(ps.team) : "-";
}

static void sync_civ_bonus_labels(int civ) {
	unsigned c = civ >= 0 ? (unsigned)civ : 0u;
	singleplayerHostLabels[25].name = std::string(sp_civ_name((int)c)) + " Bonus:";
	singleplayerHostLabels[26].name = civ_bonus_line(c, 0);
	singleplayerHostLabels[27].name = civ_bonus_line(c, 1);
	singleplayerHostLabels[28].name = civ_bonus_line(c, 2);
}

void SingleplayerHostCivButtonActivate(unsigned idx)
{
	if (idx == (unsigned)-1) {
		next_menu_state = MenuState::singleplayer_menu;
		return;
	}
	if (idx >= max_legacy_players - first_player_idx)
		return;

	unsigned player = idx + first_player_idx;
	if (player >= sp_player_count)
		return;

	unsigned civs = std::max(1u, (unsigned)old_lang.civ_names.size());
	PlayerSetting &ps = sp_players.at(player);
	ps.civ = (ps.civ + 1) % (int)civs;
	singleplayerHostCivButtons[idx].name = sp_civ_name(ps.civ);
	sync_civ_bonus_labels(ps.civ);
}

static void set_player_count(unsigned count)
{
	if (count < 2)
		count = 2;
	else if (count >= max_legacy_players)
		count = max_legacy_players - 1;

	sp_player_count = count + 1;
	sp_player_ui_count = count;

	ui::MenuLabel &lblPlayers = singleplayerHostLabels[4];
	lblPlayers.name = std::to_string(count);

	ui::MenuButton *teams = singleplayerHostTeamButtons;

	for (unsigned i = 0; i < max_legacy_players - first_player_idx; ++i) {
		teams[i].hide(i >= count);
		singleplayerHostCivButtons[i].hide(i >= count);
		singleplayerHostLabels[5 + i * 2].name = i < count ? sp_players[i + first_player_idx].name : "";
		singleplayerHostLabels[6 + i * 2].name = "";
	}
}

void sp_host_sync()
{
	set_player_count(sp_player_ui_count < 2 ? 4 : sp_player_ui_count);
	for (unsigned i = 0; i < max_legacy_players - first_player_idx; ++i) {
		bool used = i < sp_player_ui_count;
		PlayerSetting &ps = sp_players[i + first_player_idx];
		singleplayerHostLabels[5 + i * 2].name = used ? ps.name : "";
		singleplayerHostCivButtons[i].name = used ? sp_civ_name(ps.civ) : "";
		singleplayerHostCivButtons[i].hide(!used);
		singleplayerHostTeamButtons[i].name = ps.team ? std::to_string(ps.team) : "-";
		singleplayerHostTeamButtons[i].hide(!used);
	}
	singleplayerHostLabels[21].name = std::string("Map Size: ") + sp_map_size_name();
	singleplayerHostLabels[22].name = std::string("Age: ") + sp_age_name();
	singleplayerHostLabels[23].name = std::string("Resources: ") + sp_resource_name();
	singleplayerHostLabels[24].name = std::string("Difficulty: ") + sp_difficulty_name();
	sync_civ_bonus_labels(sp_players[first_player_idx].civ);
	sp_settings_sync();
}

void sp_settings_sync()
{
	singleplayerSettingsButtons[0].name = std::string("Map Size: ") + sp_map_size_name();
	singleplayerSettingsButtons[1].name = std::string("Starting Age: ") + sp_age_name();
	singleplayerSettingsButtons[2].name = std::string("Resources: ") + sp_resource_name();
	singleplayerSettingsButtons[3].name = std::string("Difficulty: ") + sp_difficulty_name();
	singleplayerSettingsButtons[4].name = sp_scn.explored ? "Reveal Map: On" : "Reveal Map: Off";
}

void SingleplayerHostPlayerButtonCustom(GameKey key)
{
	switch (key) {
	case GameKey::ui_inc_players:
		SingleplayerHostPlayerButtonActivate((unsigned)SingleplayerHostPlayerButtonIdx::add_player);
		break;
	case GameKey::ui_dec_players:
		SingleplayerHostPlayerButtonActivate((unsigned)SingleplayerHostPlayerButtonIdx::remove_player);
		break;
	}
}

void SingleplayerHostPlayerButtonActivate(unsigned idx)
{
	ui::MenuLabel &lblPlayers = singleplayerHostLabels[4];

	switch ((SingleplayerHostPlayerButtonIdx)idx) {
	case SingleplayerHostPlayerButtonIdx::remove_player:
		set_player_count(sp_player_ui_count - 1);
		sp_host_sync();
		break;
	case SingleplayerHostPlayerButtonIdx::add_player:
		set_player_count(sp_player_ui_count + 1);
		if (sp_player_ui_count >= 1) {
			PlayerSetting &ps = sp_players[sp_player_ui_count];
			if (ps.name.empty() || ps.name == "You")
				ps.name = "Computer";
			ps.type = PlayerType::cpu;
		}
		sp_host_sync();
		break;
	case SingleplayerHostPlayerButtonIdx::randomize:
		sp_setup_singleplayer(true);
		sp_host_sync();
		break;
	default:
		next_menu_state = MenuState::singleplayer_menu;
		break;
	}
}

void SingleplayerHostButtonActivate(unsigned idx)
{
	SingleplayerHostButtonIdx btn = (SingleplayerHostButtonIdx)idx;

	switch (btn) {
	case SingleplayerHostButtonIdx::settings:
		next_menu_state = MenuState::singleplayer_settings;
		break;
	case SingleplayerHostButtonIdx::start_game:
		sp_player_count = sp_player_ui_count + 1;
		eng->start_singleplayer_game();
		break;
	default:
		next_menu_state = MenuState::singleplayer_menu;
		break;
	}
}

void SingleplayerSettingsButtonActivate(unsigned idx)
{
	static const unsigned sizes[] = {72, 96, 120, 144, 200, 250};
	switch (idx) {
	case 0: {
		unsigned cur = sp_scn.width;
		unsigned next = sizes[0];
		for (unsigned i = 0; i < 6; ++i) {
			if (sizes[i] == cur || (i + 1 == 6)) {
				next = sizes[(i + 1) % 6];
				break;
			}
			if (sizes[i] < cur && sizes[i + 1] > cur) {
				next = sizes[i + 1];
				break;
			}
		}
		sp_scn.width = sp_scn.height = next;
		break;
	}
	case 1:
		sp_age_choice = sp_age_choice < 0 ? 1 : sp_age_choice >= 4 ? -1 : sp_age_choice + 1;
		break;
	case 2:
		if (!sp_death_match)
			sp_resource_level = (sp_resource_level + 1) % 3;
		sp_apply_resource_level();
		break;
	case 3:
		sp_difficulty = (sp_difficulty + 1) % 5;
		sp_scn.difficulty = sp_difficulty;
		break;
	case 4:
		sp_scn.explored = !sp_scn.explored;
		break;
	default:
		next_menu_state = MenuState::singleplayer_host;
		return;
	}
	sp_host_sync();
}

void EditorMenuButtonActivate(unsigned idx)
{
	if (idx == (unsigned)-1) {
		next_menu_state = MenuState::start;
		return;
	}

	EditorMenuButtonIdx btn = (EditorMenuButtonIdx)idx;

	switch (btn) {
	case EditorMenuButtonIdx::create_scenario:
		next_menu_state = MenuState::editor_scenario;
		break;
	case EditorMenuButtonIdx::load_scenario:
	case EditorMenuButtonIdx::campaign_editor:
		break;
	case EditorMenuButtonIdx::cancel:
		next_menu_state = MenuState::start;
		break;
	default:
		break;
	}
}

}