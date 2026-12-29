#include "audio.hpp"

#define STB_VORBIS_HEADER_ONLY
#include "../external/stb_vorbis.c"
#define TSF_IMPLEMENTATION
#include "../external/tsf.h"
#define TML_IMPLEMENTATION
#include "../external/tml.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <unordered_map>

#include "../debug.hpp"
#include "ini.hpp"

#define SAMPLING_FREQ 48000
#define NUM_CHANNELS 2
#define NUM_SFX_CHANNELS 32

#pragma clang diagnostic ignored "-Wswitch"

namespace aoe {

static const double exp_base = 5.0;

static const std::map<SfxId, SfxPriority> prios = {
	{SfxId::gameover_defeat, SfxPriority::high},
	{SfxId::gameover_victory, SfxPriority::high},
	{SfxId::age_advance, SfxPriority::high},
	{SfxId::research_complete, SfxPriority::high},
	{SfxId::wonder_started, SfxPriority::high},
	{SfxId::wonder_completed, SfxPriority::high},
	{SfxId::wonder_destroyed, SfxPriority::high},
	{SfxId::conversion_warn, SfxPriority::high},
	{SfxId::conversion_done, SfxPriority::high},
	{SfxId::player_resign, SfxPriority::high},
	{SfxId::tribute, SfxPriority::high},
	{SfxId::invalid_select, SfxPriority::high},
	{SfxId::queue_error, SfxPriority::high},
	{SfxId::ui_click, SfxPriority::high},
	{SfxId::hud_click, SfxPriority::high},
	{SfxId::chat, SfxPriority::high},

	{SfxId::building_complete, SfxPriority::medium},
	{SfxId::farm_expired, SfxPriority::medium},
	{SfxId::towncenter, SfxPriority::medium},
	{SfxId::barracks, SfxPriority::medium},
	{SfxId::bld_house, SfxPriority::medium},
	{SfxId::bld_granary, SfxPriority::medium},
	{SfxId::bld_storage, SfxPriority::medium},
	{SfxId::bld_dock, SfxPriority::medium},
	{SfxId::bld_market, SfxPriority::medium},
	{SfxId::bld_farm, SfxPriority::medium},
	{SfxId::bld_archery, SfxPriority::medium},
	{SfxId::bld_stable, SfxPriority::medium},
	{SfxId::bld_academy, SfxPriority::medium},
	{SfxId::bld_siege, SfxPriority::medium},
	{SfxId::bld_temple, SfxPriority::medium},
	{SfxId::bld_gov, SfxPriority::medium},
	{SfxId::bld_tower, SfxPriority::medium},
	{SfxId::bld_wall, SfxPriority::medium},
	{SfxId::bld_wonder, SfxPriority::medium},
	{SfxId::bld_foundation, SfxPriority::medium},

	{SfxId::villager_random, SfxPriority::medium},
	{SfxId::priest, SfxPriority::medium},
	{SfxId::military_select, SfxPriority::medium},
	{SfxId::archer_select, SfxPriority::medium},
	{SfxId::cavalry_select, SfxPriority::medium},
	{SfxId::elephant_select, SfxPriority::medium},
	{SfxId::siege_select, SfxPriority::medium},
	{SfxId::ship_select, SfxPriority::medium},

	{SfxId::villager_move, SfxPriority::medium},
	{SfxId::military_move, SfxPriority::medium},
	{SfxId::archer_move, SfxPriority::medium},
	{SfxId::cavalry_move, SfxPriority::medium},
	{SfxId::elephant_move, SfxPriority::medium},
	{SfxId::priest_move, SfxPriority::medium},
	{SfxId::siege_move, SfxPriority::medium},
	{SfxId::ship_move, SfxPriority::medium},

	{SfxId::melee_spawn, SfxPriority::medium},
	{SfxId::villager_spawn, SfxPriority::medium},
	{SfxId::archer_spawn, SfxPriority::medium},
	{SfxId::cavalry_spawn, SfxPriority::medium},
	{SfxId::elephant_spawn, SfxPriority::medium},
	{SfxId::siege_spawn, SfxPriority::medium},
	{SfxId::ship_spawn, SfxPriority::medium},
	{SfxId::priest_spawn, SfxPriority::medium},

	{SfxId::worker_wood_attack, SfxPriority::medium},
	{SfxId::worker_miner_attack, SfxPriority::medium},
	{SfxId::worker_berries_attack, SfxPriority::medium},
	{SfxId::worker_build, SfxPriority::medium},
	{SfxId::worker_farm, SfxPriority::medium},
	{SfxId::worker_fish, SfxPriority::medium},
	{SfxId::worker_hunt, SfxPriority::medium},

	{SfxId::villager1, SfxPriority::medium},
	{SfxId::villager2, SfxPriority::medium},
	{SfxId::villager3, SfxPriority::medium},
	{SfxId::villager4, SfxPriority::medium},
	{SfxId::villager5, SfxPriority::medium},
	{SfxId::villager6, SfxPriority::medium},
	{SfxId::villager7, SfxPriority::medium},

	{SfxId::priest_attack_random, SfxPriority::medium},
	{SfxId::priest_attack1, SfxPriority::medium},
	{SfxId::priest_attack2, SfxPriority::medium},
	{SfxId::villager_attack_random, SfxPriority::medium},
	{SfxId::villager_attack1, SfxPriority::medium},
	{SfxId::villager_attack2, SfxPriority::medium},
	{SfxId::villager_attack3, SfxPriority::medium},
	{SfxId::villager_attack4, SfxPriority::medium},
	{SfxId::melee_attack_random, SfxPriority::medium},
	{SfxId::melee_attack1, SfxPriority::medium},
	{SfxId::melee_attack2, SfxPriority::medium},
	{SfxId::melee_attack3, SfxPriority::medium},
	{SfxId::melee_attack4, SfxPriority::medium},
	{SfxId::archer_attack_random, SfxPriority::medium},
	{SfxId::archer_attack1, SfxPriority::medium},
	{SfxId::archer_attack2, SfxPriority::medium},
	{SfxId::archer_attack3, SfxPriority::medium},
	{SfxId::archer_attack4, SfxPriority::medium},
	{SfxId::cavalry_attack_random, SfxPriority::medium},
	{SfxId::cavalry_attack1, SfxPriority::medium},
	{SfxId::cavalry_attack2, SfxPriority::medium},
	{SfxId::elephant_attack, SfxPriority::medium},
	{SfxId::siege_attack_random, SfxPriority::medium},
	{SfxId::siege_attack1, SfxPriority::medium},
	{SfxId::siege_attack2, SfxPriority::medium},
	{SfxId::siege_attack3, SfxPriority::medium},
	{SfxId::catapult_attack, SfxPriority::medium},
	{SfxId::ballista_attack, SfxPriority::medium},
	{SfxId::boulder_hit, SfxPriority::medium},
	{SfxId::lion_attack, SfxPriority::medium},
	{SfxId::gator_attack, SfxPriority::medium},
	{SfxId::ship_attack, SfxPriority::medium},

	{SfxId::villager_die_random, SfxPriority::medium},
	{SfxId::villager_die1, SfxPriority::medium},
	{SfxId::villager_die2, SfxPriority::medium},
	{SfxId::villager_die3, SfxPriority::medium},
	{SfxId::villager_die4, SfxPriority::medium},
	{SfxId::villager_die5, SfxPriority::medium},
	{SfxId::villager_die6, SfxPriority::medium},
	{SfxId::villager_die7, SfxPriority::medium},
	{SfxId::villager_die8, SfxPriority::medium},
	{SfxId::villager_die9, SfxPriority::medium},
	{SfxId::villager_die10, SfxPriority::medium},
	{SfxId::cavalry_die, SfxPriority::medium},
	{SfxId::elephant_die, SfxPriority::medium},
	{SfxId::animal_die, SfxPriority::medium},
	{SfxId::siege_die, SfxPriority::medium},
	{SfxId::ship_die, SfxPriority::medium},
	{SfxId::bld_die_random, SfxPriority::medium},
	{SfxId::bld_die1, SfxPriority::medium},
	{SfxId::bld_die2, SfxPriority::medium},
	{SfxId::bld_die3, SfxPriority::medium},

	{SfxId::amb_water, SfxPriority::low},
	{SfxId::amb_forest, SfxPriority::low},
	{SfxId::amb_wind, SfxPriority::low},
};

void StereoReverb::Comb::init(size_t len, float fb, float damp) {
	buf.assign(std::max<size_t>(16, len), 0.0f);
	pos = 0;
	filter_store = 0.0f;
	feedback = fb;
	damp1 = damp;
	damp2 = 1.0f - damp;
}

void StereoReverb::Comb::clear() {
	std::fill(buf.begin(), buf.end(), 0.0f);
	pos = 0;
	filter_store = 0.0f;
}

inline float StereoReverb::Comb::process(float in) noexcept {
	float out = buf[pos];
	filter_store = out * damp2 + filter_store * damp1;
	buf[pos] = in + filter_store * feedback;
	if (++pos >= buf.size())
		pos = 0;
	return out;
}

void StereoReverb::Allpass::init(size_t len) {
	buf.assign(std::max<size_t>(16, len), 0.0f);
	pos = 0;
	feedback = 0.5f;
}

void StereoReverb::Allpass::clear() {
	std::fill(buf.begin(), buf.end(), 0.0f);
	pos = 0;
}

inline float StereoReverb::Allpass::process(float in) noexcept {
	float bufout = buf[pos];
	float out = -in + bufout;
	buf[pos] = in + bufout * feedback;
	if (++pos >= buf.size())
		pos = 0;
	return out;
}

void StereoReverb::init(int sample_rate) {
	double scale = std::max(8000, sample_rate) / 44100.0;
	static constexpr int k_combs[4] = {1116, 1188, 1277, 1356};
	static constexpr int k_allpass[2] = {556, 441};
	constexpr int stereo_spread = 23;
	for (int i = 0; i < 4; ++i) {
		comb_l[i].init((size_t)std::lround(k_combs[i] * scale), 0.81f, 0.34f);
		comb_r[i].init((size_t)std::lround((k_combs[i] + stereo_spread) * scale), 0.81f, 0.34f);
	}
	for (int i = 0; i < 2; ++i) {
		allpass_l[i].init((size_t)std::lround(k_allpass[i] * scale));
		allpass_r[i].init((size_t)std::lround((k_allpass[i] + stereo_spread) * scale));
	}
	wet = 0.24f;
	dry = 0.94f;
	initialized = true;
}

void StereoReverb::clear() {
	if (!initialized)
		return;
	for (int i = 0; i < 4; ++i) {
		comb_l[i].clear();
		comb_r[i].clear();
	}
	for (int i = 0; i < 2; ++i) {
		allpass_l[i].clear();
		allpass_r[i].clear();
	}
}

static inline float soft_clip(float x) noexcept {
	if (x > 0.85f)
		return 0.85f + 0.15f * std::tanh((x - 0.85f) / 0.15f);
	if (x < -0.85f)
		return -0.85f + 0.15f * std::tanh((x + 0.85f) / 0.15f);
	return x;
}

void StereoReverb::process_stereo(float *interleaved, int frames) noexcept {
	if (!initialized || frames <= 0)
		return;
	for (int i = 0; i < frames; ++i) {
		float in_l = interleaved[i * 2];
		float in_r = interleaved[i * 2 + 1];
		float mono_in = (in_l + in_r) * 0.015f;
		float out_l = 0.0f, out_r = 0.0f;
		for (int c = 0; c < 4; ++c) {
			out_l += comb_l[c].process(mono_in);
			out_r += comb_r[c].process(mono_in);
		}
		for (int a = 0; a < 2; ++a) {
			out_l = allpass_l[a].process(out_l);
			out_r = allpass_r[a].process(out_r);
		}
		interleaved[i * 2]     = soft_clip(in_l * dry + out_l * wet);
		interleaved[i * 2 + 1] = soft_clip(in_r * dry + out_r * wet);
	}
}

static inline float exponential_to_gain(double y) {
	y = std::clamp(y, 0.0, 1.0);
	double x = log(y * (exp_base - 1.0) + 1.0) / log(exp_base);
	return (float)std::clamp(x, 0.0, 1.0);
}

static bool ends_with_ci(const std::string &s, const char *suffix) {
	size_t n = strlen(suffix);
	if (s.size() < n)
		return false;
	for (size_t i = 0; i < n; ++i) {
		if (std::tolower((unsigned char)s[s.size() - n + i]) != std::tolower((unsigned char)suffix[i]))
			return false;
	}
	return true;
}

static bool file_exists_bin(const std::string &path) {
	std::ifstream in(path, std::ios::binary);
	return in.good();
}

static bool load_clip_from_memory(const void *data, size_t size, WavClip &out, std::string &err) {
	if (!data || size < 12) {
		err = "empty or truncated audio buffer";
		return false;
	}

	const uint8_t *bytes = static_cast<const uint8_t*>(data);
	if (std::memcmp(bytes, "OggS", 4) == 0) {
		int ch = 0, rate = 0;
		short *pcm = nullptr;
		int frames = stb_vorbis_decode_memory(bytes, (int)size, &ch, &rate, &pcm);
		if (frames <= 0 || !pcm || ch <= 0 || rate <= 0) {
			if (pcm)
				free(pcm);
			err = "stb_vorbis_decode_memory failed";
			return false;
		}
		int out_ch = std::min(2, ch);
		out.freq = rate;
		out.channels = out_ch;
		out.samples.resize((size_t)frames * (size_t)out_ch);
		for (int f = 0; f < frames; ++f) {
			for (int c = 0; c < out_ch; ++c)
				out.samples[(size_t)f * out_ch + c] = pcm[(size_t)f * ch + c] / 32768.0f;
		}
		free(pcm);
		return true;
	}

	SDL_IOStream *io = SDL_IOFromConstMem(data, size);
	if (!io) {
		err = SDL_GetError();
		return false;
	}
	SDL_AudioSpec spec{};
	Uint8 *buf = nullptr;
	Uint32 len = 0;
	if (!SDL_LoadWAV_IO(io, true, &spec, &buf, &len)) {
		err = SDL_GetError();
		return false;
	}

	int out_ch = std::clamp(spec.channels, 1, 2);
	SDL_AudioSpec dst_spec{ SDL_AUDIO_F32, out_ch, spec.freq };
	Uint8 *cvt_buf = nullptr;
	int cvt_len = 0;
	if (!SDL_ConvertAudioSamples(&spec, buf, (int)len, &dst_spec, &cvt_buf, &cvt_len)) {
		err = SDL_GetError();
		SDL_free(buf);
		return false;
	}
	SDL_free(buf);

	size_t n_floats = (size_t)cvt_len / sizeof(float);
	const float *fptr = reinterpret_cast<const float*>(cvt_buf);
	out.freq = spec.freq;
	out.channels = out_ch;
	out.samples.assign(fptr, fptr + n_floats);
	SDL_free(cvt_buf);
	return true;
}

static bool load_clip_from_file(const char *path, WavClip &out, std::string &err) {
	if (!path || !*path) {
		err = "empty path";
		return false;
	}
	std::ifstream f(path, std::ios::binary | std::ios::ate);
	if (!f.good()) {
		err = "cannot open file";
		return false;
	}
	std::streamsize sz = f.tellg();
	if (sz <= 0) {
		err = "empty file";
		return false;
	}
	f.seekg(0, std::ios::beg);
	std::vector<uint8_t> buf((size_t)sz);
	if (!f.read(reinterpret_cast<char*>(buf.data()), sz)) {
		err = "file read failed";
		return false;
	}
	return load_clip_from_memory(buf.data(), buf.size(), out, err);
}

static void init_default_sfx_fallbacks(std::map<SfxId, SfxBank> &sfx) {
	auto set_fb = [&](SfxId id, SfxId fb, float jitter = 0.04f, Uint64 cd_ms = 35) {
		SfxBank &b = sfx[id];
		b.fallback = fb;
		if (b.pitch_jitter == 0.0f)
			b.pitch_jitter = jitter;
		if (b.cooldown_ms == 0)
			b.cooldown_ms = cd_ms;
	};

	// Add natural micro-variation and anti-stacking cooldowns to core combat & gathering SFX
	for (SfxId id : {
		SfxId::worker_wood_attack, SfxId::worker_miner_attack, SfxId::worker_berries_attack,
		SfxId::villager_attack1, SfxId::villager_attack2, SfxId::villager_attack3, SfxId::villager_attack4,
		SfxId::melee_attack1, SfxId::melee_attack2, SfxId::melee_attack3, SfxId::melee_attack4,
		SfxId::archer_attack1, SfxId::archer_attack2, SfxId::archer_attack3, SfxId::archer_attack4,
		SfxId::cavalry_attack1, SfxId::cavalry_attack2, SfxId::elephant_attack,
		SfxId::siege_attack1, SfxId::siege_attack2, SfxId::siege_attack3, SfxId::ship_attack
	}) {
		sfx[id].pitch_jitter = 0.06f;
		sfx[id].cooldown_ms = 50;
	}

	set_fb(SfxId::age_advance, SfxId::gameover_victory, 0.0f, 250);
	set_fb(SfxId::research_complete, SfxId::age_advance, 0.0f, 150);
	set_fb(SfxId::building_complete, SfxId::hud_click, 0.02f, 100);
	set_fb(SfxId::farm_expired, SfxId::bld_die1, 0.04f, 150);
	set_fb(SfxId::conversion_warn, SfxId::priest_attack2, 0.0f, 250);
	set_fb(SfxId::conversion_done, SfxId::priest_attack1, 0.0f, 200);
	set_fb(SfxId::wonder_started, SfxId::age_advance, 0.0f, 300);
	set_fb(SfxId::wonder_completed, SfxId::gameover_victory, 0.0f, 300);
	set_fb(SfxId::wonder_destroyed, SfxId::bld_die1, 0.0f, 300);
	set_fb(SfxId::tribute, SfxId::chat, 0.0f, 100);

	set_fb(SfxId::bld_house, SfxId::towncenter, 0.03f, 80);
	set_fb(SfxId::bld_granary, SfxId::towncenter, 0.03f, 80);
	set_fb(SfxId::bld_storage, SfxId::worker_miner_attack, 0.02f, 80);
	set_fb(SfxId::bld_dock, SfxId::towncenter, 0.02f, 80);
	set_fb(SfxId::bld_market, SfxId::towncenter, 0.02f, 80);
	set_fb(SfxId::bld_farm, SfxId::worker_berries_attack, 0.02f, 80);
	set_fb(SfxId::bld_archery, SfxId::archer_attack1, 0.02f, 80);
	set_fb(SfxId::bld_stable, SfxId::cavalry_attack1, 0.02f, 80);
	set_fb(SfxId::bld_academy, SfxId::barracks, 0.02f, 80);
	set_fb(SfxId::bld_siege, SfxId::siege_attack1, 0.02f, 80);
	set_fb(SfxId::bld_temple, SfxId::priest, 0.0f, 80);
	set_fb(SfxId::bld_gov, SfxId::towncenter, 0.0f, 80);
	set_fb(SfxId::bld_tower, SfxId::barracks, 0.03f, 80);
	set_fb(SfxId::bld_wall, SfxId::hud_click, 0.02f, 80);
	set_fb(SfxId::bld_wonder, SfxId::age_advance, 0.0f, 120);
	set_fb(SfxId::bld_foundation, SfxId::worker_wood_attack, 0.04f, 80);

	set_fb(SfxId::worker_build, SfxId::worker_wood_attack, 0.07f, 70);
	set_fb(SfxId::worker_farm, SfxId::worker_berries_attack, 0.06f, 70);
	set_fb(SfxId::worker_fish, SfxId::worker_berries_attack, 0.06f, 70);
	set_fb(SfxId::worker_hunt, SfxId::archer_attack1, 0.06f, 70);

	set_fb(SfxId::military_select, SfxId::melee_spawn, 0.03f, 90);
	set_fb(SfxId::archer_select, SfxId::military_select, 0.03f, 90);
	set_fb(SfxId::cavalry_select, SfxId::cavalry_attack1, 0.03f, 90);
	set_fb(SfxId::elephant_select, SfxId::elephant_attack, 0.03f, 90);
	set_fb(SfxId::siege_select, SfxId::siege_attack1, 0.03f, 90);
	set_fb(SfxId::ship_select, SfxId::ship_attack, 0.03f, 90);

	set_fb(SfxId::villager_move, SfxId::villager1, 0.03f, 110);
	set_fb(SfxId::military_move, SfxId::military_select, 0.03f, 110);
	set_fb(SfxId::archer_move, SfxId::military_move, 0.03f, 110);
	set_fb(SfxId::cavalry_move, SfxId::cavalry_select, 0.04f, 110);
	set_fb(SfxId::elephant_move, SfxId::elephant_select, 0.04f, 110);
	set_fb(SfxId::priest_move, SfxId::priest, 0.02f, 110);
	set_fb(SfxId::siege_move, SfxId::siege_select, 0.04f, 110);
	set_fb(SfxId::ship_move, SfxId::ship_select, 0.04f, 110);

	set_fb(SfxId::archer_spawn, SfxId::melee_spawn, 0.02f, 90);
	set_fb(SfxId::cavalry_spawn, SfxId::cavalry_select, 0.02f, 90);
	set_fb(SfxId::elephant_spawn, SfxId::elephant_select, 0.02f, 90);
	set_fb(SfxId::siege_spawn, SfxId::siege_select, 0.02f, 90);
	set_fb(SfxId::ship_spawn, SfxId::ship_select, 0.02f, 90);
	set_fb(SfxId::priest_spawn, SfxId::priest, 0.0f, 90);

	set_fb(SfxId::catapult_attack, SfxId::siege_attack1, 0.05f, 60);
	set_fb(SfxId::ballista_attack, SfxId::siege_attack2, 0.05f, 60);
	set_fb(SfxId::boulder_hit, SfxId::bld_die1, 0.06f, 60);
	set_fb(SfxId::lion_attack, SfxId::villager_attack4, 0.07f, 70);
	set_fb(SfxId::gator_attack, SfxId::villager_attack4, 0.07f, 70);

	set_fb(SfxId::cavalry_die, SfxId::villager_die1, 0.05f, 70);
	set_fb(SfxId::elephant_die, SfxId::elephant_attack, 0.05f, 70);
	set_fb(SfxId::animal_die, SfxId::villager_attack4, 0.06f, 70);
	set_fb(SfxId::siege_die, SfxId::bld_die2, 0.05f, 70);
	set_fb(SfxId::ship_die, SfxId::bld_die3, 0.05f, 70);
}

Audio::Audio()
	: freq(0), channels(0), format(SDL_AUDIO_UNKNOWN), device(0)
	, m_music(), music_stream(nullptr)
	, midi_synth(nullptr), midi_head(nullptr), midi_cursor(nullptr), midi_msec(0.0), midi_reverb()
	, music_loaded(false), music_playing(false), music_is_pcm(false)
	, music_pcm(), music_pcm_frame(0), music_loops(0), soundfont_path()
	, enable_music(true), enable_sound(true)
	, music_vol(0.3f), sfx_vol(0.5f)
	, music_file(), playlist(), playlist_i(0), playlist_on(false)
	, m_mix(), sfx_channels(), play_seq(0), taunts(), sfx(), jukebox(), play_taunts(true)
{
	init_default_sfx_fallbacks(sfx);
}

Audio::~Audio() {
	shutdown();
}

void Audio::open(int chunksz) {
	open(SAMPLING_FREQ, SDL_AUDIO_F32, NUM_CHANNELS, chunksz);
}

void Audio::open(int freq, SDL_AudioFormat format, int channels, int /*chunksz*/) {
	if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
		throw std::runtime_error(std::string("SDL audio init failed: ") + SDL_GetError());

	SDL_AudioSpec spec{};
	spec.freq = freq;
	spec.format = format;
	spec.channels = channels;

	device = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec);
	if (!device)
		throw std::runtime_error(std::string("SDL_OpenAudioDevice failed: ") + SDL_GetError());

