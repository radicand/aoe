#include "audio.hpp"

#include <fluidsynth.h>

#include <cctype>
#include <cmath> // log, round
#include <algorithm> // clamp
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <array>
#include <fstream>
#include <stdexcept>
#include <string>
#include <unordered_map>

#include "../debug.hpp"
#include "ini.hpp"

#define SAMPLING_FREQ 48000
#define NUM_CHANNELS 2
#define NUM_SFX_CHANNELS 24

#pragma clang diagnostic ignored "-Wswitch"

namespace aoe {

static const double exp_base = 5.0;

static const std::map<SfxId, SfxPriority> prios = {
	{SfxId::gameover_defeat, SfxPriority::high},
	{SfxId::gameover_victory, SfxPriority::high},
	{SfxId::invalid_select, SfxPriority::high},
	{SfxId::melee_spawn, SfxPriority::medium},
	{SfxId::villager_spawn, SfxPriority::medium},
	{SfxId::priest_attack_random, SfxPriority::medium},
	{SfxId::villager_attack_random, SfxPriority::medium},
	{SfxId::melee_attack_random, SfxPriority::medium},
	{SfxId::archer_attack_random, SfxPriority::medium},
	{SfxId::cavalry_attack_random, SfxPriority::medium},
	{SfxId::elephant_attack, SfxPriority::medium},
	{SfxId::siege_attack_random, SfxPriority::medium},
	{SfxId::ship_attack, SfxPriority::medium},
	{SfxId::player_resign, SfxPriority::high},
	{SfxId::villager_die_random, SfxPriority::medium},
	{SfxId::bld_die_random, SfxPriority::medium},
};

static inline float exponential_to_gain(double y)
{
	y = std::clamp(0.0, y, 1.0);
	double x = log(y * (exp_base - 1.0) + 1.0) / log(exp_base);
	return (float)std::clamp(0.0, x, 1.0);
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

static bool load_wav_from_memory(const void *data, size_t size, WavClip &out, std::string &err) {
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
	out.spec = spec;
	out.pcm.assign(buf, buf + len);
	SDL_free(buf);
	return true;
}

static bool load_wav_from_file(const char *path, WavClip &out, std::string &err) {
	SDL_AudioSpec spec{};
	Uint8 *buf = nullptr;
	Uint32 len = 0;
	if (!SDL_LoadWAV(path, &spec, &buf, &len)) {
		err = SDL_GetError();
		return false;
	}
	out.spec = spec;
	out.pcm.assign(buf, buf + len);
	SDL_free(buf);
	return true;
}

Audio::Audio()
	: freq(0), channels(0), format(SDL_AUDIO_UNKNOWN), device(0)
	, m_music(), music_stream(nullptr)
	, fluid_settings(nullptr), fluid_synth(nullptr), fluid_player(nullptr)
	, music_loaded(false), music_playing(false), music_is_wav(false)
	, music_wav(), music_wav_pos(0), music_loops(0), soundfont_path()
	, enable_music(true), enable_sound(true)
	, music_vol(0.3f), sfx_vol(0.5f)
	, music_file(), playlist(), playlist_i(0), playlist_on(false)
	, m_mix(), sfx_channels(), play_seq(0), taunts(), sfx(), jukebox(), play_taunts(true)
{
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
		this->freq = freq;
		this->channels = channels;
		this->format = format;
	}

	// SoundFont discovery (used for MIDI music)
	if (const char *env_sf = std::getenv("SDL_SOUNDFONTS"); env_sf && env_sf[0]) {
		soundfont_path = env_sf;
	} else {
#ifdef __APPLE__
		static const char *gm_dls = "/System/Library/Components/CoreAudio.component/Contents/Resources/gs_instruments.dls";
		if (std::ifstream(gm_dls, std::ios::binary).good())
			soundfont_path = gm_dls;
#endif
	}

	// Create FluidSynth instance if a soundfont is available
	if (!soundfont_path.empty()) {
		fluid_settings = new_fluid_settings();
		if (fluid_settings) {
			fluid_settings_setnum(fluid_settings, "synth.sample-rate", (double)SAMPLING_FREQ);
			fluid_settings_setint(fluid_settings, "synth.cpu-cores", 1);
			fluid_synth = new_fluid_synth(fluid_settings);
			if (fluid_synth) {
				if (fluid_synth_sfload(fluid_synth, soundfont_path.c_str(), 1) == FLUID_FAILED) {
					fprintf(stderr, "Audio: failed to load soundfont: %s\n", soundfont_path.c_str());
					delete_fluid_synth(fluid_synth);
					fluid_synth = nullptr;
				}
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
	int high_end = (int)(n_ch * 0.2);
	int med_end = (int)(n_ch * 0.75);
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

void Audio::pause() {
	if (is_open())
		SDL_PauseAudioDevice(device);
}

void Audio::resume() {
	if (is_open())
		SDL_ResumeAudioDevice(device);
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
		if (fluid_player) {
			delete_fluid_player(fluid_player);
			fluid_player = nullptr;
		}
		if (fluid_synth) {
			delete_fluid_synth(fluid_synth);
			fluid_synth = nullptr;
		}
		if (fluid_settings) {
			delete_fluid_settings(fluid_settings);
			fluid_settings = nullptr;
		}
	}

	{
		std::lock_guard<std::mutex> lk(m_mix);
		for (SfxChannel &ch : sfx_channels) {
			if (ch.stream) {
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

	if (music_is_wav) {
		const size_t total = music_wav.pcm.size();
		if (total == 0) {
			music_playing = false;
			return;
		}
		int needed = additional_amount;
		while (needed > 0 && music_playing) {
			if (music_wav_pos >= total) {
				if (music_loops < 0) {
					music_wav_pos = 0;
				} else if (music_loops > 0) {
					--music_loops;
					music_wav_pos = 0;
				} else {
					music_playing = false;
					break;
				}
			}
			size_t avail = total - music_wav_pos;
			size_t chunk = std::min<size_t>((size_t)needed, avail);
			SDL_PutAudioStreamData(stream, music_wav.pcm.data() + music_wav_pos, (int)chunk);
			music_wav_pos += chunk;
			needed -= (int)chunk;
		}
		return;
	}

	if (!fluid_synth || !fluid_player)
		return;

	const int bytes_per_frame = (int)(sizeof(float) * NUM_CHANNELS);
	int frames = (additional_amount + bytes_per_frame - 1) / bytes_per_frame;
	if (frames <= 0)
		return;

	std::vector<float> buf((size_t)frames * NUM_CHANNELS, 0.0f);
	if (fluid_synth_write_float(fluid_synth, frames, buf.data(), 0, 2, buf.data(), 1, 2) == FLUID_OK) {
		SDL_PutAudioStreamData(stream, buf.data(), frames * bytes_per_frame);
	}

	if (fluid_player_get_status(fluid_player) == FLUID_PLAYER_DONE) {
		music_playing = false;
	}
}

void Audio::load(IniParser &ini) {
	const char *section = "audio";

	music_vol = (float)std::clamp(0.0, ini.get_or_default(section, "music_volume", 0.3), 1.0);
	sfx_vol = (float)std::clamp(0.0, ini.get_or_default(section, "sounds_volume", 0.5), 1.0);

	set_music_volume(music_vol);
	set_sound_volume(sfx_vol);

	enable_music = ini.get_or_default(section, "music_enabled", true);
	enable_sound = ini.get_or_default(section, "sounds_enabled", true);

	set_enable_music(enable_music);
	set_enable_sound(enable_sound);
}

void Audio::set_music_volume(double v) {
	music_vol = (float)std::clamp(0.0, v, 1.0);
	float gain = exponential_to_gain(music_vol);
	std::lock_guard<std::mutex> lk(m_music);
	if (music_stream)
		SDL_SetAudioStreamGain(music_stream, gain);
}

void Audio::set_sound_volume(double v) {
	sfx_vol = (float)std::clamp(0.0, v, 1.0);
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
		if (ch.stream)
			SDL_ClearAudioStream(ch.stream);
	}
}

void Audio::reset() {
	panic();
	std::lock_guard<std::mutex> lk(m_mix);
	taunts.clear();
	sfx.clear();
}

static bool music_exists(const std::string &path) {
	std::ifstream in(path, std::ios::binary);
	return in.good();
}

static std::string music_dir(const std::string &path) {
	size_t slash = path.find_last_of("/\\");
	return slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
}

static std::string music_track_path(const std::string &dir, unsigned n) {
	char upper[32], lower[32];
	snprintf(upper, sizeof upper, "MUSIC%u.MID", n);
	snprintf(lower, sizeof lower, "music%u.mid", n);
	if (music_exists(dir + upper))
		return dir + upper;
	if (music_exists(dir + lower))
		return dir + lower;
	return {};
}

void Audio::stop_music_locked() {
	music_playing = false;
	if (fluid_player) {
		fluid_player_stop(fluid_player);
		delete_fluid_player(fluid_player);
		fluid_player = nullptr;
	}
	if (fluid_synth)
		fluid_synth_all_notes_off(fluid_synth, -1);
	if (music_stream)
		SDL_ClearAudioStream(music_stream);
}

bool Audio::start_midi_locked(const char *file, int loops) {
	if (!fluid_synth)
		return false;

	stop_music_locked();

	fluid_player = new_fluid_player(fluid_synth);
	if (!fluid_player)
		return false;

	if (fluid_player_add(fluid_player, file) != FLUID_OK) {
		fprintf(stderr, "%s: could not load MIDI: %s\n", __func__, file);
		delete_fluid_player(fluid_player);
		fluid_player = nullptr;
		return false;
	}

	fluid_player_set_loop(fluid_player, loops < 0 ? -1 : loops + 1);
	if (fluid_player_play(fluid_player) != FLUID_OK) {
		delete_fluid_player(fluid_player);
		fluid_player = nullptr;
		return false;
	}

	music_is_wav = false;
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
		// Remember track so unmuting can start it.
		music_loaded = true;
		music_playing = false;
		return;
	}

	if (ends_with_ci(music_file, ".wav")) {
		stop_music_locked();
		std::string err;
		if (!load_wav_from_file(file, music_wav, err)) {
			fprintf(stderr, "%s: could not load music wav: %s\n", __func__, err.c_str());
			music_loaded = false;
			return;
		}
		if (music_stream)
			SDL_SetAudioStreamFormat(music_stream, &music_wav.spec, nullptr);
		music_wav_pos = 0;
		music_is_wav = true;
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
		play_music(playlist[playlist_i].c_str(), 0);
		return;
	}

	playlist_on = false;
	playlist.clear();
	playlist_i = 0;

	if (it->second != music_file || !music_playing)
		play_music(it->second.c_str(), loops);
}

unsigned Audio::music_track() const noexcept {
	return playlist_on ? playlist_i + 1 : 0;
}

unsigned Audio::music_track_count() const noexcept {
	return playlist_on ? (unsigned)playlist.size() : 0;
}

void Audio::next_music_track() {
	if (!playlist_on || playlist.empty())
		return;
	playlist_i = (playlist_i + 1) % (unsigned)playlist.size();
	play_music(playlist[playlist_i].c_str(), 0);
}

void Audio::tick_music() {
	if (!playlist_on || playlist.empty())
		return;
	if (!enable_music)
		return;
	bool playing = false;
	bool loaded = false;
	{
		std::lock_guard<std::mutex> lk(m_music);
		playing = music_playing;
		loaded = music_loaded;
	}
	if (playing)
		return;
	if (!loaded)
		return;
	next_music_track();
}

void Audio::stop_music() {
	std::lock_guard<std::mutex> lk(m_music);
	stop_music_locked();
}

void Audio::set_enable_music(bool enable) {
	if (enable) {
		std::string to_play;
		{
			std::lock_guard<std::mutex> lk(m_music);
			if (enable_music)
				return;
			enable_music = true;
			if (playlist_on && !playlist.empty())
				to_play = playlist[playlist_i];
			else if (!music_file.empty())
				to_play = music_file;
		}
		if (!to_play.empty())
			play_music(to_play.c_str(), 0);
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
			if (ch.stream)
				SDL_ClearAudioStream(ch.stream);
		}
		enable_sound = false;
	}
}

void Audio::play_clip_locked(const WavClip &clip, SfxPriority prio, int loops) {
	if (sfx_channels.empty() || clip.pcm.empty())
		return;

	auto find_free = [&](SfxPriority p) -> int {
		for (size_t i = 0; i < sfx_channels.size(); ++i) {
			SfxChannel &ch = sfx_channels[i];
			if (ch.prio == p && ch.stream && SDL_GetAudioStreamQueued(ch.stream) == 0)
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
	SDL_ClearAudioStream(ch.stream);
	SDL_SetAudioStreamFormat(ch.stream, &clip.spec, nullptr);
	int count = loops < 0 ? 1 : (loops + 1);
	for (int i = 0; i < count; ++i)
		SDL_PutAudioStreamData(ch.stream, clip.pcm.data(), (int)clip.pcm.size());
	ch.last_used = ++play_seq;
}

void Audio::load_taunt(TauntId id, const char *file) {
	ZoneScoped;

	WavClip clip;
	std::string err;
	if (!load_wav_from_file(file, clip, err))
		throw std::runtime_error(std::string("cannot load ") + file + ": " + err);

	std::lock_guard<std::mutex> lk(m_mix);
	taunts.insert_or_assign(id, std::move(clip));
}

void Audio::load_taunt(TauntId id, const std::vector<uint8_t> &data) {
	ZoneScoped;

	WavClip clip;
	std::string err;
	if (!load_wav_from_memory(data.data(), data.size(), clip, err))
		throw std::runtime_error(std::string("cannot load taunt ID ") + std::to_string((unsigned)id) + ": " + err);

	std::lock_guard<std::mutex> lk(m_mix);
	taunts.insert_or_assign(id, std::move(clip));
}

void Audio::play_taunt(TauntId id) {
	ZoneScoped;

	if (!play_taunts)
		return;

	std::lock_guard<std::mutex> lk(m_mix);

	auto it = taunts.find(id);
	if (it == taunts.end()) {
		fprintf(stderr, "%s: cannot play taunt id %u: not found\n", __func__, (unsigned)id);
		return;
	}

	play_clip_locked(it->second, SfxPriority::high, 0);
}

static const std::unordered_map<std::string, TauntId> str_taunts{
	{"yes", TauntId::yes},
	{"no", TauntId::no},
	{"food", TauntId::food},
	{"wood", TauntId::wood},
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

	int v;
	if (sscanf(s.data(), "%d", &v) == 1) {
		unsigned idx = (unsigned)std::abs(v);

		if (idx > 0 && idx - 1 < (unsigned)TauntId::max)
			return (TauntId)(idx - 1);
	}

	return std::nullopt;
}

void Audio::load_sfx(SfxId id, const std::vector<uint8_t> &data) {
	ZoneScoped;

	WavClip clip;
	std::string err;
	if (!load_wav_from_memory(data.data(), data.size(), clip, err))
		throw std::runtime_error(std::string("cannot load audio ID ") + std::to_string((unsigned)id) + ": " + err);

	std::lock_guard<std::mutex> lk(m_mix);
	this->sfx.insert_or_assign(id, std::move(clip));
}

void Audio::play_sfx(SfxId id, int loops) {
	ZoneScoped;

	if (!enable_sound || !is_open())
		return;

	SfxPriority prio = SfxPriority::low;
	auto pit = prios.find(id);
	if (pit != prios.end())
		prio = pit->second;

	switch (id) {
	case SfxId::bld_die_random:
		id = (SfxId)((unsigned)SfxId::bld_die1 + rand() % 3);
		break;
	case SfxId::villager_random:
		id = (SfxId)((unsigned)SfxId::villager1 + rand() % 7);
		break;
	case SfxId::villager_die_random:
		id = (SfxId)((unsigned)SfxId::villager_die1 + rand() % 10);
		break;
	case SfxId::villager_attack_random:
		id = (SfxId)((unsigned)SfxId::villager_attack1 + rand() % 4);
		break;
	case SfxId::melee_attack_random:
		id = (SfxId)((unsigned)SfxId::melee_attack1 + rand() % 4);
		break;
	case SfxId::archer_attack_random:
		id = (SfxId)((unsigned)SfxId::archer_attack1 + rand() % 4);
		break;
	case SfxId::cavalry_attack_random:
		id = (SfxId)((unsigned)SfxId::cavalry_attack1 + rand() % 2);
		break;
	case SfxId::siege_attack_random:
		id = (SfxId)((unsigned)SfxId::siege_attack1 + rand() % 3);
		break;
	case SfxId::priest_attack_random:
		id = (SfxId)((unsigned)SfxId::priest_attack1 + rand() % 2);
		break;
	case SfxId::invalid_select:
		id = SfxId::queue_error;
		break;
	}

	std::lock_guard<std::mutex> lk(m_mix);
	if (!is_open() || sfx.empty())
		return;

	auto it = sfx.find(id);
	if (it == sfx.end()) {
		fprintf(stderr, "%s: cannot play sfx id %d: not found\n", __func__, (int)id);
		return;
	}

	play_clip_locked(it->second, prio, loops);
}

}
