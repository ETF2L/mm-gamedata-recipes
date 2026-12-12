// Copyright 2026 ETF2L Contributors, davenonymous
//
// Checking the Windows values of a gamedata file against the Windows tables
// of its recipes, and writing what they compute: the counterpart of
// check.hpp for "windows" and "windows64". A Windows value is computed with
// the Linux binary of the same build as the guide (windows_recipes.hpp), so
// each needs two binaries.
//
// Unlike a Linux value, a Windows value can be text (a signature) and can be
// missing from the file while its recipe computes it; so the findings carry
// their own edits.
#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "gamedata_recipes/analysis.hpp"
#include "gamedata_recipes/check.hpp"
#include "gamedata_recipes/counterparts.hpp"
#include "gamedata_recipes/gamedata.hpp"
#include "gamedata_recipes/recipes.hpp"
#include "gamedata_recipes/server_binaries.hpp"
#include "gamedata_recipes/tf2_gamedata.hpp"
#include "gamedata_recipes/windows_recipes.hpp"

namespace gamedata_recipes {

// What the recipe of that name computes on a platform, when it applies to
// the game; nullptr otherwise.
const PlatformRecipe *recipe_for(const std::vector<Recipe> &recipes, const std::string &name, const std::string &game,
                                 Platform platform);

// A value to write into the gamedata file.
struct WindowsEdit {
	// A key of an "Offsets" or "Signatures" entry, new or replaced.
	KeyedSection section = KeyedSection::Offsets;
	std::size_t game_section = 0;
	std::string name;
	std::string key;
	std::string text;
	// Or, with entry set, a new number for a value that exists: it keeps the
	// notation of the old one.
	const OffsetEntry *entry = nullptr;
	long number = 0;
};

// What a Windows table of a recipe says about its value.
struct WindowsFinding {
	enum class Status {
		Ok,      // the file's value is what the recipe computes
		Differs, // it is another; edit holds the recipe's
		Missing, // the file has none; edit holds the recipe's
		Skipped, // a binary the recipe needs is not there
		Failed,  // the recipe computes nothing, or what it computes cannot be written
	};
	Status status;
	Platform platform;
	std::string game;
	std::string name; // as reports show it: "Signatures/<name>", "MemPatches/<name>", ..., "<name>" for an offset
	// Ok: the value as written. Differs: "<old> -> <new>". Missing: the new
	// value. Skipped, Failed: why.
	std::string detail;
	std::optional<WindowsEdit> edit;
};

// One finding per Windows platform of every value that a recipe has a
// Windows table for: signatures first, then the other values, each in file
// order. The findings point into the gamedata file.
std::vector<WindowsFinding> check_windows(const GamedataFile &gamedata, const std::vector<Recipe> &recipes,
                                          ServerBinaries &binaries);

// The file's text with edits of some findings applied, and which findings
// those were (indices).
struct NextEdits {
	std::string text;
	std::vector<std::size_t> applied;
};

// The next step of writing what the findings found: one new or replaced
// key, or else every new number. A key moves the text behind it, and the
// place of a patch counts from its signature, so the file is to be read and
// checked again after each step until there is nothing left to apply
// (none).
std::optional<NextEdits> with_next_edits(const GamedataFile &gamedata, const std::vector<WindowsFinding> &findings);

} // namespace gamedata_recipes