	SDL_AudioSpec dev_spec{};
	int sample_frames = 0;
	if (SDL_GetAudioDeviceFormat(device, &dev_spec, &sample_frames)) {
		this->freq = dev_spec.freq;
		this->channels = dev_spec.channels;
		this->format = dev_spec.format;
		printf("freq=%d, channels=%d, format=0x%X\n", dev_spec.freq, dev_spec.channels, (unsigned)dev_spec.format);
	} else {
		dev_spec = spec;
		this->freq = freq;
		this->channels = channels;
		this->format = format;
	}

	midi_reverb.init(SAMPLING_FREQ);

	if (const char *env_sf = std::getenv("SDL_SOUNDFONTS"); env_sf && env_sf[0] && file_exists_bin(env_sf)) {
		soundfont_path = env_sf;
	} else {
		static const char *default_sfs[] = {
			"assets/music/antiquity_gm.sf3",
			"assets/music/antiquity_gm.sf2",
			"/usr/share/sounds/sf3/default-GM.sf3",
			"/usr/share/sounds/sf2/FluidR3_GM.sf2",
			"/usr/share/sounds/sf2/default-GM.sf2",
			nullptr
		};
		for (int i = 0; default_sfs[i]; ++i) {
			if (file_exists_bin(default_sfs[i])) {
				soundfont_path = default_sfs[i];
				break;
			}
		}
	}

