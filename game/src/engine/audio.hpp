#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <cstddef>
#include <cstdint>

#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

class IniParser;
struct tsf;
struct tml_message;

namespace aoe {

enum class MusicId {
	menu,
	success,
	fail,
	game,
};

enum class TauntId {
	yes,
	no,
	food,
	wood,
	gold,
	stone,
	ehh,
	nice_try,
	yay,
	in_town,
	owaah,
	join,
	disagree,
	start,
	alpha,
	attack,
	haha,
	mercy,
	hahaha,
	satisfaction,
	nice,
	wtf,
	get_out,
	let_go,
	yeah,
	max,
};

enum class SfxPriority {
	high,
	medium,
	low,
};

enum class SfxId {
	ui_click,
	hud_click,
	chat,
	towncenter,
	barracks,
	bld_die_random,
	bld_die1,
	bld_die2,
	bld_die3,
	player_resign,
	gameover_defeat,
	gameover_victory,
	villager_random,
	villager1,
	villager2,
	villager3,
	villager4,
	villager5,
	villager6,
	villager7,
	villager_die_random,
	villager_die1,
	villager_die2,
	villager_die3,
	villager_die4,
	villager_die5,
	villager_die6,
	villager_die7,
	villager_die8,
	villager_die9,
	villager_die10,
	villager_attack_random,
	villager_attack1,
	villager_attack2,
	villager_attack3,
	villager_attack4,
	villager_spawn,
	worker_wood_attack,
	worker_miner_attack,
	worker_berries_attack,
	melee_spawn,
	melee_attack_random,
	melee_attack1,
	melee_attack2,
	melee_attack3,
	melee_attack4,
	archer_attack_random,
	archer_attack1,
	archer_attack2,
	archer_attack3,
	archer_attack4,
	cavalry_attack_random,
	cavalry_attack1,
	cavalry_attack2,
	elephant_attack,
	siege_attack_random,
	siege_attack1,
	siege_attack2,
	siege_attack3,
	ship_attack,
	priest,
	priest_attack_random,
	priest_attack1,
	priest_attack2,
	queue_error,
	invalid_select,

	// Semantic event, building, work, and unit archetype cues
	age_advance,
	research_complete,
	building_complete,
	farm_expired,
	conversion_warn,
	conversion_done,
	wonder_started,
	wonder_completed,
	wonder_destroyed,
	tribute,

	bld_house,
	bld_granary,
	bld_storage,
	bld_dock,
	bld_market,
	bld_farm,
	bld_archery,
	bld_stable,
	bld_academy,
	bld_siege,
	bld_temple,
	bld_gov,
	bld_tower,
	bld_wall,
	bld_wonder,
	bld_foundation,

	worker_build,
	worker_farm,
	worker_fish,
	worker_hunt,

	military_select,
	archer_select,
	cavalry_select,
	elephant_select,
	siege_select,
	ship_select,

	villager_move,
	military_move,
	archer_move,
	cavalry_move,
	elephant_move,
	priest_move,
	siege_move,
	ship_move,

	archer_spawn,
	cavalry_spawn,
	elephant_spawn,
	siege_spawn,
	ship_spawn,
	priest_spawn,

	catapult_attack,
	ballista_attack,
	boulder_hit,
	lion_attack,
	gator_attack,

	cavalry_die,
	elephant_die,
	animal_die,
	siege_die,
	ship_die,

	amb_water,
	amb_forest,
	amb_wind,
};

struct WavClip {
	int freq = 48000;
	int channels = 2; // 1 or 2, stored as float32 samples in [-1, 1]
	std::vector<float> samples;

	bool empty() const noexcept { return samples.empty(); }
};

struct SfxBank {
	std::vector<WavClip> clips;
	float gain = 1.0f;
	float pitch_jitter = 0.0f;
	Uint64 cooldown_ms = 0;
	Uint64 last_played_ms = 0;
	unsigned last_idx = ~0u;
	std::optional<SfxId> fallback;
};

struct SfxChannel {
	SDL_AudioStream *stream = nullptr;
	SfxPriority prio = SfxPriority::low;
	Uint64 last_used = 0;
};

struct StereoReverb {
	struct Comb {
		std::vector<float> buf;
		size_t pos = 0;
		float filter_store = 0.0f;
		float feedback = 0.80f;
		float damp1 = 0.32f;
		float damp2 = 0.68f;

		void init(size_t len, float fb, float damp);
		void clear();
		inline float process(float in) noexcept;
	};
	struct Allpass {
		std::vector<float> buf;
		size_t pos = 0;
		float feedback = 0.5f;

