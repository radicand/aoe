#include "cheats.hpp"

#include "../server.hpp"
#include "production.hpp"
#include "resources.hpp"

#include <cctype>

namespace aoe {

static std::string upper(std::string s) {
	for (char &c : s)
		c = (char)std::toupper((unsigned char)c);
	return s;
}

static bool relaxed(const std::string &text, const char *code) {
	return text.find(code) != std::string::npos;
}

bool apply_cheat(World &world, unsigned player, const std::string &text) {
	if (!world.scn.cheating || player >= world.player_count())
		return false;

	std::string s = upper(text);
	while (!s.empty() && s.back() == ' ')
		s.pop_back();
	while (!s.empty() && s.front() == ' ')
		s.erase(s.begin());

	Player &p = world.player_at(player);

	if (relaxed(s, "STORMBILLY") || relaxed(s, "CONVERT THIS!") || relaxed(s, "BIG MOMMA")
		|| relaxed(s, "MINIWINSETT") || relaxed(s, "GRANTLINKSPENCE") || relaxed(s, "KING ARTHUR"))
		return true;

	if (s == "WOODSTOCK") {
		p.res.wood += 1000;
		p.res.clamp();
		world.mark_resources(player);
		return true;
	}
	if (s == "PEPPERONI PIZZA") {
		p.res.food += 1000;
		p.res.clamp();
		world.mark_resources(player);
		return true;
	}
	if (s == "COINAGE") {
		p.res.gold += 1000;
		p.res.clamp();
		world.mark_resources(player);
		return true;
	}
	if (s == "QUARRY") {
		p.res.stone += 1000;
		p.res.clamp();
		world.mark_resources(player);
		return true;
	}
	if (s == "STEROIDS") {
		p.steroids = !p.steroids;
		world.mark_resources(player);
		return true;
	}
	if (s == "REVEAL MAP") {
		p.explored = true;
		world.mark_resources(player);
		return true;
	}
	if (s == "NO FOG") {
		p.no_fog = true;
		world.mark_resources(player);
		return true;
	}
	if (s == "POW")
		return true;
	if (s == "HOYOHOYO") {
		p.priest_speed = true;
		world.mark_resources(player);
		return true;
	}
	if (s == "UPSIDFLINTMOBILE") {
		p.chariot_speed = true;
		world.mark_resources(player);
		return true;
	}
	if (s == "HOME RUN") {
		world.cheat_win(player);
		return true;
	}
	if (s == "HARIKARI" || s == "RESIGN") {
		world.cheat_resign(player);
		return true;
	}
	if (s == "DIEDIEDIE") {
		world.cheat_kill_enemies(player);
		return true;
	}
	if (s.size() == 5 && s.compare(0, 4, "KILL") == 0 && s[4] >= '1' && s[4] <= '9') {
		world.cheat_resign((unsigned)(s[4] - '0'));
		return true;
	}
	if (s == "GAIA" || s == "PHOTON MAN" || s == "E=MC2 TROOPER" || s == "JACK BE NIMBLE"
		|| s == "BIG BERTHA" || s == "FLYING DUTCHMAN" || s == "DARK RAIN" || s == "BLACK RIDER"
		|| s == "MEDUSA" || s == "ICBM" || s == "BIGDADDY" || s == "ZEUS")
		return true;

	return false;
}

}