	// Music stream (stereo float32 at SAMPLING_FREQ)
	SDL_AudioSpec music_spec{ SDL_AUDIO_F32, NUM_CHANNELS, SAMPLING_FREQ };
	music_stream = SDL_CreateAudioStream(&music_spec, &dev_spec);
	if (music_stream) {
		SDL_SetAudioStreamGain(music_stream, exponential_to_gain(music_vol));
		SDL_SetAudioStreamGetCallback(music_stream, &Audio::music_callback, this);
		SDL_BindAudioStream(device, music_stream);
	}

	// Allocate SFX channel pool with priority groups
	int n_ch = std::max(NUM_SFX_CHANNELS, channels);
	int high_end = (int)(n_ch * 0.25);
	int med_end = (int)(n_ch * 0.80);
	sfx_channels.resize((size_t)n_ch);
	float gain = exponential_to_gain(sfx_vol);
	for (int i = 0; i < n_ch; ++i) {
		SfxChannel &ch = sfx_channels[(size_t)i];
		if (i < high_end)
			ch.prio = SfxPriority::high;
		else if (i < med_end)
			ch.prio = SfxPriority::medium;
		else
			ch.prio = SfxPriority::low;

		ch.stream = SDL_CreateAudioStream(&music_spec, &dev_spec);
		if (ch.stream) {
			SDL_SetAudioStreamGain(ch.stream, gain);
			SDL_BindAudioStream(device, ch.stream);
		}
	}

