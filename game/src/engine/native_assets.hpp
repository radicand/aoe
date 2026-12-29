#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include <SDL3/SDL_surface.h>

#include "assets.hpp"
#include "audio.hpp"
#include "../legacy/legacy.hpp"

namespace aoe {

/**
 * Modern Native Asset Loader Adapter.
 *
 * Allows running 100% standalone from a native asset directory (PNG sprite sheets/grids,
 * manifest.ini, strings.ini, WAV/MID audio) OR overlaying native assets atop retail DRS data,
 * while minimizing AI creative generation work via:
 *  - Multi-pose / multi-entity sprite sheet grid slicing & aliasing from single images
 *  - HD pixel_scale support (e.g. 2x crisp textures mapped to 1x logical world/HUD dimensions)
 *  - Automatic 9-player recoloring from single-image magenta (#FF00FF) ramps or _mask.png
 *  - Full 262-frame isometric terrain, hill-slope, shore, & border synthesis from 1 2x2 texture grid
 *  - Automatic 50x50 unit & building HUD icon derivation from world sprites (0 extra art calls)
 *  - Merged single-layer buildings + cultural tint fallbacks + procedural construction/UI/SFX fallbacks
 */
class NativeAssetAdapter final {
public:
	using SectionMap = std::map<std::string, std::map<std::string, std::string>>;

	std::string root;
	bool active = false;
	bool standalone = false;
	SectionMap manifest;
	std::map<std::string, gfx::Surface> png_cache;

	NativeAssetAdapter(const std::string &primary_path, bool has_legacy_drs);

	static bool has_legacy_drs(const std::string &dir);
	static bool has_native_pack(const std::string &dir);
	static gfx::Surface load_png_file(const std::string &path);

	/** Try loading a background image + 6 bevel border colors natively. */
	bool try_load_background(io::DrsId id, gfx::Image &out_img, BackgroundColors &out_cols, bool synthesize_if_missing);

	/** Try loading a single-frame static image natively. */
	bool try_load_image(io::DrsId id, gfx::Image &out_img, bool synthesize_if_missing);

	/** Try loading a multi-frame / player-colored animation natively. */
	bool try_load_animation(io::DrsId id, Animation &out_anim, bool synthesize_if_missing);

	/** Canonical deduplication key for native animations sharing the same sprite sheet & synthesized action. */
	std::string canonical_anim_key(io::DrsId id) const;

	/** Synthesize or load all 7 terrain & border sets from terrain/atlas.png (or 4 flat PNGs / procedural). */
	bool load_terrain_sets(
		Animation &trn_desert,
		Animation &trn_grass,
		Animation &trn_water,
		Animation &trn_deepwater,
		Animation &trn_water_desert,
		Animation &trn_desert_overlay,
		Animation &trn_water_overlay,
		bool force_if_no_files
	);

	/** Auto-derive 50x50 unit/building/tech icon sheets from already-loaded world sprites when not explicitly supplied. */
	void derive_missing_icons(
		const std::map<io::DrsId, Animation*> &loaded_anims,
		const std::map<io::DrsId, gfx::Image*> &loaded_imgs,
		Animation (&building_icons)[5],
		bool (&has_bld_icons)[5],
		Animation &unit_icons,
		bool &has_unit_icons,
		Animation &tech_icons,
		bool &has_tech_icons
	);

	/** Load built-in English strings + 16 civs and apply optional strings.ini overrides. */
	void load_strings(io::LanguageData &lang, bool populate_defaults);

	/** Load native WAV/OGG/MID overrides (and synthesize clean PCM foley clips for missing SFX/taunts in standalone mode). */
	bool try_load_sfx(Audio &audio, SfxId sfx_id, io::DrsId drs_id, bool synthesize_if_missing);
	bool try_load_taunt(Audio &audio, TauntId taunt_id, unsigned index_1based, bool synthesize_if_missing);
	void load_audio_manifest(Audio &audio);
	void configure_music(Audio &audio);

private:
	SDL_Surface *load_cached_png(const std::string &rel_path);
	const std::map<std::string, std::string> *find_spec(int id, const char *prefix, int depth = 0) const;
};

}
