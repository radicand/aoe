#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <deque>
#include <set>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace aoe {

/**
 * Change this whenever something is added to, removed from or reordered in any serialize function,
 * or when entity types change. Older saves are refused then instead of being misread.
 */
static constexpr uint32_t save_version = 1;

/**
 * Reads or writes a saved game. The same serialize function is used in both directions, so they can't get out of step.
 * Throws std::runtime_error if there is not enough data.
 */
class SaveIO final {
	std::vector<uint8_t> buf;
	size_t pos = 0;
	bool m_loading;
public:
	SaveIO() : buf(), m_loading(false) {}
	explicit SaveIO(std::vector<uint8_t> data) : buf(std::move(data)), m_loading(true) {}

	bool loading() const noexcept { return m_loading; }
	size_t left() const noexcept { return buf.size() - pos; }
	const std::vector<uint8_t> &data() const noexcept { return buf; }

	void raw(void *ptr, size_t n) {
		if (!n)
			return;
		if (!m_loading) {
			const uint8_t *p = (const uint8_t*)ptr;
			buf.insert(buf.end(), p, p + n);
			return;
		}
		check(n <= left());
		std::memcpy(ptr, buf.data() + pos, n);
		pos += n;
	}

	static void check(bool good) {
		if (!good)
			throw std::runtime_error("the saved game is damaged");
	}

	template<typename... Args> void operator()(Args&... args) { (io(args), ...); }

	/** Number of elements that follow, each of at least \a min_size bytes. */
	size_t count(size_t n, size_t min_size=1) {
		uint32_t v = (uint32_t)n;
		io(v);
		if (m_loading)
			check((uint64_t)v * min_size <= left());
		return v;
	}
private:
	void io(bool &v) {
		uint8_t b = v;
		raw(&b, 1);
		v = b != 0;
	}

	template<typename T> std::enable_if_t<std::is_arithmetic_v<T> || std::is_enum_v<T>> io(T &v) { raw(&v, sizeof v); }

	template<typename A, typename B> void io(std::pair<A, B> &p) {
		io(p.first);
		io(p.second);
	}

	void io(std::string &s) {
		s.resize(count(s.size()));
		raw(s.data(), s.size());
	}

	void io(std::vector<bool> &l) {
		l.resize(count(l.size()));
		for (size_t i = 0; i < l.size(); ++i) {
			bool b = l[i];
			io(b);
			l[i] = b;
		}
	}

	template<typename T> void io(std::vector<T> &l) {
		l.resize(count(l.size()));
		if constexpr (std::is_arithmetic_v<T>) {
			raw(l.data(), l.size() * sizeof(T));
		} else {
			for (T &v : l)
				io(v);
		}
	}

	template<typename T> void io(std::deque<T> &l) {
		l.resize(count(l.size()));
		for (T &v : l)
			io(v);
	}

	template<typename T, size_t N> void io(std::array<T, N> &l) {
		for (T &v : l)
			io(v);
	}

	template<typename T, size_t N> void io(T (&l)[N]) {
		for (T &v : l)
			io(v);
	}

	template<typename T> void io(std::set<T> &l) {
		std::vector<T> tmp(l.begin(), l.end());
		io(tmp);
		if (m_loading)
			l = std::set<T>(tmp.begin(), tmp.end());
	}
};

/** What the list of saved games shows. */
struct SaveInfo final {
	std::string file; // full path, UTF-8
	uint64_t match = 0; // same for all saves of one match
	std::string title;
	int64_t time = 0; // when it was saved, in seconds since 1970
	uint64_t ticks = 0;
	std::string civ;
	unsigned age = 1, players = 0, map_size = 0;
	bool usable = true; // false if it was made with another version
};

/** Contents of a saved game. */
struct SaveData final {
	SaveInfo info;
	std::vector<uint8_t> world, history, view;
};

/** Folder with saved games. Empty if there is none and it can't be made. */
std::string save_dir();
/** Full path for the one save of this match. */
std::string save_path(uint64_t match);
/** Tells which match this is. \a world is what World::serialize made. */
uint64_t save_match(const std::vector<uint8_t> &world);
/** Keep only the last good save of each match. */
void save_prune();
/** Remove all saves of a match, except \a file. */
void save_keep_only(uint64_t match, const std::string &file);
/** All saved games, the last one first. */
std::vector<SaveInfo> save_list();
/** Throws std::runtime_error if it can't be written. An older save with the same name is only replaced if all went well. */
void save_write(const std::string &file, SaveData &data);
/** Throws std::runtime_error if it can't be read or is damaged. */
SaveData save_read(const std::string &file);
bool save_remove(const std::string &file);
/** Title for a match that the player has not named. */
std::string default_title(const SaveInfo &info);
/** Empty if the player has not named it. */
std::string chosen_title(const SaveInfo &info);
const char *age_name(unsigned age);

}