	SDL_ResumeAudioDevice(device);
}

void Audio::set_soundfont(const std::string &path) {
	if (path.empty() || !file_exists_bin(path))
		return;
	std::lock_guard<std::mutex> lk(m_music);
	if (soundfont_path == path && midi_synth)
		return;
	soundfont_path = path;
	if (midi_synth) {
		tsf_close(midi_synth);
		midi_synth = nullptr;
	}
	if (music_playing && !music_is_pcm) {
		if (!music_file.empty()) {
			std::string file = music_file;
			int loops = music_loops;
			if (!start_midi_locked(file.c_str(), loops)) {
				music_loaded = false;
				music_playing = false;
			}
		} else {
			ensure_soundfont_locked();
		}
	}
}

bool Audio::ensure_soundfont_locked() {
	if (midi_synth)
		return true;
	if (soundfont_path.empty() || !file_exists_bin(soundfont_path))
		return false;
	midi_synth = tsf_load_filename(soundfont_path.c_str());
	if (!midi_synth) {
		fprintf(stderr, "Audio: failed to load SoundFont: %s\n", soundfont_path.c_str());
		return false;
	}
	tsf_set_max_voices(midi_synth, 128);
	tsf_set_output(midi_synth, TSF_STEREO_INTERLEAVED, SAMPLING_FREQ, -2.5f);
	reset_midi_channels_locked();
	return true;
}

void Audio::reset_midi_channels_locked() {
	if (!midi_synth)
		return;
	tsf_reset(midi_synth);
	for (int ch = 0; ch < 16; ++ch) {
		tsf_channel_set_presetnumber(midi_synth, ch, 0, ch == 9 ? 1 : 0);
		tsf_channel_set_volume(midi_synth, ch, 1.0f);
		tsf_channel_set_pan(midi_synth, ch, 0.5f);
	}
	midi_reverb.clear();
}

void Audio::pause() {
	if (is_open())
		SDL_PauseAudioDevice(device);
}

void Audio::resume() {
	if (is_open())
		SDL_ResumeAudioDevice(device);
}

static std::mutex g_sfx_loop_m;
struct SfxLoopState {
	std::vector<float> stereo;
	size_t byte_pos = 0;
};
static std::unordered_map<SDL_AudioStream*, SfxLoopState> g_sfx_loops;

static void SDLCALL sfx_loop_callback(void * /*userdata*/, SDL_AudioStream *stream, int additional_amount, int /*total_amount*/) {
	if (!stream || additional_amount <= 0)
		return;
	std::unique_lock<std::mutex> lk(g_sfx_loop_m, std::try_to_lock);
	if (!lk.owns_lock())
		return;
	auto it = g_sfx_loops.find(stream);
	if (it == g_sfx_loops.end() || it->second.stereo.empty())
		return;
	SfxLoopState &st = it->second;
	const uint8_t *bytes = reinterpret_cast<const uint8_t*>(st.stereo.data());
	const size_t total = st.stereo.size() * sizeof(float);
	if (total == 0)
		return;
	size_t rem = (size_t)additional_amount;
	while (rem > 0) {
		if (st.byte_pos >= total)
			st.byte_pos = 0;
		size_t chunk = std::min(rem, total - st.byte_pos);
		SDL_PutAudioStreamData(stream, bytes + st.byte_pos, (int)chunk);
		st.byte_pos += chunk;
		rem -= chunk;
	}
}

static void clear_sfx_loop(SDL_AudioStream *stream) {
	if (!stream)
		return;
	SDL_SetAudioStreamGetCallback(stream, nullptr, nullptr);
	std::lock_guard<std::mutex> lk(g_sfx_loop_m);
	g_sfx_loops.erase(stream);
}

