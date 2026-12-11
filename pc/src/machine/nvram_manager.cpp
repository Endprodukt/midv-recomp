#include "nvram_manager.h"
#include "cmos.h"
#include "default_nvram.h"
#include "default_world_nvram.h"
#include "default_offroad_nvram.h"
#include "../config/settings.h"

#include <filesystem>
#include <vector>

bool prepare_version_nvram(const Settings &settings, const std::string &version, const std::string &path)
{
	const bool world = version.rfind("world-", 0) == 0;
	std::vector<uint32_t> nv;
	if (version.rfind("offroad-", 0) == 0)
	{
		// Off Road Challenge: World's format (cells of four words, the sum in cell 53). A file that is missing or does not
		// add up is replaced by the template; the calibration is fixed as in the other games.
		bool changed = false;
		if (!cmos::load_file(path, nv) || !cmos::world_checksum_ok(nv))
		{
			nv.assign(cmos::WORDS, 0xffffffffu);
			fill_offroad_default_nvram(nv);
			changed = true;
		}
		for (const auto &c : kOffroadCalibration)
			if (cmos::get_world(nv, c[0]) != uint32_t(c[1])) { cmos::set_world(nv, c[0], uint32_t(c[1])); changed = true; }
		for (const auto &[index, value] : settings.adjustments_offroad)
			if (cmos::get_world(nv, index) != uint32_t(value)) { cmos::set_world(nv, index, uint32_t(value)); changed = true; }
		if (!cmos::world_checksum_ok(nv)) { cmos::fix_world_checksum(nv); changed = true; }
		if (!changed && std::filesystem::exists(path)) return true;
		std::error_code ec;
		std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
		return !ec && cmos::save_file(path, nv);
	}
	bool loaded = cmos::load_file(path, nv) && (world || cmos::checksum_ok(nv));
	if (!loaded)
	{
		// Bring existing saves along once when upgrading to per-version files.
		std::string legacy = world ? (version == "world-2.5" ? "cruisn_world" :
			"cruisn_world_" + version.substr(6)) : "cruisn_usa";
		for (char &ch : legacy) if (ch == '.') ch = '_';
		legacy += ".nv";
		const auto old_path = std::filesystem::path(path).parent_path().parent_path() / legacy;
		loaded = cmos::load_file(old_path.string(), nv) && (world || cmos::checksum_ok(nv));
	}
	if (!loaded)
	{
		nv.assign(cmos::WORDS, 0xffffffffu);
		if (world) fill_world_default_nvram(nv, version);
		else
		{
			for (const NvPair &p : kDefaultNvram) if (p.index < nv.size()) nv[p.index] = p.value;
			cmos::set(nv, cmos::ADJ_FREE_PLAY, 1);
		}
	}
	bool changed = !loaded;
	if (world)
	{
		std::vector<uint32_t> reference(cmos::WORDS);
		fill_world_default_nvram(reference, version);
		for (const int i : {15, 19, 23, 27, 35, 39})
			if (nv[i] != reference[i]) { cmos::set_world(nv, i / 4, reference[i]); changed = true; }
		// (free play is the default; a save made before that was the default follows unless the launcher's Game page set it)
		if (!settings.adjustments_world.count(26) && cmos::get_world(nv, 26) != 1) { cmos::set_world(nv, 26, 1); changed = true; }
		for (const auto &[index, value] : settings.adjustments_world)
		{
			if (version == "world-1.3" && index == 47) continue;
			if (cmos::get_world(nv, index) != uint32_t(value)) { cmos::set_world(nv, index, uint32_t(value)); changed = true; }
		}
		if (!cmos::world_checksum_ok(nv)) { cmos::fix_world_checksum(nv); changed = true; }
	}
	else
	{
		for (const NvPair &p : kDefaultNvram)
			if (p.index >= 8 && p.index < 32 && nv[p.index] != p.value) { nv[p.index] = p.value; changed = true; }
		for (const auto &[index, value] : settings.adjustments_usa)
			if (cmos::get(nv, index) != uint32_t(value)) { cmos::set(nv, index, uint32_t(value)); changed = true; }
		if (!cmos::checksum_ok(nv)) { cmos::fix_checksum(nv); changed = true; }
	}
	if (!changed && std::filesystem::exists(path)) return true;
	std::error_code ec;
	std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
	if (ec || !cmos::save_file(path, nv)) return false;
	std::vector<uint32_t> check;
	if (!cmos::load_file(path, check)) return false;
	for (const auto &[index, value] : world ? settings.adjustments_world : settings.adjustments_usa)
	{
		if (version == "world-1.3" && index == 47) continue;
		if ((world ? cmos::get_world(check, index) : cmos::get(check, index)) != uint32_t(value)) return false;
	}
	return true;
}
