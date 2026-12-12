// Copyright 2026 ETF2L Contributors, davenonymous
//
// What a TF2 server reads of a gamedata file. SourceMod reads the file
// twice, first for the engine "orangebox_valve", then for "tf2", each time
// the game sections that apply to that engine in file order, into one table
// per kind: the value an entry has for a platform replaces the one read
// before, and an entry without a value for the platform leaves the earlier
// one in force. What the server ends up with is therefore the last value in
// that reading order, which this module works out for the Windows values
// and for the signatures that patches and addresses count from. Linux
// values are checked entry by entry, in every section the server reads.
#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "gamedata_recipes/gamedata.hpp"
#include "gamedata_recipes/platform.hpp"

namespace gamedata_recipes {

// Whether a TF2 server reads what stands at that place (an offset into the
// text) of a game section in either pass: in "*" and "tf" always; in
// "#default" unless a "#supported" section before it rules the engine out
// ("orangebox_valve" in the first pass, "tf2" in the second) or the game
// "tf". SourceMod reads the keys of "#supported" in order: a "game" key
// that matches counts unless an "engine" key before it did not match, and
// the other way round; one without keys rules everything out. Values of
// any other section are never checked.
bool tf2_reads(const GameSection &section, std::size_t at);

// The name reports give a value: "<Section>/<name>", the plain name for an
// offset.
std::string display_name(Section section, const std::string &name);

// The name reports give a signature: "Signatures/<name>".
std::string signature_display_name(const std::string &name);

// A "Signatures" entry as a TF2 server reads it: its value per platform
// key, the last in the reading order, with the library of the entry that
// gave it, since SourceMod looks a signature up in the library of the entry
// it read it from. game, game_section and library are those of the entry
// that is read last, where new keys are written.
struct SignatureEntry {
	std::string game;
	std::string name;
	std::string library = "server"; // SourceMod's default
	std::map<std::string, std::string> values;
	std::size_t game_section = 0;
	std::map<std::string, std::string> libraries = {}; // per key of a non-empty value
	std::size_t at = 0;                                // where its first key stands in the text

	// The library SourceMod looks the platform's signature up in: that of
	// the entry its value comes from, or, for a platform without a value,
	// that of the entry new keys are written into.
	const std::string &library_on(Platform platform) const {
		const auto found = libraries.find(platform_key(platform));
		return found != libraries.end() ? found->second : library;
	}
};

// The entries of one name in one section, per platform key, read likewise.
struct ValueGroup {
	Section section;
	std::string game;
	std::string name;
	std::map<std::string, const OffsetEntry *> by_platform;
	std::size_t game_section = 0;
	std::size_t at = 0; // where its first value stands in the text
};

// One per name, in the order the last-read entries stand in the file. An
// entry without any platform key stays: a recipe may compute one.
std::vector<SignatureEntry> tf2_signature_entries(const GamedataFile &gamedata);

// One per section and name, likewise. The groups point into gamedata.
std::vector<ValueGroup> tf2_value_groups(const GamedataFile &gamedata);

// The entry of that name, nullptr for none.
const SignatureEntry *signature_named(const std::vector<SignatureEntry> &entries, const std::string &name);

// The symbol the entry's value on the platform names ("@<symbol>" without
// the "@"): what a TF2 server on Linux resolves the signature to. Empty when
// the value is a byte signature or there is none.
std::string symbol_on(const SignatureEntry &entry, Platform platform);

// The Linux value a Windows platform is worked out against: that of its
// partner or, in a file without linux64 values, the linux one (symbols and
// vtable indices are the same in both Linux binaries). nullptr for neither.
// linux_reference_platform: the platform of that value, none for neither.
template <typename Value>
std::optional<Platform> linux_reference_platform(const std::map<std::string, Value> &by_platform,
                                                 Platform windows_platform) {
	for (const Platform candidate : {linux_partner(windows_platform), Platform::Linux}) {
		if (by_platform.count(platform_key(candidate)) != 0) {
			return candidate;
		}
	}
	return std::nullopt;
}

template <typename Value>
const Value *linux_reference(const std::map<std::string, Value> &by_platform, Platform windows_platform) {
	const auto platform = linux_reference_platform(by_platform, windows_platform);
	return platform ? &by_platform.at(platform_key(*platform)) : nullptr;
}

// The Linux symbol of a signature entry that a Windows platform's function
// is the counterpart of: its linux_reference when that is an "@<symbol>",
// without the "@"; empty otherwise.
std::string linux_symbol(const SignatureEntry &entry, Platform windows_platform);

} // namespace gamedata_recipes
