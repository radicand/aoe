#include "legacy.hpp"

#include "../engine.hpp"

#include <cassert>

namespace aoe {
namespace io {

static std::string load_string(PE &dll, StrId id) {
	return dll.load_string((res_id)id);
}

void LanguageData::civ_add(PE &dll, res_id &tbl, StrId civid) {
	std::string civname = load_string(dll, civid);
	auto ins = civs.emplace(std::piecewise_construct, std::forward_as_tuple(civname), std::forward_as_tuple());
	assert(ins.second);

	std::vector<std::string> &names = civs.at(civname);
	
	int count = std::stoi(dll.load_string(tbl));
	int max = 10;

	if (count >= max) // number is included, so max - 1 is the limit
		throw std::runtime_error("civ names overflow");

	for (int i = 0; i < count; ++i) {
		std::string name = dll.load_string(tbl + 1 + i);
		if (!name.empty())
			names.emplace_back(name);
	}

	this->tbl[civid] = load_string(dll, civid);

	// adjust for next group
	tbl += max;
}

void LanguageData::collect_civs(std::vector<std::string> &lst) {
	lst.clear();
	for (auto kv : civs)
		lst.emplace_back(kv.first);
}

void LanguageData::load(PE &dll) {
	civs.clear();
	tbl.clear();
	age_names.clear();

#define loadstr(id) tbl[id] = load_string(dll, id)
	// main menu
	loadstr(StrId::main_copy1);
	loadstr(StrId::main_copy2a);
	loadstr(StrId::main_copy2b);
	loadstr(StrId::main_copy3);

	loadstr(StrId::btn_cancel);

	for (unsigned id : {
		3001u, 3002u, 3003u, 3004u, 3005u, 3013u, 3014u, 4202u, 4203u, 4204u, 4301u, 4302u, 4303u, 4304u,
		6002u, 6008u, 6010u, 6012u, 6013u, 6015u, 6016u, 6017u,
		6083u, 6088u, 6106u, 6107u, 6117u, 6119u, 6131u, 6132u, 6153u, 6154u,
		6160u, 6162u, 6170u, 6171u, 6172u, 6173u, 6174u, 6175u, 6176u, 6177u, 6178u, 6179u,
		6180u, 6181u, 6182u, 6183u, 6184u, 6185u, 6186u, 6187u, 6188u, 6189u, 6190u, 6192u, 6193u, 6195u,
		6255u, 6297u, 6298u, 6299u, 6300u, 6334u, 6335u, 6337u, 6338u, 6339u, 6340u, 6341u, 6342u,
		8009u, 8010u, 8015u, 8048u, 8055u, 8063u, 8064u, 8065u,
		39465u, 39472u, 39547u, 39552u, 39569u, 39570u, 39581u, 39583u, 39596u, 39607u, 39618u,
		39624u, 39626u, 39656u, 39657u, 39659u, 39719u, 39761u, 39762u, 39763u, 39764u, 39798u
	})
		tbl[(StrId)id] = dll.load_string(id);

	// ages
	age_names.emplace_back(loadstr(StrId::age_nomad));
	age_names.emplace_back(loadstr(StrId::age_stone));
	age_names.emplace_back(loadstr(StrId::age_tool));
	age_names.emplace_back(loadstr(StrId::age_bronze));
	age_names.emplace_back(loadstr(StrId::age_iron));
	age_names.emplace_back(loadstr(StrId::age_postiron));
#undef loadstr

	// civilizations
	res_id tbl = (res_id)StrId::btn_civtbl;

	civ_add(dll, tbl, StrId::civ_egyptian);
	civ_add(dll, tbl, StrId::civ_greek);
	civ_add(dll, tbl, StrId::civ_babylonian);
	civ_add(dll, tbl, StrId::civ_assyrian);
	civ_add(dll, tbl, StrId::civ_minoan);
	civ_add(dll, tbl, StrId::civ_hittite);
	civ_add(dll, tbl, StrId::civ_phoenician);
	civ_add(dll, tbl, StrId::civ_sumerian);
	civ_add(dll, tbl, StrId::civ_persian);
	civ_add(dll, tbl, StrId::civ_shang);
	civ_add(dll, tbl, StrId::civ_yamato);
	civ_add(dll, tbl, StrId::civ_choson);

	collect_civs(civ_names);
}

std::string LanguageData::find(StrId id) {
	return find(id, "???");
}

std::string LanguageData::find(StrId id, const std::string &def) {
	auto it = tbl.find(id);
	return it == tbl.end() ? def : it->second;
}

std::string LanguageData::find_id(unsigned id, const std::string &def) {
	auto it = tbl.find((StrId)id);
	if (it == tbl.end() || it->second.empty() || it->second == "???")
		return def;
	return it->second;
}

}

std::string Engine::txt(StrId id) {
	return old_lang.find(id);
}

}
