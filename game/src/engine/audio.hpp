#pragma once

#include <SDL3/SDL.h>

#include <cstddef>
#include <cstdint>

#include <memory>
#include <map>
#include <string>
#include <mutex>
#include <optional>
#include <vector>

class IniParser;
typedef struct _fluid_hashtable_t fluid_settings_t;
typedef struct _fluid_synth_t fluid_synth_t;
typedef struct _fluid_player_t fluid_player_t;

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
	let_go, //???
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
};

struct WavClip {
	SDL_AudioSpec spec{};
	std::vector<uint8_t> pcm;
};

struct SfxChannel {
	SDL_AudioStream *stream = nullptr;
	SfxPriority prio = SfxPriority::low;
	Uint64 last_used = 0;
};

class Audio final {
	int freq, channels;
	SDL_AudioFormat format;
	SDL_AudioDeviceID device = 0;

	// Music (FluidSynth MIDI -> SDL_AudioStream, or WAV fallback)
	std::mutex m_music;
	SDL_AudioStream *music_stream = nullptr;
	fluid_settings_t *fluid_settings = nullptr;
	fluid_synth_t *fluid_synth = nullptr;
	fluid_player_t *fluid_player = nullptr;
	bool music_loaded = false;
	bool music_playing = false;
	bool music_is_wav = false;
	WavClip music_wav;
	size_t music_wav_pos = 0;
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
	std::map<SfxId, WavClip> sfx;

	static void SDLCALL music_callback(void *userdata, SDL_AudioStream *stream, int additional_amount, int total_amount);
	void fill_music(SDL_AudioStream *stream, int additional_amount);
	void stop_music_locked();
	bool start_midi_locked(const char *file, int loops);
	void play_clip_locked(const WavClip &clip, SfxPriority prio, int loops);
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
	void play_sfx(SfxId id, int loops=0);
};

}