		void init(size_t len);
		void clear();
		inline float process(float in) noexcept;
	};

	std::array<Comb, 4> comb_l, comb_r;
	std::array<Allpass, 2> allpass_l, allpass_r;
	float wet = 0.24f;
	float dry = 0.92f;
	bool initialized = false;

	void init(int sample_rate);
	void clear();
	void process_stereo(float *interleaved, int frames) noexcept;
};

class Audio final {
	int freq, channels;
	SDL_AudioFormat format;
	SDL_AudioDeviceID device = 0;

	// Music (Embedded TinySoundFont SF2/SF3 + TinyMidiLoader, or WAV/OGG stream)
	std::mutex m_music;
	SDL_AudioStream *music_stream = nullptr;
	tsf *midi_synth = nullptr;
	tml_message *midi_head = nullptr;
	tml_message *midi_cursor = nullptr;
	double midi_msec = 0.0;
	StereoReverb midi_reverb;
	bool music_loaded = false;
	bool music_playing = false;
	bool music_is_pcm = false;
	WavClip music_pcm;
	size_t music_pcm_frame = 0;
	int music_loops = 0;
	std::string soundfont_path;

	bool enable_music, enable_sound;
	float music_vol, sfx_vol;
	std::string music_file;
	std::vector<std::string> playlist;
	unsigned playlist_i = 0;
	bool playlist_on = false;

	std::mutex m_mix;
	std::vector<SfxChannel> sfx_channels;
	Uint64 play_seq = 0;
	std::map<TauntId, WavClip> taunts;
	std::map<SfxId, SfxBank> sfx;

	static void SDLCALL music_callback(void *userdata, SDL_AudioStream *stream, int additional_amount, int total_amount);
	void fill_music(SDL_AudioStream *stream, int additional_amount);
	void stop_music_locked();
	bool ensure_soundfont_locked();
	bool start_midi_locked(const char *file, int loops);
	void reset_midi_channels_locked();
	void play_clip_locked(const WavClip &clip, SfxPriority prio, int loops, float gain_scale = 1.0f, float pan = 0.0f, float pitch_mul = 1.0f);
	SfxId resolve_sfx_id_locked(SfxId id) const;
public:
	std::map<MusicId, std::string> jukebox;

	bool play_taunts;

	Audio();
	~Audio();

	constexpr bool is_open() const noexcept { return device != 0; }

	void open(int chunksz);
	void open(int freq, SDL_AudioFormat format, int channels, int chunksz);
	void shutdown();
	void pause();
	void resume();
	void load(IniParser&);

	/** Configure preferred SoundFont (.sf3 or .sf2) path for portable MIDI synthesis. */
	void set_soundfont(const std::string &path);

	/** Force stop all audio playing. */
	void panic();
	/** Force stop all audio playing and clear audio caches. */
	void reset();

	void play_music(const char *file, int loops=0);
	void play_music(MusicId id, int loops=0);
	void tick_music();
	void next_music_track();
	unsigned music_track() const noexcept;
	unsigned music_track_count() const noexcept;

	void stop_music();

	void set_enable_music(bool);
	void set_enable_sound(bool);

	void set_music_volume(double); // [0, 1]
	void set_sound_volume(double); // [0, 1]

	constexpr bool is_enabled_music() const noexcept { return enable_music; }
	constexpr bool is_enabled_sound() const noexcept { return enable_sound; }

	constexpr float get_music_volume() const noexcept { return music_vol; }
	constexpr float get_sound_volume() const noexcept { return sfx_vol; }

	void load_taunt(TauntId id, const char *file);
	void load_taunt(TauntId id, const std::vector<uint8_t> &data);
	void play_taunt(TauntId id);

	/** Check if text should trigger taunt sound effect. */
	std::optional<TauntId> is_taunt(const std::string&);

	void load_sfx(SfxId id, const std::vector<uint8_t> &data);
	void clear_sfx_bank(SfxId id);
	void add_sfx_variation(SfxId id, const std::vector<uint8_t> &data);
	void configure_sfx_bank(SfxId id, float gain, float pitch_jitter, Uint64 cooldown_ms, std::optional<SfxId> fallback = std::nullopt);
	bool has_sfx(SfxId id) const;

	void play_sfx(SfxId id, int loops=0);
	void play_sfx_spatial(SfxId id, float gain_scale, float pan, int loops=0);

	static std::optional<SfxId> sfx_id_from_name(const std::string &name);
};

}