void Audio::shutdown() {
	if (!is_open())
		return;

	{
		std::lock_guard<std::mutex> lk(m_music);
		stop_music_locked();
		if (music_stream) {
			SDL_SetAudioStreamGetCallback(music_stream, nullptr, nullptr);
			SDL_DestroyAudioStream(music_stream);
			music_stream = nullptr;
		}
		if (midi_synth) {
			tsf_close(midi_synth);
			midi_synth = nullptr;
		}
	}

	{
		std::lock_guard<std::mutex> lk(m_mix);
		for (SfxChannel &ch : sfx_channels) {
			if (ch.stream) {
				clear_sfx_loop(ch.stream);
				SDL_DestroyAudioStream(ch.stream);
				ch.stream = nullptr;
			}
		}
		sfx_channels.clear();
		taunts.clear();
		sfx.clear();
	}

	SDL_CloseAudioDevice(device);
	device = 0;
	freq = 0;
	channels = 0;
	format = SDL_AUDIO_UNKNOWN;
	SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void SDLCALL Audio::music_callback(void *userdata, SDL_AudioStream *stream, int additional_amount, int /*total_amount*/) {
	if (!userdata || additional_amount <= 0)
		return;
	static_cast<Audio*>(userdata)->fill_music(stream, additional_amount);
}

void Audio::fill_music(SDL_AudioStream *stream, int additional_amount) {
	std::unique_lock<std::mutex> lk(m_music, std::try_to_lock);
	if (!lk.owns_lock() || !music_playing || !enable_music)
		return;

	if (music_is_pcm) {
		const size_t ch = (size_t)std::max(1, music_pcm.channels);
		const size_t total_frames = music_pcm.samples.size() / ch;
		if (total_frames == 0) {
			music_playing = false;
			return;
		}
		const size_t bytes_per_frame = sizeof(float) * ch;
		size_t needed_frames = ((size_t)additional_amount + bytes_per_frame - 1) / bytes_per_frame;
		while (needed_frames > 0 && music_playing) {
			if (music_pcm_frame >= total_frames) {
				if (music_loops < 0) {
					music_pcm_frame = 0;
				} else if (music_loops > 0) {
					--music_loops;
					music_pcm_frame = 0;
				} else {
					music_playing = false;
					break;
				}
			}
			size_t avail = total_frames - music_pcm_frame;
			size_t chunk_frames = std::min(needed_frames, avail);
			SDL_PutAudioStreamData(
				stream,
				music_pcm.samples.data() + music_pcm_frame * ch,
				(int)(chunk_frames * bytes_per_frame)
			);
			music_pcm_frame += chunk_frames;
			needed_frames -= chunk_frames;
		}
		return;
	}

	if (!midi_synth || !midi_head)
		return;

	const int bytes_per_frame = (int)(sizeof(float) * NUM_CHANNELS);
	int total_frames = (additional_amount + bytes_per_frame - 1) / bytes_per_frame;
	if (total_frames <= 0)
		return;

	std::vector<float> buf((size_t)total_frames * NUM_CHANNELS, 0.0f);
	int rendered = 0;
	while (rendered < total_frames) {
		int block = std::min(64, total_frames - rendered);
		midi_msec += block * (1000.0 / (double)SAMPLING_FREQ);

		while (midi_cursor && midi_cursor->time <= midi_msec) {
			const int ch = midi_cursor->channel;
			switch (midi_cursor->type) {
			case TML_PROGRAM_CHANGE:
				tsf_channel_set_presetnumber(midi_synth, ch, (unsigned char)midi_cursor->program, ch == 9 ? 1 : 0);
				break;
			case TML_NOTE_ON:
				if (midi_cursor->velocity > 0)
					tsf_channel_note_on(midi_synth, ch, (unsigned char)midi_cursor->key, (unsigned char)midi_cursor->velocity / 127.0f);
				else
					tsf_channel_note_off(midi_synth, ch, (unsigned char)midi_cursor->key);
				break;
			case TML_NOTE_OFF:
				tsf_channel_note_off(midi_synth, ch, (unsigned char)midi_cursor->key);
				break;
			case TML_PITCH_BEND:
				tsf_channel_set_pitchwheel(midi_synth, ch, midi_cursor->pitch_bend);
				break;
			case TML_CONTROL_CHANGE:
				tsf_channel_midi_control(midi_synth, ch, (unsigned char)midi_cursor->control, (unsigned char)midi_cursor->control_value);
				break;
			default:
				break;
			}
			midi_cursor = midi_cursor->next;
		}

		tsf_render_float(midi_synth, buf.data() + (size_t)rendered * NUM_CHANNELS, block, 0);
		rendered += block;

		if (!midi_cursor) {
			if (music_loops < 0) {
				midi_cursor = midi_head;
				midi_msec = 0.0;
				for (int c = 0; c < 16; ++c)
					tsf_channel_note_off_all(midi_synth, c);
			} else if (music_loops > 0) {
				--music_loops;
				midi_cursor = midi_head;
				midi_msec = 0.0;
				for (int c = 0; c < 16; ++c)
					tsf_channel_note_off_all(midi_synth, c);
			} else if (tsf_active_voice_count(midi_synth) == 0) {
				music_playing = false;
				break;
			}
		}
	}

	midi_reverb.process_stereo(buf.data(), total_frames);
	SDL_PutAudioStreamData(stream, buf.data(), total_frames * bytes_per_frame);
}

void Audio::load(IniParser &ini) {
	const char *section = "audio";

	music_vol = (float)std::clamp(ini.get_or_default(section, "music_volume", 0.3), 0.0, 1.0);
	sfx_vol = (float)std::clamp(ini.get_or_default(section, "sounds_volume", 0.5), 0.0, 1.0);

	set_music_volume(music_vol);
	set_sound_volume(sfx_vol);

	bool want_music = ini.get_or_default(section, "music_enabled", true);
	bool want_sound = ini.get_or_default(section, "sounds_enabled", true);

	set_enable_music(want_music);
	set_enable_sound(want_sound);
}

void Audio::set_music_volume(double v) {
	music_vol = (float)std::clamp(v, 0.0, 1.0);
	float gain = exponential_to_gain(music_vol);
	std::lock_guard<std::mutex> lk(m_music);
	if (music_stream)
		SDL_SetAudioStreamGain(music_stream, gain);
}

void Audio::set_sound_volume(double v) {
	sfx_vol = (float)std::clamp(v, 0.0, 1.0);
	float gain = exponential_to_gain(sfx_vol);
	std::lock_guard<std::mutex> lk(m_mix);
	for (SfxChannel &ch : sfx_channels) {
		if (ch.stream)
			SDL_SetAudioStreamGain(ch.stream, gain);
	}
}

void Audio::panic() {
	stop_music();
	std::lock_guard<std::mutex> lk(m_mix);
	for (SfxChannel &ch : sfx_channels) {
		if (ch.stream) {
			clear_sfx_loop(ch.stream);
			SDL_ClearAudioStream(ch.stream);
		}
	}
}

void Audio::reset() {
	panic();
	std::lock_guard<std::mutex> lk(m_mix);
	taunts.clear();
	sfx.clear();
	init_default_sfx_fallbacks(sfx);
}

static std::string music_dir(const std::string &path) {
	size_t slash = path.find_last_of("/\\");
	return slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
}

static std::string music_track_path(const std::string &dir, unsigned n) {
	static const char *patterns[] = {
		"music%u.ogg", "MUSIC%u.OGG",
		"music%u.wav", "MUSIC%u.WAV",
		"music%u.mid", "MUSIC%u.MID",
		nullptr
	};
	char buf[64];
	for (int i = 0; patterns[i]; ++i) {
		snprintf(buf, sizeof buf, patterns[i], n);
		if (file_exists_bin(dir + buf))
			return dir + buf;
	}
	return {};
}

void Audio::stop_music_locked() {
	music_playing = false;
	if (midi_head) {
		tml_free(midi_head);
		midi_head = nullptr;
	}
	midi_cursor = nullptr;
	midi_msec = 0.0;
	if (midi_synth)
		tsf_reset(midi_synth);
	midi_reverb.clear();
	if (music_stream)
		SDL_ClearAudioStream(music_stream);
}

bool Audio::start_midi_locked(const char *file, int loops) {
	if (!ensure_soundfont_locked())
		return false;

	stop_music_locked();

	midi_head = tml_load_filename(file);
	if (!midi_head) {
		fprintf(stderr, "%s: could not load MIDI: %s\n", __func__, file);
		return false;
	}

	reset_midi_channels_locked();
	midi_cursor = midi_head;
	midi_msec = 0.0;
	music_loops = loops;
	music_is_pcm = false;
	music_loaded = true;
	music_playing = true;
	return true;
}

void Audio::play_music(const char *file, int loops) {
	if (!file || !*file)
		return;

	std::lock_guard<std::mutex> lk(m_music);
	music_file = file;
	music_loops = loops;

	if (!enable_music) {
		music_loaded = true;
		music_playing = false;
		return;
	}

	if (ends_with_ci(music_file, ".wav") || ends_with_ci(music_file, ".ogg")) {
		stop_music_locked();
		std::string err;
		if (!load_clip_from_file(file, music_pcm, err)) {
			fprintf(stderr, "%s: could not load music stream %s: %s\n", __func__, file, err.c_str());
			music_loaded = false;
			return;
		}
		if (music_stream) {
			SDL_AudioSpec pcm_spec{ SDL_AUDIO_F32, music_pcm.channels, music_pcm.freq };
			SDL_SetAudioStreamFormat(music_stream, &pcm_spec, nullptr);
		}
		music_pcm_frame = 0;
		music_loops = loops;
		music_is_pcm = true;
		music_loaded = true;
		music_playing = true;
		return;
	}

	if (music_stream) {
		SDL_AudioSpec music_spec{ SDL_AUDIO_F32, NUM_CHANNELS, SAMPLING_FREQ };
		SDL_SetAudioStreamFormat(music_stream, &music_spec, nullptr);
	}
	if (!start_midi_locked(file, loops)) {
		music_loaded = false;
	}
}

void Audio::play_music(MusicId id, int loops) {
	std::string target_path;
	int use_loops = loops;
	bool should_play = false;
	{
		std::lock_guard<std::mutex> lk(m_music);
		auto it = jukebox.find(id);
		if (it == jukebox.end()) {
			fprintf(stderr, "%s: cannot play music id %u: not found\n", __func__, (unsigned)id);
			return;
		}

		if (id == MusicId::game) {
			playlist.clear();
			std::string dir = music_dir(it->second);
			for (unsigned n = 1; n <= 32; ++n) {
				std::string path = music_track_path(dir, n);
				if (path.empty())
					break;
				playlist.push_back(path);
			}
			if (playlist.empty())
				playlist.push_back(it->second);
			playlist_i = 0;
			playlist_on = true;
			target_path = playlist[playlist_i];
			use_loops = 0;
			should_play = true;
		} else {
			playlist_on = false;
			playlist.clear();
			playlist_i = 0;

			use_loops = (id == MusicId::menu && loops == 0) ? -1 : loops;
			if (it->second != music_file || !music_playing) {
				target_path = it->second;
				should_play = true;
			}
		}
	}

	if (should_play)
		play_music(target_path.c_str(), use_loops);
}

unsigned Audio::music_track() const noexcept {
	std::lock_guard<std::mutex> lk(const_cast<std::mutex&>(m_music));
	return playlist_on ? playlist_i + 1 : 0;
}

unsigned Audio::music_track_count() const noexcept {
	std::lock_guard<std::mutex> lk(const_cast<std::mutex&>(m_music));
	return playlist_on ? (unsigned)playlist.size() : 0;
}

void Audio::next_music_track() {
	std::string next_path;
	{
		std::lock_guard<std::mutex> lk(m_music);
		if (!playlist_on || playlist.empty())
			return;
		playlist_i = (playlist_i + 1) % (unsigned)playlist.size();
		next_path = playlist[playlist_i];
	}
	play_music(next_path.c_str(), 0);
}

void Audio::tick_music() {
	bool should_advance = false;
	{
		std::lock_guard<std::mutex> lk(m_music);
		if (!playlist_on || playlist.empty() || !enable_music)
			return;
		if (!music_playing && music_loaded)
			should_advance = true;
	}
	if (should_advance)
		next_music_track();
}

void Audio::stop_music() {
	std::lock_guard<std::mutex> lk(m_music);
	stop_music_locked();
}

void Audio::set_enable_music(bool enable) {
	if (enable) {
		std::string to_play;
		int loops = 0;
		{
			std::lock_guard<std::mutex> lk(m_music);
			if (enable_music)
				return;
			enable_music = true;
			loops = music_loops;
			if (playlist_on && !playlist.empty())
				to_play = playlist[playlist_i];
			else if (!music_file.empty())
				to_play = music_file;
		}
		if (!to_play.empty())
			play_music(to_play.c_str(), loops);
	} else {
		std::lock_guard<std::mutex> lk(m_music);
		if (enable_music)
			stop_music_locked();
		enable_music = false;
	}
}

void Audio::set_enable_sound(bool enable) {
	std::lock_guard<std::mutex> lk(m_mix);
	if (enable) {
		enable_sound = true;
	} else {
		if (!enable_sound)
			return;
		for (SfxChannel &ch : sfx_channels) {
			if (ch.stream) {
				clear_sfx_loop(ch.stream);
				SDL_ClearAudioStream(ch.stream);
			}
		}
		enable_sound = false;
	}
}

void Audio::play_clip_locked(const WavClip &clip, SfxPriority prio, int loops, float gain_scale, float pan, float pitch_mul) {
	if (sfx_channels.empty() || clip.empty() || gain_scale <= 0.01f)
		return;

	auto find_free = [&](SfxPriority p) -> int {
		std::lock_guard<std::mutex> lk(g_sfx_loop_m);
		for (size_t i = 0; i < sfx_channels.size(); ++i) {
			SfxChannel &ch = sfx_channels[i];
			if (ch.prio == p && ch.stream && g_sfx_loops.find(ch.stream) == g_sfx_loops.end()
				&& SDL_GetAudioStreamAvailable(ch.stream) == 0 && SDL_GetAudioStreamQueued(ch.stream) == 0)
				return (int)i;
		}
		return -1;
	};

	auto find_oldest = [&](SfxPriority p) -> int {
		int best = -1;
		Uint64 best_seq = UINT64_MAX;
		for (size_t i = 0; i < sfx_channels.size(); ++i) {
			SfxChannel &ch = sfx_channels[i];
			if (ch.prio == p && ch.stream && ch.last_used < best_seq) {
				best_seq = ch.last_used;
				best = (int)i;
			}
		}
		return best;
	};

	int idx = find_free(prio);
	if (idx == -1) {
		if (prio == SfxPriority::high) {
			idx = find_oldest(prio);
		} else if (prio == SfxPriority::medium) {
			idx = find_free(SfxPriority::low);
			if (idx == -1)
				idx = find_oldest(prio);
		} else {
			return;
		}
	}
	if (idx < 0)
		return;

	SfxChannel &ch = sfx_channels[(size_t)idx];
	clear_sfx_loop(ch.stream);
	SDL_ClearAudioStream(ch.stream);

	int pitched_freq = std::clamp((int)std::lround(clip.freq * std::clamp(pitch_mul, 0.5f, 2.0f)), 4000, 192000);
	SDL_AudioSpec src_spec{ SDL_AUDIO_F32, 2, pitched_freq };
	SDL_SetAudioStreamFormat(ch.stream, &src_spec, nullptr);

	// Constant-power stereo pan law (pan = 0 -> gL = gR = gain_scale)
	float clamped_pan = std::clamp(pan, -1.0f, 1.0f);
	float angle = (clamped_pan + 1.0f) * 0.25f * 3.1415926535f;
	float gL = std::cos(angle) * 1.41421356f * gain_scale;
	float gR = std::sin(angle) * 1.41421356f * gain_scale;

	const size_t src_ch = (size_t)std::max(1, clip.channels);
	const size_t frames = clip.samples.size() / src_ch;
	std::vector<float> stereo(frames * 2);
	if (src_ch == 1) {
		for (size_t f = 0; f < frames; ++f) {
			float s = clip.samples[f];
			stereo[f * 2]     = s * gL;
			stereo[f * 2 + 1] = s * gR;
		}
	} else {
		for (size_t f = 0; f < frames; ++f) {
			stereo[f * 2]     = clip.samples[f * 2]     * gL;
			stereo[f * 2 + 1] = clip.samples[f * 2 + 1] * gR;
		}
	}

	if (loops < 0 && !stereo.empty()) {
		{
			std::lock_guard<std::mutex> lk(g_sfx_loop_m);
			SfxLoopState st;
			st.stereo = std::move(stereo);
			st.byte_pos = 0;
			g_sfx_loops[ch.stream] = std::move(st);
		}
		SDL_SetAudioStreamGetCallback(ch.stream, &sfx_loop_callback, nullptr);
	} else {
		int count = loops + 1;
		const int byte_len = (int)(stereo.size() * sizeof(float));
		for (int i = 0; i < count; ++i)
			SDL_PutAudioStreamData(ch.stream, stereo.data(), byte_len);
		// Flush resampler tail so SDL3 drains the stream cleanly to 0 queued/available bytes.
		SDL_FlushAudioStream(ch.stream);
	}
	ch.last_used = ++play_seq;
}

void Audio::load_taunt(TauntId id, const char *file) {
	ZoneScoped;

	WavClip clip;
	std::string err;
	if (!load_clip_from_file(file, clip, err))
		throw std::runtime_error(std::string("cannot load ") + file + ": " + err);

	std::lock_guard<std::mutex> lk(m_mix);
	taunts.insert_or_assign(id, std::move(clip));
}

void Audio::load_taunt(TauntId id, const std::vector<uint8_t> &data) {
	ZoneScoped;

	WavClip clip;
	std::string err;
	if (!load_clip_from_memory(data.data(), data.size(), clip, err))
		throw std::runtime_error(std::string("cannot load taunt ID ") + std::to_string((unsigned)id) + ": " + err);

	std::lock_guard<std::mutex> lk(m_mix);
	taunts.insert_or_assign(id, std::move(clip));
}

void Audio::play_taunt(TauntId id) {
	ZoneScoped;

	if (!play_taunts || !enable_sound || !is_open())
		return;

	std::lock_guard<std::mutex> lk(m_mix);

	auto it = taunts.find(id);
	if (it == taunts.end()) {
		fprintf(stderr, "%s: cannot play taunt id %u: not found\n", __func__, (unsigned)id);
		return;
	}

	play_clip_locked(it->second, SfxPriority::high, 0, 1.0f, 0.0f, 1.0f);
}

static const std::unordered_map<std::string, TauntId> str_taunts{
	{"yes", TauntId::yes},
	{"no", TauntId::no},
	{"food", TauntId::food},
	{"wood", TauntId::wood},
	{"gimme some wood", TauntId::wood},
	{"give me some wood", TauntId::wood},
	{"gold", TauntId::gold},
	{"stone", TauntId::stone},
	{"ehh", TauntId::ehh},
	{"nice try", TauntId::nice_try},
	{"fail", TauntId::nice_try},
	{"yay", TauntId::yay},
	{"in town", TauntId::in_town},
	{"owaah", TauntId::owaah},
	{"join", TauntId::join},
	{"join me", TauntId::join},
	{"come join", TauntId::join},
	{"disagree", TauntId::disagree},
	{"dont think so", TauntId::disagree},
	{"i dont think so", TauntId::disagree},
	{"start", TauntId::start},
	{"start pls", TauntId::start},
	{"pls start", TauntId::start},
	{"alpha", TauntId::alpha},
	{"whos the man", TauntId::alpha},
	{"attack", TauntId::attack},
	{"attack now", TauntId::attack},
	{"haha", TauntId::haha},
	{"mercy", TauntId::mercy},
	{"have mercy", TauntId::mercy},
	{"pls have mercy", TauntId::mercy},
	{"im weak", TauntId::mercy},
	{"hahaha", TauntId::hahaha},
	{"hahahaha", TauntId::hahaha},
	{"satisfaction", TauntId::satisfaction},
	{"satisfied", TauntId::satisfaction},
	{"nice", TauntId::nice},
	{"nice town", TauntId::nice},
	{"wtf", TauntId::wtf},
	{"get out", TauntId::get_out},
	{"go away", TauntId::get_out},
	{"let go", TauntId::let_go},
	{"yeah", TauntId::yeah},
	{"oh yeah", TauntId::yeah},
	{"wololo", TauntId::max},
	{"wololol", TauntId::max},
	{"wooloowoo", TauntId::max},
	{"wol", TauntId::max},
};

std::optional<TauntId> Audio::is_taunt(const std::string &s) {
	std::string filtered;
	for (char v : s) {
		unsigned char ch = (unsigned char)(int)v;
		if (isalpha(ch) || isspace(ch))
			filtered += (char)tolower(ch);
	}

	auto it = str_taunts.find(filtered);
	if (it != str_taunts.end())
		return it->second;

	const char *start = s.c_str();
	while (*start && std::isspace((unsigned char)*start))
		++start;
	if (*start && std::isdigit((unsigned char)*start)) {
		char *end = nullptr;
		errno = 0;
		long v = std::strtol(start, &end, 10);
		while (end && *end && std::isspace((unsigned char)*end))
			++end;
		if (errno == 0 && end && *end == '\0' && v > 0 && v <= 999) {
			if (v == 30 || v == 999)
				return TauntId::max;
			if ((unsigned long)(v - 1) < (unsigned long)TauntId::max)
				return (TauntId)(v - 1);
		}
	}

	return std::nullopt;
}

void Audio::load_sfx(SfxId id, const std::vector<uint8_t> &data) {
	ZoneScoped;

	WavClip clip;
	std::string err;
	if (!load_clip_from_memory(data.data(), data.size(), clip, err))
		throw std::runtime_error(std::string("cannot load audio ID ") + std::to_string((unsigned)id) + ": " + err);

	std::lock_guard<std::mutex> lk(m_mix);
	SfxBank &bank = this->sfx[id];
	bank.clips.clear();
	bank.clips.push_back(std::move(clip));
	bank.last_idx = ~0u;
}

void Audio::clear_sfx_bank(SfxId id) {
	std::lock_guard<std::mutex> lk(m_mix);
	auto it = sfx.find(id);
	if (it != sfx.end()) {
		it->second.clips.clear();
		it->second.last_idx = ~0u;
	}
}

void Audio::add_sfx_variation(SfxId id, const std::vector<uint8_t> &data) {
	WavClip clip;
	std::string err;
	if (!load_clip_from_memory(data.data(), data.size(), clip, err)) {
		fprintf(stderr, "Audio::add_sfx_variation(%u) failed: %s\n", (unsigned)id, err.c_str());
		return;
	}
	std::lock_guard<std::mutex> lk(m_mix);
	sfx[id].clips.push_back(std::move(clip));
}

void Audio::configure_sfx_bank(SfxId id, float gain, float pitch_jitter, Uint64 cooldown_ms, std::optional<SfxId> fallback) {
	std::lock_guard<std::mutex> lk(m_mix);
	SfxBank &b = sfx[id];
	if (gain >= 0.0f)
		b.gain = gain;
	if (pitch_jitter >= 0.0f)
		b.pitch_jitter = pitch_jitter;
	if (cooldown_ms != UINT64_MAX)
		b.cooldown_ms = cooldown_ms;
	if (fallback.has_value())
		b.fallback = fallback;
}

bool Audio::has_sfx(SfxId id) const {
	std::lock_guard<std::mutex> lk(const_cast<std::mutex&>(m_mix));
	auto it = sfx.find(id);
	return it != sfx.end() && !it->second.clips.empty();
}

static SfxId expand_random_group(SfxId id, const std::map<SfxId, SfxBank> &sfx) {
	// If the _random parent bank itself was populated with a direct variation list in audio.ini, use it directly!
	auto direct = sfx.find(id);
	if (direct != sfx.end() && !direct->second.clips.empty())
		return id;

	auto pick_loaded = [&](SfxId first, unsigned count) -> SfxId {
		std::vector<SfxId> loaded;
		loaded.reserve(count);
		for (unsigned i = 0; i < count; ++i) {
			SfxId cand = (SfxId)((unsigned)first + i);
			auto it = sfx.find(cand);
			if (it != sfx.end() && !it->second.clips.empty())
				loaded.push_back(cand);
		}
		if (loaded.empty())
			return first;
		return loaded[(size_t)rand() % loaded.size()];
	};

	switch (id) {
	case SfxId::bld_die_random:
		return pick_loaded(SfxId::bld_die1, 3);
	case SfxId::villager_random:
		return pick_loaded(SfxId::villager1, 7);
	case SfxId::villager_die_random:
		return pick_loaded(SfxId::villager_die1, 10);
	case SfxId::villager_attack_random:
		return pick_loaded(SfxId::villager_attack1, 4);
	case SfxId::melee_attack_random:
		return pick_loaded(SfxId::melee_attack1, 4);
	case SfxId::archer_attack_random:
		return pick_loaded(SfxId::archer_attack1, 4);
	case SfxId::cavalry_attack_random:
		return pick_loaded(SfxId::cavalry_attack1, 2);
	case SfxId::siege_attack_random:
		return pick_loaded(SfxId::siege_attack1, 3);
	case SfxId::priest_attack_random:
		return pick_loaded(SfxId::priest_attack1, 2);
	case SfxId::invalid_select:
		return SfxId::queue_error;
	default:
		return id;
	}
}

SfxId Audio::resolve_sfx_id_locked(SfxId id) const {
	for (int depth = 0; depth < 6; ++depth) {
		id = expand_random_group(id, sfx);
		auto it = sfx.find(id);
		if (it != sfx.end() && !it->second.clips.empty())
			return id;
		if (it != sfx.end() && it->second.fallback.has_value()) {
			id = *it->second.fallback;
			continue;
		}
		break;
	}
	return id;
}

void Audio::play_sfx(SfxId id, int loops) {
	play_sfx_spatial(id, 1.0f, 0.0f, loops);
}

void Audio::play_sfx_spatial(SfxId id, float gain_scale, float pan, int loops) {
	ZoneScoped;

	if (!enable_sound || !is_open() || gain_scale <= 0.01f)
		return;

	SfxPriority prio = SfxPriority::low;
	if (auto pit = prios.find(id); pit != prios.end())
		prio = pit->second;

	std::lock_guard<std::mutex> lk(m_mix);
	if (!is_open() || sfx.empty())
		return;

	SfxId resolved = resolve_sfx_id_locked(id);
	if (prio == SfxPriority::low) {
		if (auto pit2 = prios.find(resolved); pit2 != prios.end())
			prio = pit2->second;
	}

	auto it = sfx.find(resolved);
	if (it == sfx.end() || it->second.clips.empty())
		return;

	SfxBank &bank = it->second;
	Uint64 now_ms = SDL_GetTicks();
	if (bank.cooldown_ms > 0 && now_ms >= bank.last_played_ms && (now_ms - bank.last_played_ms) < bank.cooldown_ms)
		return;
	bank.last_played_ms = now_ms;

	unsigned idx = 0;
	if (bank.clips.size() > 1) {
		idx = (unsigned)rand() % (unsigned)bank.clips.size();
		if (idx == bank.last_idx)
			idx = (idx + 1) % (unsigned)bank.clips.size();
	}
	bank.last_idx = idx;

	float pitch_mul = 1.0f;
	if (bank.pitch_jitter > 0.001f) {
		float r = ((rand() % 2001) - 1000) / 1000.0f; // [-1, +1]
		pitch_mul = 1.0f + r * bank.pitch_jitter;
	}

	play_clip_locked(bank.clips[idx], prio, loops, bank.gain * gain_scale, pan, pitch_mul);
}

std::optional<SfxId> Audio::sfx_id_from_name(const std::string &name) {
	static const std::unordered_map<std::string, SfxId> k_names = {
		{"ui_click", SfxId::ui_click},
		{"hud_click", SfxId::hud_click},
		{"chat", SfxId::chat},
		{"queue_error", SfxId::queue_error},
		{"invalid_select", SfxId::invalid_select},
		{"towncenter", SfxId::towncenter},
		{"barracks", SfxId::barracks},
		{"bld_die_random", SfxId::bld_die_random},
		{"bld_die1", SfxId::bld_die1},
		{"bld_die2", SfxId::bld_die2},
		{"bld_die3", SfxId::bld_die3},
		{"player_resign", SfxId::player_resign},
		{"gameover_victory", SfxId::gameover_victory},
		{"gameover_defeat", SfxId::gameover_defeat},
		{"villager_random", SfxId::villager_random},
		{"villager1", SfxId::villager1},
		{"villager2", SfxId::villager2},
		{"villager3", SfxId::villager3},
		{"villager4", SfxId::villager4},
		{"villager5", SfxId::villager5},
		{"villager6", SfxId::villager6},
		{"villager7", SfxId::villager7},
		{"villager_die_random", SfxId::villager_die_random},
		{"villager_die1", SfxId::villager_die1},
		{"villager_die2", SfxId::villager_die2},
		{"villager_die3", SfxId::villager_die3},
		{"villager_die4", SfxId::villager_die4},
		{"villager_die5", SfxId::villager_die5},
		{"villager_die6", SfxId::villager_die6},
		{"villager_die7", SfxId::villager_die7},
		{"villager_die8", SfxId::villager_die8},
		{"villager_die9", SfxId::villager_die9},
		{"villager_die10", SfxId::villager_die10},
		{"villager_attack_random", SfxId::villager_attack_random},
		{"villager_attack1", SfxId::villager_attack1},
		{"villager_attack2", SfxId::villager_attack2},
		{"villager_attack3", SfxId::villager_attack3},
		{"villager_attack4", SfxId::villager_attack4},
		{"villager_spawn", SfxId::villager_spawn},
		{"worker_wood_attack", SfxId::worker_wood_attack},
		{"worker_miner_attack", SfxId::worker_miner_attack},
		{"worker_berries_attack", SfxId::worker_berries_attack},
		{"melee_spawn", SfxId::melee_spawn},
		{"melee_attack_random", SfxId::melee_attack_random},
		{"melee_attack1", SfxId::melee_attack1},
		{"melee_attack2", SfxId::melee_attack2},
		{"melee_attack3", SfxId::melee_attack3},
		{"melee_attack4", SfxId::melee_attack4},
		{"archer_attack_random", SfxId::archer_attack_random},
		{"archer_attack1", SfxId::archer_attack1},
		{"archer_attack2", SfxId::archer_attack2},
		{"archer_attack3", SfxId::archer_attack3},
		{"archer_attack4", SfxId::archer_attack4},
		{"cavalry_attack_random", SfxId::cavalry_attack_random},
		{"cavalry_attack1", SfxId::cavalry_attack1},
		{"cavalry_attack2", SfxId::cavalry_attack2},
		{"elephant_attack", SfxId::elephant_attack},
		{"siege_attack_random", SfxId::siege_attack_random},
		{"siege_attack1", SfxId::siege_attack1},
		{"siege_attack2", SfxId::siege_attack2},
		{"siege_attack3", SfxId::siege_attack3},
		{"ship_attack", SfxId::ship_attack},
		{"priest", SfxId::priest},
		{"priest_attack_random", SfxId::priest_attack_random},
		{"priest_attack1", SfxId::priest_attack1},
		{"priest_attack2", SfxId::priest_attack2},
		{"age_advance", SfxId::age_advance},
		{"research_complete", SfxId::research_complete},
		{"building_complete", SfxId::building_complete},
		{"farm_expired", SfxId::farm_expired},
		{"conversion_warn", SfxId::conversion_warn},
		{"conversion_done", SfxId::conversion_done},
		{"wonder_started", SfxId::wonder_started},
		{"wonder_completed", SfxId::wonder_completed},
		{"wonder_destroyed", SfxId::wonder_destroyed},
		{"tribute", SfxId::tribute},
		{"bld_house", SfxId::bld_house},
		{"bld_granary", SfxId::bld_granary},
		{"bld_storage", SfxId::bld_storage},
		{"bld_dock", SfxId::bld_dock},
		{"bld_market", SfxId::bld_market},
		{"bld_farm", SfxId::bld_farm},
		{"bld_archery", SfxId::bld_archery},
		{"bld_stable", SfxId::bld_stable},
		{"bld_academy", SfxId::bld_academy},
		{"bld_siege", SfxId::bld_siege},
		{"bld_temple", SfxId::bld_temple},
		{"bld_gov", SfxId::bld_gov},
		{"bld_tower", SfxId::bld_tower},
		{"bld_wall", SfxId::bld_wall},
		{"bld_wonder", SfxId::bld_wonder},
		{"bld_foundation", SfxId::bld_foundation},
		{"worker_build", SfxId::worker_build},
		{"worker_farm", SfxId::worker_farm},
		{"worker_fish", SfxId::worker_fish},
		{"worker_hunt", SfxId::worker_hunt},
		{"military_select", SfxId::military_select},
		{"archer_select", SfxId::archer_select},
		{"cavalry_select", SfxId::cavalry_select},
		{"elephant_select", SfxId::elephant_select},
		{"siege_select", SfxId::siege_select},
		{"ship_select", SfxId::ship_select},
		{"villager_move", SfxId::villager_move},
		{"military_move", SfxId::military_move},
		{"archer_move", SfxId::archer_move},
		{"cavalry_move", SfxId::cavalry_move},
		{"elephant_move", SfxId::elephant_move},
		{"priest_move", SfxId::priest_move},
		{"siege_move", SfxId::siege_move},
		{"ship_move", SfxId::ship_move},
		{"archer_spawn", SfxId::archer_spawn},
		{"cavalry_spawn", SfxId::cavalry_spawn},
		{"elephant_spawn", SfxId::elephant_spawn},
		{"siege_spawn", SfxId::siege_spawn},
		{"ship_spawn", SfxId::ship_spawn},
		{"priest_spawn", SfxId::priest_spawn},
		{"catapult_attack", SfxId::catapult_attack},
		{"ballista_attack", SfxId::ballista_attack},
		{"boulder_hit", SfxId::boulder_hit},
		{"lion_attack", SfxId::lion_attack},
		{"gator_attack", SfxId::gator_attack},
		{"cavalry_die", SfxId::cavalry_die},
		{"elephant_die", SfxId::elephant_die},
		{"animal_die", SfxId::animal_die},
		{"siege_die", SfxId::siege_die},
		{"ship_die", SfxId::ship_die},
		{"amb_water", SfxId::amb_water},
		{"amb_forest", SfxId::amb_forest},
		{"amb_wind", SfxId::amb_wind},
	};
	auto it = k_names.find(name);
	if (it != k_names.end())
		return it->second;
	return std::nullopt;
}

}
