// Copyright 2026 ETF2L Contributors, davenonymous
//
// The recipes a gamedata file still lacks, and those the tools can prove by
// themselves: the Windows signature of a Linux symbol's counterpart, the
// index of a virtual function whose Linux index the file holds (on Linux and
// on Windows), and on Linux the offset of a member that a getter or setter
// named after it reads or writes, in two recipes of different accessors when
// there are two. A proposal is proven by computing it the
// way gamedata-check computes the recipe it renders (offsets.hpp,
// windows_recipes.hpp): a proposed recipe gives the value it was proposed
// for, and on Linux the value the file has.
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
	std::string method; // the Linux symbol of the function in the slot
	// The base whose part's vtable holds the slot, as "part" names it; none:
	// the primary vtable.
	std::optional<std::string> part = {};
};

// The member recipe of an offset that a getter returns or a setter stores
// its argument into, on Linux.
struct MemberRecipe {
	Library library;
	std::string function; // the mangled symbol
	bool is_setter = false;
	// The pattern that finds the offset, per Linux platform it is proven on.
	std::map<Platform, std::string> patterns;
	// The Linux platforms the table names in tables of their own, so that
	// it applies to them alone: all of its platforms, unless one pattern
	// computes every Linux value of the file. Empty: the table applies to
	// every Linux platform.
	std::set<Platform> linux_tables = {};
};

// What the tools say about one value, or one signature, that lacks a recipe
// on at least one of the platforms proposed for.
struct Proposal {
	enum class Kind { Signature, VtableIndex, Member };

	Kind kind;
	std::string name;  // the entry's
	std::string game;  // of the entry that counts, see tf2_gamedata.hpp
	std::string title; // as reports show it (display_name)
	// The platforms whose value the tools can prove and that lack a recipe,
	// or, of a member, have one reading that is no vtable index: the new
	// tables compute each, so that it has two readings where there are two.
	std::set<Platform> provable = {};
	// The platforms that lack a recipe the tools cannot write, with why.
	std::map<Platform, std::string> unprovable = {};
	// The library of the new recipe. Of a signature: the one SourceMod looks
	// the first provable platform's signature up in, and in libraries that
	// of each provable platform. Of a vtable index: the recipe's. Of a
	// member: that of its first table (each table names its own).
	std::string library = {};
	std::map<Platform, std::string> libraries = {};
	std::optional<VtableRecipe> vtable = {};
	// Of a member: a table per recipe, each reading another accessor than
	// the other tables and the name's recipes, until each provable platform
	// has two readings or no accessor is left.
	std::vector<MemberRecipe> members = {};
	// Of a vtable index: the Linux platforms the new table names in tables of
	// their own, so that it applies to them alone: those of the file's Linux
	// values the recipe computes, when it does not compute all of them.
	// Empty: the table applies to every Linux platform.
	std::set<Platform> linux_tables = {};
	// The name has a recipe already: the proposal is another table of it.
	bool name_has_recipe = false;
	// The proposal has two tables, or another proposal of the same run has a
	// table of the name too (a signature and an offset of one name): all are
	// written as tables of an array, [["<name>"]].
	bool shares_name = false;
	// The "games" the new recipe needs to apply to the entry's game
	// section; none when it applies anyway.
	std::optional<std::string> games = {};
};

// The platforms with at least one binary in the folder. Throws what
// ServerBinaries::find throws.
std::set<Platform> platforms_with_binaries(ServerBinaries &binaries);

// The proposals for a file and its recipes on the platforms given,
// signatures first, then the offsets, patches, addresses and keys, each in
// file order. Signatures are Windows values only (a Linux signature is a
// symbol). Keys are proposed for on Linux only and only with platform
// sections: a key of every platform, and any key on Windows, has no recipe
// that writes it. Throws what ServerBinaries throws.
std::vector<Proposal> propose_recipes(const GamedataFile &gamedata, const std::vector<Recipe> &recipes,
                                      ServerBinaries &binaries, const std::set<Platform> &platforms);

// The number of tables proposal_text writes: none without a provable
// platform, one per recipe of a member, one otherwise.
std::size_t table_count(const Proposal &proposal);

// The recipe text of a proposal: comments that say what is unprovable and
// why, and the recipe table of what is provable, followed by an empty line.
std::string proposal_text(const Proposal &proposal);

} // namespace gamedata_recipes
