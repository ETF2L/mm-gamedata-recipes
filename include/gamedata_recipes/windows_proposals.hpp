// Copyright 2026 ETF2L Contributors, davenonymous
//
// The Windows recipes a gamedata file still lacks, and those the tools can
// prove by themselves: the signature of a Linux symbol's counterpart, and
// the Windows index of a virtual function whose Linux index the file
// holds. A proposal is proven by computing it the way gamedata-check
// computes the recipe it renders (windows_recipes.hpp), so a proposed
// recipe gives the value it was proposed for.
#pragma once

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "gamedata_recipes/gamedata.hpp"
#include "gamedata_recipes/platform.hpp"
#include "gamedata_recipes/recipes.hpp"
#include "gamedata_recipes/server_binaries.hpp"

namespace gamedata_recipes {

// The vtable recipe of an offset that is the index of a virtual function.
struct VtableRecipe {
	Library library;
	std::string class_name;
	std::string method; // the Linux symbol in the slot
};

// What the tools say about one value, or one signature, that lacks a
// Windows recipe on at least one Windows platform.
struct Proposal {
	enum class Kind { Signature, VtableIndex };

	Kind kind;
	std::string name;  // the entry's
	std::string game;  // of the entry that counts, see tf2_gamedata.hpp
	std::string title; // as reports show it (display_name)
	// The platforms that lack a recipe and whose value the tools can prove:
	// the new recipe has a table for each.
	std::set<Platform> provable = {};
	// The platforms that lack a recipe the tools cannot write, with why.
	std::map<Platform, std::string> unprovable = {};
	// The library of the new recipe. Of a signature: the one SourceMod looks
	// the first provable platform's signature up in, and in libraries that
	// of each provable platform. Of a vtable index: the recipe's, with the
	// recipe in vtable, when a platform is provable.
	std::string library = {};
	std::map<Platform, std::string> libraries = {};
	std::optional<VtableRecipe> vtable = {};
	// The name has a recipe already: the proposal is another table of it.
	bool name_has_recipe = false;
	// The "games" the new recipe needs to apply to the entry's game
	// section; none when it applies anyway.
	std::optional<std::string> games = {};
};

// The proposals for a file and its recipes, signatures first, then the
// offsets, patches and addresses, each in file order. Keys and values of
// every platform are left out: no Windows recipe computes them. Throws
// what ServerBinaries throws.
std::vector<Proposal> propose_windows_recipes(const GamedataFile &gamedata, const std::vector<Recipe> &recipes,
                                              ServerBinaries &binaries);

// The recipe text of a proposal: comments that say what is unprovable and
// why, and the recipe table of what is provable, followed by an empty line.
std::string proposal_text(const Proposal &proposal);

} // namespace gamedata_recipes
