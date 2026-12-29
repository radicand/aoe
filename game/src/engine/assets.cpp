#include "assets.hpp"
#include "native_assets.hpp"

#include "../engine.hpp"

#include "../legacy/legacy.hpp"
#include "../legacy/strings.hpp"
#include "../ui/building_gfx.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <set>
#include <utility>
#include <vector>

#pragma clang diagnostic ignored "-Wmacro-redefined"

namespace aoe {

using namespace gfx;
using namespace io;

LanguageData old_lang;

class Background final {
public:
	io::DrsBkg drs;
	std::unique_ptr<SDL_Palette, decltype(&SDL_DestroyPalette)> pal;
	gfx::Image img;
	BackgroundColors cols;

	Background();

	void load(io::DRS&, io::DrsId);

	operator SDL_Surface*() { return img.surface.get(); }
};

Background::Background() : drs(), pal(nullptr, SDL_DestroyPalette), img(), cols() {}

void Background::load(DRS &drs, DrsId id) {
	this->drs = DrsBkg(drs.open_bkg(id));
	pal = drs.open_pal((DrsId)this->drs.pal_id);
	auto slp = drs.open_slp((DrsId)this->drs.bkg_id[2]);
	img.load(pal.get(), slp, 0, 0, id);

	for (unsigned i = 0; i < 6; ++i)
		cols.border[i] = pal->colors[this->drs.bevel_col[i]];
}

IdPoolRef ImageSet::at(unsigned color, unsigned index) const {
	assert(dynamic);
	assert(imgs.size() % MAX_PLAYERS == 0);

	size_t image_count = imgs.size() / MAX_PLAYERS;
	return imgs.at((color % MAX_PLAYERS) * image_count + index % image_count);
}

IdPoolRef ImageSet::try_at(unsigned index) const {
	return try_at(0, index);
}

IdPoolRef ImageSet::try_at(unsigned color, unsigned index) const {
	if (imgs.empty())
		return invalid_ref;

	if (!dynamic)
		return imgs[index % imgs.size()];

	size_t image_count = imgs.size() / MAX_PLAYERS;
	if (image_count == 0)
		return imgs[index % imgs.size()];
	return imgs[((color % MAX_PLAYERS) * image_count + index % image_count) % imgs.size()];
}

unsigned ImageSet::count() const {
	return (unsigned)(dynamic ? imgs.size() / MAX_PLAYERS : imgs.size());
}

void Animation::load(io::DRS &drs, const SDL_Palette *pal, io::DrsId id) {
	try {
		Slp slp(drs.open_slp((DrsId)id));

		images.reset(new Image[all_count = image_count = slp.frames.size()]);
		dynamic = false;

		for (unsigned i = 0; i < image_count; ++i) {
			if (images[i].load(pal, slp, i, 0, id)) {
				dynamic = true;
				break;
			}
		}

		if (!dynamic)
			return;

		// restart parsing as we need one for every player
		images.reset(new Image[all_count = image_count * MAX_PLAYERS]);

		for (unsigned p = 0; p < MAX_PLAYERS; ++p)
			for (unsigned i = 0; i < image_count; ++i)
				images[p * image_count + i].load(pal, slp, i, p, id);
	} catch (const std::exception &ex) {
		throw std::runtime_error(std::string("SLP ") + std::to_string((unsigned)id) + ": " + ex.what());
	}
}

Image &Animation::subimage(unsigned index, unsigned player) {
	if (image_count == 0 || !images)
		throw std::out_of_range("Animation has no images");
	return dynamic ? images[(player % MAX_PLAYERS) * image_count + index % image_count] : images[index % image_count];
}

Assets::Assets(Engine &eng, const std::string &path)
	: drs_gifs(), path(path), drs_ids(), bkg_cols(), ts_ui(), gif_cursors()
{
	ZoneScoped;
	// TODO use engine view to prevent crash when closed while ctor is still running
	UI_TaskInfo info(eng.ui_async("Verifying game data", "Loading interface data", 7));

	eng.sfx.reset();

	load_gfx(eng, info);
	load_str(eng, info);
	load_audio(eng, info);
}

static std::string find_expansion_root(const std::string &base) {
	static const char *rel_paths[] = { "", "/../../AOEX/GAME", "/../AOEX/GAME" };
	for (const char *rel : rel_paths) {
		std::string cand = base + rel;
		std::ifstream f(cand + "/data2/INTERFAC.DRS", std::ios::binary);
		if (f.good())
			return cand;
		std::ifstream f2(cand + "/data2/Interfac.drs", std::ios::binary);
		if (f2.good())
			return cand;
	}
	return {};
}

void Assets::load_gfx(Engine &eng, UI_TaskInfo &info) {
	ZoneScoped;

	const bool has_legacy = NativeAssetAdapter::has_legacy_drs(path);
	const bool has_native = NativeAssetAdapter::has_native_pack(path);
	native_pack = has_native;
	if (!has_legacy && !has_native)
		throw std::runtime_error("No retail DATA/Interfac.drs or native manifest.ini found in " + path);

	NativeAssetAdapter native(path, has_legacy);
	const bool synth = !has_legacy;

	const std::string exp_root = has_legacy ? find_expansion_root(path) : std::string();
	std::unique_ptr<DRS> drs_ui;
	if (has_legacy) {
		drs_ui = std::make_unique<DRS>(path + "/data/Interfac.drs");
		if (!exp_root.empty())
			drs_ui->set_overlay(exp_root + "/data2/Interfac.drs");
	}

	Background bkg_main, bkg_singleplayer, bkg_multiplayer, bkg_editor_menu, bkg_victory, bkg_defeat, bkg_mission, bkg_achievements;
	gfx::ImagePacker p;

	{
		ZoneScopedN("load backgrounds");
		auto load_bkg = [&](Background &b, DrsId id) {
			if (!native.try_load_background(id, b.img, b.cols, synth))
				b.load(*drs_ui, id);
			bkg_cols[id] = b.cols;
			drs_ids[id] = p.add_img(0, 0, b.img.surface.get(), b.img.pixel_scale);
		};
		load_bkg(bkg_main, DrsId::bkg_main_menu);
		load_bkg(bkg_singleplayer, DrsId::bkg_singleplayer);
		load_bkg(bkg_multiplayer, DrsId::bkg_multiplayer);
		load_bkg(bkg_editor_menu, DrsId::bkg_editor_menu);
		load_bkg(bkg_victory, DrsId::bkg_victory);
		load_bkg(bkg_defeat, DrsId::bkg_defeat);
		load_bkg(bkg_mission, DrsId::bkg_mission);
		load_bkg(bkg_achievements, DrsId::bkg_achievements);
	}

	Animation gif_menu_btn_small0, gif_menu_btn_medium0, gif_menubar0, gif_building_icons[5], gif_task_icons, gif_tech_icons, gif_unit_icons, gif_hpbar;
	Animation gif_moveto, gif_explode1, gif_explode2;
	Image img_dialog0, img_dialog_editor;
	std::unique_ptr<SDL_Palette, decltype(&SDL_DestroyPalette)> pal(nullptr, SDL_DestroyPalette);
	if (has_legacy)
		pal = drs_ui->open_pal(DrsId::pal_default);

	bool has_bld_icons[5] = {false, false, false, false, false};
	bool has_unit_icons = false, has_tech_icons = false;
	{
		ZoneScopedN("Loading user interface");

		auto load_ui_anim = [&](Animation &a, DrsId id) {
			if (!native.try_load_animation(id, a, synth))
				a.load(*drs_ui, pal.get(), id);
		};
		auto load_ui_img = [&](Image &im, DrsId id) {
			if (!native.try_load_image(id, im, synth)) {
				auto slp = drs_ui->open_slp(id);
				im.load(pal.get(), slp, 0, 0, id);
			}
		};

		load_ui_anim(gif_menu_btn_small0, DrsId::gif_menu_btn_small0);
		load_ui_anim(gif_menu_btn_medium0, DrsId::gif_menu_btn_medium0);
		load_ui_anim(gif_menubar0, DrsId::gif_menubar0);
		load_ui_img(img_dialog0, DrsId::img_dialog0);
		load_ui_anim(gif_cursors, DrsId::gif_cursors);
		load_ui_img(img_dialog_editor, DrsId::img_editor);

		for (int culture = 0; culture < 5; ++culture) {
			DrsId cid = (DrsId)(50704 + culture);
			if (native.try_load_animation(cid, gif_building_icons[culture], false))
				has_bld_icons[culture] = true;
			else if (has_legacy && culture < 4) {
				gif_building_icons[culture].load(*drs_ui, pal.get(), cid);
				has_bld_icons[culture] = true;
			}
		}
		load_ui_anim(gif_task_icons, DrsId::gif_task_icons);
		if (native.try_load_animation(DrsId::gif_tech_icons, gif_tech_icons, false))
			has_tech_icons = true;
		else if (has_legacy) {
			gif_tech_icons.load(*drs_ui, pal.get(), DrsId::gif_tech_icons);
			has_tech_icons = true;
		}
		if (native.try_load_animation(DrsId::gif_unit_icons, gif_unit_icons, false))
			has_unit_icons = true;
		else if (has_legacy) {
			gif_unit_icons.load(*drs_ui, pal.get(), DrsId::gif_unit_icons);
			has_unit_icons = true;
		}
		load_ui_anim(gif_hpbar, DrsId::gif_hpbar);
		load_ui_anim(gif_moveto, DrsId::gif_moveto);
	}

	Animation trn_water_desert, trn_desert_overlay, trn_water_overlay;
	Animation trn_desert, trn_grass, trn_water, trn_deepwater;
	info.next("Loading terrain data");
	{
		ZoneScopedN("Loading terrain data");

		bool loaded_native_trn = native.load_terrain_sets(
			trn_desert, trn_grass, trn_water, trn_deepwater,
			trn_water_desert, trn_desert_overlay, trn_water_overlay, synth);

		if (!loaded_native_trn && has_legacy) {
			DRS drs_border(path + "/data/Border.drs");
			trn_water_desert.load(drs_border, pal.get(), DrsId::trn_water_desert);
			trn_desert_overlay.load(drs_border, pal.get(), DrsId::trn_desert_overlay);
			trn_water_overlay.load(drs_border, pal.get(), DrsId::trn_water_overlay);

			DRS drs_terrain(path + "/data/Terrain.drs");
			trn_desert.load(drs_terrain, pal.get(), DrsId::trn_desert);
			trn_grass.load(drs_terrain, pal.get(), DrsId::trn_grass);
			trn_water.load(drs_terrain, pal.get(), DrsId::trn_water);
			trn_deepwater.load(drs_terrain, pal.get(), DrsId::trn_deepwater);
		}
		// Allow per-SLP terrain overrides from manifest.ini on top of synthesized/retail terrain
		native.try_load_animation(DrsId::trn_water_desert, trn_water_desert, false);
		native.try_load_animation(DrsId::trn_desert_overlay, trn_desert_overlay, false);
		native.try_load_animation(DrsId::trn_water_overlay, trn_water_overlay, false);
		native.try_load_animation(DrsId::trn_desert, trn_desert, false);
		native.try_load_animation(DrsId::trn_grass, trn_grass, false);
		native.try_load_animation(DrsId::trn_water, trn_water, false);
		native.try_load_animation(DrsId::trn_deepwater, trn_deepwater, false);
	}

	Animation gif_bld_fire1, gif_bld_fire2, gif_bld_fire3;
	Animation gif_bird1, gif_bird1_shadow, gif_bird1_glide, gif_bird1_glide_shadow;
	Animation gif_bird2, gif_bird2_shadow, gif_bird2_glide, gif_bird2_glide_shadow;
	Animation gif_villager_stand, gif_villager_build_stand, gif_villager_build, gif_villager_build_move, gif_villager_move, gif_villager_attack, gif_villager_die1, gif_villager_die2, gif_villager_decay;
	Animation gif_worker_wood_stand, gif_worker_wood_move, gif_worker_wood_attack1, gif_worker_wood_attack2, gif_worker_wood_die, gif_worker_wood_decay;
	Animation gif_worker_miner_stand, gif_worker_miner_move, gif_worker_miner_attack, gif_worker_miner_die, gif_worker_miner_decay;
	Animation gif_worker_berries_attack;
	Animation gif_worker_fish_stand, gif_worker_fish_move, gif_worker_fish_attack, gif_worker_fish_die, gif_worker_fish_decay;
	Animation gif_melee1_stand, gif_melee1_move, gif_melee1_attack, gif_melee1_die, gif_melee1_decay;
	Animation gif_priest_stand, gif_priest_move, gif_priest_attack, gif_priest_die, gif_priest_decay;
	Image img_berries, img_desert_tree1, img_desert_tree2, img_desert_tree3, img_desert_tree4;
	Image img_grass_tree1, img_grass_tree2, img_grass_tree3, img_grass_tree4, img_dead_tree1, img_dead_tree2, img_decay_tree;
	Animation gif_gold, gif_stone, gif_fish, gif_fish_shore;
	Image img_bld_debris;
	std::vector<std::pair<int, Animation>> extra_anims;

	info.next("Loading game entities data");
	{
		ZoneScopedN("Loading game entities data");

		std::unique_ptr<DRS> drs_graphics;
		if (has_legacy) {
			drs_graphics = std::make_unique<DRS>(path + "/data/graphics.drs"); // NOTE official installer uses lowercase g in graphics
			if (!exp_root.empty())
				drs_graphics->set_overlay(exp_root + "/data2/Graphics.drs");
		}

#define load_gif(id) do { if (!native.try_load_animation(DrsId::id, id, synth)) id.load(*drs_graphics, pal.get(), DrsId::id); } while (0)
		load_gif(gif_bld_fire1);
		load_gif(gif_bld_fire2);
		load_gif(gif_bld_fire3);

		// TODO shadow images are incorrectly parsed as dynamic, unknown command FE
		load_gif(gif_bird1);
		//load_gif(gif_bird1_shadow);
		load_gif(gif_bird1_glide);
		//load_gif(gif_bird1_glide_shadow);

		load_gif(gif_bird2);
		//load_gif(gif_bird2_shadow);
		load_gif(gif_bird2_glide);
		//load_gif(gif_bird2_glide_shadow);

		load_gif(gif_villager_stand);
		load_gif(gif_villager_build_stand);
		load_gif(gif_villager_build);
		load_gif(gif_villager_build_move);
		load_gif(gif_villager_move);
		load_gif(gif_villager_attack);
		load_gif(gif_villager_die1);
		load_gif(gif_villager_die2);
		load_gif(gif_villager_decay);

		load_gif(gif_worker_wood_stand);
		load_gif(gif_worker_wood_move);
		load_gif(gif_worker_wood_attack1);
		load_gif(gif_worker_wood_attack2);
		load_gif(gif_worker_wood_die);
		load_gif(gif_worker_wood_decay);

		load_gif(gif_worker_miner_stand);
		load_gif(gif_worker_miner_move);
		load_gif(gif_worker_miner_attack);
		load_gif(gif_worker_miner_die);
		load_gif(gif_worker_miner_decay);

		load_gif(gif_worker_berries_attack);

		load_gif(gif_worker_fish_stand);
		load_gif(gif_worker_fish_move);
		load_gif(gif_worker_fish_attack);
		load_gif(gif_worker_fish_die);
		load_gif(gif_worker_fish_decay);

		load_gif(gif_melee1_stand);
		load_gif(gif_melee1_move);
		load_gif(gif_melee1_attack);
		load_gif(gif_melee1_die);
		load_gif(gif_melee1_decay);

		load_gif(gif_priest_stand);
		load_gif(gif_priest_move);
		load_gif(gif_priest_attack);
		load_gif(gif_priest_die);
		load_gif(gif_priest_decay);

		static const int extra_ids[] = {
			241, // berry shadow
			202, 203, 204, 205, 206, 207, 208, 209, 210, 211, 213, 214, 216,
			219, 220, 221, 223, 225, 227,
			308, 309, 310, 311, 312, 313, 316, 317, 318, 319, 320, 322, 323,
			325, 333, 334, 335, 337, 340, 343,
			412, 413, 414, 415, 416, 417, 420, 421, 422, 423, 424, 426, 427, 429,
			436, 437, 438, 439, 442, 445, 473, 583, 584,
			629, 639, 647, 650, 651, 652, 653, 654, 655, 656, 659, 660,
			661, 662, 663, 665, 666, 669, 677, 678, 679, 681, 684, 691, 692, 693, 694,
			// Rise of Rome units: Slinger, Camel Rider, Scythe Chariot, Armored Elephant, Fire Galley
			760, 761, 764, 766, 768, 769, 771, 773, 776, 777, 781, 783, 789, 790, 791, 794, 796,
			// Hunter villager + Gaia fauna (Gazelle, Wild Elephant, Lion, Alligator) + multi-variant Berries
			435, 676, 624, 332, 393,
			479, 478, 480, 331, 392,
			428, 667, 215, 324, 386,
			497, 680, 528, 222, 336, 397,
			673, 217, 330, 391,
			240
		};
		std::set<int> ids(building_slps(has_native));
		ids.insert(std::begin(extra_ids), std::end(extra_ids));
		if (has_native) {
			ids.insert(9632); // native Farmer hoeing/tilling animation
			ids.insert(9155); // native 1x1 wall rubble
			ids.insert(9156); // native 2x2 house/tower rubble
			ids.insert(9157); // native 3x3 monumental rubble
			ids.insert(9158); // native 5x5 wonder rubble
			// Dedicated native sprites for elite upgraded units (Long Swordsman, Heavy Horse Archer, Cataphract, Centurion, Helepolis, Heavy Catapult)
			for (int base : {9710, 9720, 9730, 9740, 9750, 9760})
				for (int off = 0; off < 4; ++off)
					ids.insert(base + off);
		}
		for (int id : ids) {
			extra_anims.emplace_back(id, Animation());
			if (native.try_load_animation((DrsId)id, extra_anims.back().second, synth))
				continue;
			int use_id = id;
			if (!drs_graphics->has((DrsId)use_id)) {
				// Fallback to base AoE SLPs when DATA2/Graphics.drs is not mounted (e.g. sandboxed CI).
				switch (id) {
				case 783: use_id = 413; break; case 796: use_id = 652; break; case 766: use_id = 203; break; case 773: use_id = 308; break;
				case 777: use_id = 424; break; case 790: use_id = 663; break; case 761: use_id = 211; break; case 769: use_id = 320; break;
				case 781: use_id = 426; break; case 794: use_id = 665; break; case 764: use_id = 213; break; case 771: use_id = 322; break;
				case 776: use_id = 429; break; case 789: use_id = 669; break; case 760: use_id = 216; break; case 768: use_id = 325; break;
				case 791: use_id = 693; break;
				default: break;
				}
			}
			extra_anims.back().second.load(*drs_graphics, pal.get(), (DrsId)use_id);
		}

		load_gif(gif_explode1);
		load_gif(gif_explode2);

#define load_ent(id) do { if (!native.try_load_image(DrsId::ent_##id, img_##id, synth)) img_##id.load(pal.get(), drs_graphics->open_slp(DrsId::ent_##id), 0, 0, DrsId::ent_##id); } while (0)
		load_ent(berries);
#undef load_ent

		load_gif(gif_gold);
		load_gif(gif_stone);
		load_gif(gif_fish);
		load_gif(gif_fish_shore);

#define load_img(id) do { if (!native.try_load_image(DrsId::ent_##id, img_##id, synth)) img_##id.load(pal.get(), drs_graphics->open_slp(DrsId::ent_##id), 0, 0, DrsId::ent_##id); } while (0)

		load_img(desert_tree1);
		load_img(desert_tree2);
		load_img(desert_tree3);
		load_img(desert_tree4);

		load_img(grass_tree1);
		load_img(grass_tree2);
		load_img(grass_tree3);
		load_img(grass_tree4);

		if (!native.try_load_image(DrsId::bld_debris, img_bld_debris, synth))
			img_bld_debris.load(pal.get(), drs_graphics->open_slp(DrsId::bld_debris), 0, 0, DrsId::bld_debris);
#undef load_gif
		load_img(dead_tree1);
		load_img(dead_tree2);
		load_img(decay_tree);
#undef load_img

		// Auto-derive any missing 50x50 unit/building/tech icon sheets directly from loaded world sprites!
		if (!has_unit_icons || !has_tech_icons || !has_bld_icons[0] || !has_bld_icons[1] || !has_bld_icons[2] || !has_bld_icons[3] || (has_native && !has_bld_icons[4])) {
			std::map<DrsId, Animation*> anim_ptrs = {
				{DrsId::gif_villager_stand, &gif_villager_stand},
				{DrsId::gif_worker_wood_stand, &gif_worker_wood_stand},
				{DrsId::gif_worker_miner_stand, &gif_worker_miner_stand},
				{DrsId::gif_worker_fish_stand, &gif_worker_fish_stand},
				{DrsId::gif_melee1_stand, &gif_melee1_stand},
				{DrsId::gif_priest_stand, &gif_priest_stand},
				{DrsId::gif_gold, &gif_gold},
				{DrsId::gif_stone, &gif_stone},
				{DrsId::gif_fish, &gif_fish},
				{DrsId::gif_fish_shore, &gif_fish_shore},
			};
			for (auto &kv : extra_anims)
				anim_ptrs[(DrsId)kv.first] = &kv.second;
			std::map<DrsId, Image*> img_ptrs = {
				{DrsId::ent_berries, &img_berries},
				{DrsId::ent_grass_tree1, &img_grass_tree1},
				{DrsId::ent_desert_tree1, &img_desert_tree1},
			};
			native.derive_missing_icons(anim_ptrs, img_ptrs, gif_building_icons, has_bld_icons, gif_unit_icons, has_unit_icons, gif_tech_icons, has_tech_icons);
		}
	}

	info.next("Packing graphics");
	{
		ZoneScopedN("pack");

		drs_ids[DrsId::img_editor] = p.add_img(0, 0, img_dialog_editor.surface.get(), img_dialog_editor.pixel_scale);

		std::map<std::string, ImageSet> packed_cache;
		auto pack_gif = [&](Animation &a, DrsId id) {
			std::string key = native.canonical_anim_key(id);
			if (!key.empty()) {
				auto it = packed_cache.find(key);
				if (it != packed_cache.end()) {
					drs_gifs[id] = it->second;
					return;
				}
			}
			add_gifs(p, a, id);
			if (!key.empty())
				packed_cache[key] = drs_gifs[id];
		};

#define gif(id) pack_gif(id, DrsId::id)
		add_gifs(p, gif_cursors, DrsId::gif_cursors);
		add_gifs(p, gif_menu_btn_small0, DrsId::gif_menu_btn_small0);
		add_gifs(p, gif_menu_btn_medium0, DrsId::gif_menu_btn_medium0);
		add_gifs(p, gif_menubar0, DrsId::gif_menubar0);
		for (int culture = 0; culture < 5; ++culture)
			if (has_bld_icons[culture])
				add_gifs(p, gif_building_icons[culture], (DrsId)(50704 + culture));
		gif(gif_task_icons);
		gif(gif_tech_icons);
		gif(gif_unit_icons);
		gif(gif_hpbar);

		add_gifs(p, trn_water_desert, DrsId::trn_water_desert);
		add_gifs(p, trn_desert_overlay, DrsId::trn_desert_overlay);
		add_gifs(p, trn_water_overlay, DrsId::trn_water_overlay);

		add_gifs(p, trn_desert, DrsId::trn_desert);
		add_gifs(p, trn_grass, DrsId::trn_grass);
		add_gifs(p, trn_water, DrsId::trn_water);
		add_gifs(p, trn_deepwater, DrsId::trn_deepwater);

		gif(gif_bld_fire1);
		gif(gif_bld_fire2);
		gif(gif_bld_fire3);

		add_gifs(p, gif_bird1, DrsId::gif_bird1);
		add_gifs(p, gif_bird1_glide, DrsId::gif_bird1_glide);
		add_gifs(p, gif_bird2, DrsId::gif_bird2);
		add_gifs(p, gif_bird2_glide, DrsId::gif_bird2_glide);

		add_gifs(p, gif_villager_stand, DrsId::gif_villager_stand);
		add_gifs(p, gif_villager_build_stand, DrsId::gif_villager_build_stand);
		add_gifs(p, gif_villager_build, DrsId::gif_villager_build);
		add_gifs(p, gif_villager_build_move, DrsId::gif_villager_build_move);
		add_gifs(p, gif_villager_move, DrsId::gif_villager_move);
		add_gifs(p, gif_villager_attack, DrsId::gif_villager_attack);
		add_gifs(p, gif_villager_die1, DrsId::gif_villager_die1);
		add_gifs(p, gif_villager_die2, DrsId::gif_villager_die2);
		add_gifs(p, gif_villager_decay, DrsId::gif_villager_decay);

		gif(gif_worker_wood_stand);
		gif(gif_worker_wood_move);
		gif(gif_worker_wood_attack1);
		gif(gif_worker_wood_attack2);
		gif(gif_worker_wood_die);
		gif(gif_worker_wood_decay);

		gif(gif_worker_miner_stand);
		gif(gif_worker_miner_move);
		gif(gif_worker_miner_attack);
		gif(gif_worker_miner_die);
		gif(gif_worker_miner_decay);

		gif(gif_worker_berries_attack);

		gif(gif_worker_fish_stand);
		gif(gif_worker_fish_move);
		gif(gif_worker_fish_attack);
		gif(gif_worker_fish_die);
		gif(gif_worker_fish_decay);

		pack_gif(gif_melee1_stand, DrsId::gif_melee1_stand);
		pack_gif(gif_melee1_move, DrsId::gif_melee1_move);
		pack_gif(gif_melee1_attack, DrsId::gif_melee1_attack);
		pack_gif(gif_melee1_die, DrsId::gif_melee1_die);
		pack_gif(gif_melee1_decay, DrsId::gif_melee1_decay);

		pack_gif(gif_priest_stand, DrsId::gif_priest_stand);
		pack_gif(gif_priest_move, DrsId::gif_priest_move);
		pack_gif(gif_priest_attack, DrsId::gif_priest_attack);
		pack_gif(gif_priest_die, DrsId::gif_priest_die);
		pack_gif(gif_priest_decay, DrsId::gif_priest_decay);
		for (auto &kv : extra_anims)
			pack_gif(kv.second, (DrsId)kv.first);

		gif(gif_moveto);
		gif(gif_explode1);
		gif(gif_explode2);

		drs_ids[DrsId::img_dialog0] = p.add_img(0, 0, img_dialog0.surface.get(), img_dialog0.pixel_scale);
		drs_ids[DrsId::bld_debris] = p.add_img(img_bld_debris.hotspot_x, img_bld_debris.hotspot_y, img_bld_debris.surface.get(), img_bld_debris.mask, img_bld_debris.pixel_scale);
#define img(id) drs_ids[DrsId::ent_ ##id] = p.add_img(img_ ##id .hotspot_x, img_ ##id .hotspot_y, img_ ##id .surface.get(), img_ ##id .mask, img_ ##id .pixel_scale)
		img(berries);

		gif(gif_gold);
		gif(gif_stone);
		gif(gif_fish);
		gif(gif_fish_shore);

		img(desert_tree1);
		img(desert_tree2);
		img(desert_tree3);
		img(desert_tree4);
		img(grass_tree1);
		img(grass_tree2);
		img(grass_tree3);
		img(grass_tree4);

		img(dead_tree1);
		img(dead_tree2);
		img(decay_tree);
#undef img
#undef gif

		// pack images
		GLint size = std::min(16384, eng.gl().max_texture_size);
		ts_ui = p.collect(size, size);
	}

#define sfx(id) do { if (!native.try_load_sfx(eng.sfx, SfxId:: id, DrsId:: sfx_ ## id, synth)) eng.sfx.load_sfx(SfxId:: id, drs_ui->open_wav(DrsId:: sfx_ ## id)); } while (0)
	sfx(ui_click);
	sfx(hud_click);
	sfx(chat);
	sfx(gameover_victory);
	sfx(gameover_defeat);
	sfx(queue_error);
#undef sfx
}

void Assets::add_gifs(gfx::ImagePacker &p, Animation &a, DrsId id) {
	ImageSet gifs;

	for (unsigned i = 0; i < a.all_count; ++i) {
		Image &img = a.images[i];
		gifs.imgs.emplace_back(p.add_img(img.hotspot_x, img.hotspot_y, img.surface.get(), img.mask, img.pixel_scale));
	}

	gifs.dynamic = a.dynamic;
	drs_gifs[id] = gifs;
}

void Assets::load_audio(Engine &eng, UI_TaskInfo &info) {
	ZoneScoped;
	const bool has_legacy = NativeAssetAdapter::has_legacy_drs(path);
	NativeAssetAdapter native(path, has_legacy);
	const bool synth = !has_legacy;

	info.next("Load chat audio");

	for (unsigned i = 0; i < (unsigned)TauntId::max; ++i) {
		if (native.try_load_taunt(eng.sfx, (TauntId)i, i + 1, synth))
			continue;

		char buf[8];
		snprintf(buf, sizeof buf, "%03d.wav", i + 1);

		std::string fname(path + "/sound/Taunt" + buf);

		// NOTE unix is case sensitive and some taunts have different casing...
#if __unix__
		if (i == 11 || i == 12 || i == 13)
			fname = path + "/sound/taunt" + buf;
		else if (i == 7 || i == 8 || i == 10 || i == 15 || i == 16 || i == 17)
			fname = path + "/sound/TAUNT" + buf;
#endif

		eng.sfx.load_taunt((TauntId)i, fname.c_str());
	}

	info.next("Load game audio");

	std::unique_ptr<DRS> drs_sounds;
	if (has_legacy) {
		drs_sounds = std::make_unique<DRS>(path + "/data/sounds.drs");
		if (std::string exp_root = find_expansion_root(path); !exp_root.empty())
			drs_sounds->set_overlay(exp_root + "/data2/Sounds.drs");
	}

	if (!native.try_load_taunt(eng.sfx, TauntId::max, 999, false)) {
		if (has_legacy)
			eng.sfx.load_taunt(TauntId::max, drs_sounds->open_wav(DrsId::sfx_priest_convert2));
		else
			native.try_load_taunt(eng.sfx, TauntId::max, 999, true);
	}

#define sfx(id) do { if (!native.try_load_sfx(eng.sfx, SfxId:: id, DrsId:: sfx_ ## id, synth)) eng.sfx.load_sfx(SfxId:: id, drs_sounds->open_wav(DrsId:: sfx_ ## id)); } while (0)
	sfx(towncenter);
	sfx(barracks);
	sfx(bld_die1);
	sfx(bld_die2);
	sfx(bld_die3);

	sfx(villager1);
	sfx(villager2);
	sfx(villager3);
	sfx(villager4);
	sfx(villager5);
	sfx(villager6);
	sfx(villager7);

	sfx(villager_die1);
	sfx(villager_die2);
	sfx(villager_die3);
	sfx(villager_die4);
	sfx(villager_die5);
	sfx(villager_die6);
	sfx(villager_die7);
	sfx(villager_die8);
	sfx(villager_die9);
	sfx(villager_die10);

	sfx(villager_attack1);
	sfx(villager_attack2);
	sfx(villager_attack3);
	sfx(villager_attack4);
	sfx(villager_spawn);
	sfx(worker_wood_attack);
	sfx(worker_miner_attack);
	sfx(worker_berries_attack);

	sfx(melee_spawn);
	sfx(melee_attack1);
	sfx(melee_attack2);
	sfx(melee_attack3);
	sfx(melee_attack4);

	sfx(archer_attack1);
	sfx(archer_attack2);
	sfx(archer_attack3);
	sfx(archer_attack4);

	sfx(cavalry_attack1);
	sfx(cavalry_attack2);
	sfx(elephant_attack);

	sfx(siege_attack1);
	sfx(siege_attack2);
	sfx(siege_attack3);

	sfx(ship_attack);

	sfx(player_resign);

	sfx(priest);
	sfx(priest_attack1);
	sfx(priest_attack2);
#undef sfx

	native.load_audio_manifest(eng.sfx);
	native.configure_music(eng.sfx);
}

void Assets::load_str(Engine &eng, UI_TaskInfo &info) {
	ZoneScoped;
	info.next("Load localisation data");

	const bool has_legacy = NativeAssetAdapter::has_legacy_drs(path);
	NativeAssetAdapter native(path, has_legacy);

	bool loaded_pe = false;
	if (has_legacy) {
		try {
			io::PE pe(path + "/language.dll");
			if ((unsigned)pe.type() >= (unsigned)PE_Type::peopt) {
				old_lang.load(pe);
				loaded_pe = true;
			}
		} catch (...) {
		}
	}

	if (!loaded_pe) {
		native.load_strings(old_lang, true);
		return;
	}

	// Overlay Rise of Rome strings & civs if available
	std::string exp_root = find_expansion_root(path);
	bool loaded_exp = false;
	if (!exp_root.empty()) {
		for (const char *dll_name : { "/LANGUA_1.DLL", "/languagex.dll" }) {
			try {
				io::PE pex(exp_root + dll_name);
				if ((unsigned)pex.type() >= (unsigned)PE_Type::peopt) {
					old_lang.load_expansion(pex);
					loaded_exp = true;
					break;
				}
			} catch (...) {
			}
		}
	}
	if (!loaded_exp)
		old_lang.ensure_ror_civs();
	native.load_strings(old_lang, false);
}

const ImageRef &Assets::at(DrsId id) const {
	ImageRef r(drs_ids.at(id), SDL_Rect{ 0, 0, 0, 0 }, NULL, 0, 0);

	auto it = ts_ui.imgs.find(r);

	if (it == ts_ui.imgs.end())
		throw std::runtime_error("bad id");

	return *it;
}

const ImageRef &Assets::at(IdPoolRef ref) const {
	ImageRef r(ref, SDL_Rect{ 0, 0, 0, 0 }, NULL, 0, 0);

	auto it = ts_ui.imgs.find(r);

	if (it == ts_ui.imgs.end())
		throw std::runtime_error("bad ref");

	return *it;
}

const ImageSet &Assets::anim_at(DrsId id) const {
	auto it = drs_gifs.find(id);

	if (it == drs_gifs.end())
		throw std::runtime_error("bad id");

	return it->second;
}

}
