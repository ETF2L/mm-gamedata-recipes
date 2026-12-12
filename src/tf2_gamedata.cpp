// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/tf2_gamedata.hpp"

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>

namespace gamedata_recipes {

namespace {

constexpr std::string_view kGame = "tf";

// The engines SourceMod reads a gamedata file for on a TF2 server, in the
// order of its two passes: the base engine of TF2 first, then TF2's own.
constexpr std::array<std::string_view, 2> kEngines = {"orangebox_valve", "tf2"};

// Whether a "#supported" section lets SourceMod read on in its "#default"
// section, in the pass for that engine. It reads the keys in order: a
// matching "game" turns reading on unless an "engine" before it did not
// match, a matching "engine" likewise; nothing turns it off again, and a
// section without keys never turns it on.
bool supports(const SupportedSection &supported, std::string_view engine) {
	bool had_game = false, matched_game = false, had_engine = false, matched_engine = false;
	bool is_read = false;
	for (const auto &[key, value] : supported.keys) {
		if (key == "game") {
			had_game = true;
			matched_game = matched_game || value == kGame;
			is_read = is_read || (matched_game && (!had_engine || matched_engine));
		} else if (key == "engine") {
			had_engine = true;
			matched_engine = matched_engine || value == engine;
			is_read = is_read || (matched_engine && (!had_game || matched_game));
		}
	}
	return is_read;
}

// Whether SourceMod reads what stands at that place of the section in the
// pass for that engine. Only a "#default" section heeds its "#supported"
// sections: one that does not support the engine makes SourceMod skip the
// rest of the section, so what stands before it is read all the same.
bool is_read_for_engine(const GameSection &section, std::string_view engine, std::size_t at) {
	if (section.name == "*" || section.name == kGame) {
		return true;
	}
	if (section.name != "#default") {
		return false;
	}
	return std::all_of(section.supported.begin(), section.supported.end(), [&](const SupportedSection &supported) {
		return supported.end > at || supports(supported, engine);
	});
}

// Groups (SignatureEntry or ValueGroup, in file order, at most one per game
// section and identity) as a TF2 server reads them: one per identity, the
// one read last, after take_earlier(later, earlier) has given it what it
// lacks of the one read before. The result is in the file order of the
// groups that were read last; groups of sections the server does not read
// are left out.
template <typename Group, typename IsSame, typename TakeEarlier>
std::vector<Group> read_by_tf2(const GamedataFile &gamedata, const std::vector<Group> &groups, IsSame is_same,
                               TakeEarlier take_earlier) {
	const auto &sections = gamedata.game_sections();
	std::vector<std::pair<std::size_t, Group>> read; // the file index of the group read last, the merged group
	// The two passes, each over the sections in file order.
	for (const std::string_view engine : kEngines) {
		for (std::size_t index = 0; index < groups.size(); ++index) {
			const Group &group = groups[index];
			if (!is_read_for_engine(sections[group.game_section], engine, group.at)) {
				continue;
			}
			const auto earlier = std::find_if(read.begin(), read.end(),
			                                  [&](const auto &candidate) { return is_same(candidate.second, group); });
			if (earlier == read.end()) {
				read.emplace_back(index, group);
				continue;
			}
			Group later = group;
			take_earlier(later, earlier->second);
			*earlier = {index, std::move(later)};
		}
	}
	std::stable_sort(read.begin(), read.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
	std::vector<Group> result;
	for (auto &[index, group] : read) {
		result.push_back(std::move(group));
	}
	return result;
}

} // namespace

bool tf2_reads(const GameSection &section, std::size_t at) {
	return std::any_of(kEngines.begin(), kEngines.end(),
	                   [&](std::string_view engine) { return is_read_for_engine(section, engine, at); });
}

std::string display_name(Section section, const std::string &name) {
	return section == Section::Offsets ? name : std::string(section_key(section)) + "/" + name;
}

std::string signature_display_name(const std::string &name) {
	return "Signatures/" + name;
}

std::vector<SignatureEntry> tf2_signature_entries(const GamedataFile &gamedata) {
	std::vector<SignatureEntry> entries;
	for (const SignatureKey &key : gamedata.signature_keys()) {
		auto entry = std::find_if(entries.begin(), entries.end(), [&](const SignatureEntry &candidate) {
			return candidate.game_section == key.game_section && candidate.name == key.name;
		});
		if (entry == entries.end()) {
			entries.push_back({key.game, key.name, "server", {}, key.game_section});
			entries.back().at = key.at;
			entry = std::prev(entries.end());
		}
		if (key.key == "library") {
			entry->library = key.value;
		} else {
			entry->values[key.key] = key.value;
		}
	}
	for (SignatureEntry &entry : entries) {
		for (const auto &[key, value] : entry.values) {
			if (!value.empty()) {
				entry.libraries[key] = entry.library;
			}
		}
	}
	// An empty signature replaces nothing that was read before it; a value
	// taken from an earlier entry keeps that entry's library.
	return read_by_tf2(
	    gamedata, entries, [](const SignatureEntry &a, const SignatureEntry &b) { return a.name == b.name; },
	    [](SignatureEntry &later, const SignatureEntry &earlier) {
		    for (const auto &[key, value] : earlier.values) {
			    auto &own = later.values[key];
			    if (own.empty() && !value.empty()) {
				    own = value;
				    later.libraries[key] = earlier.libraries.at(key);
			    }
		    }
	    });
}

std::vector<ValueGroup> tf2_value_groups(const GamedataFile &gamedata) {
	std::vector<ValueGroup> groups;
	for (const OffsetEntry &entry : gamedata.entries()) {
		auto group = std::find_if(groups.begin(), groups.end(), [&](const ValueGroup &candidate) {
			return candidate.section == entry.section() && candidate.game_section == entry.game_section &&
			       candidate.name == entry.name;
		});
		if (group == groups.end()) {
			groups.push_back({entry.section(), entry.game, entry.name, {}, entry.game_section, entry.at});
			group = std::prev(groups.end());
		}
		group->by_platform[entry.platform] = &entry;
	}
	return read_by_tf2(
	    gamedata, groups,
	    [](const ValueGroup &a, const ValueGroup &b) { return a.section == b.section && a.name == b.name; },
	    [](ValueGroup &later, const ValueGroup &earlier) {
		    later.by_platform.insert(earlier.by_platform.begin(), earlier.by_platform.end());
	    });
}

const SignatureEntry *signature_named(const std::vector<SignatureEntry> &entries, const std::string &name) {
	const auto entry = std::find_if(entries.begin(), entries.end(),
	                                [&](const SignatureEntry &candidate) { return candidate.name == name; });
	return entry != entries.end() ? &*entry : nullptr;
}

std::string symbol_on(const SignatureEntry &entry, Platform platform) {
	const auto value = entry.values.find(platform_key(platform));
	if (value == entry.values.end() || value->second.rfind('@', 0) != 0) {
		return {};
	}
	return value->second.substr(1);
}

std::string linux_symbol(const SignatureEntry &entry, Platform windows_platform) {
	const std::string *value = linux_reference(entry.values, windows_platform);
	return value != nullptr && value->rfind('@', 0) == 0 ? value->substr(1) : std::string();
}

} // namespace gamedata_recipes
