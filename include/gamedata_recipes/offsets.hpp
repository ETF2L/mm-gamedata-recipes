// Copyright 2026 ETF2L Contributors, davenonymous
//
// Evaluating the recipes of a gamedata file against its values, in four
// steps: selecting the entries the recipes compute (pure), validating each
// value's recipe before any binary is looked up (pure), reading the steps'
// values from the binaries and combining them into one outcome (pure), and
// placing a patch or an address in its function. The pipeline is the same
// for all four platforms (evaluate_value); only reading a step and placing
// a position differ between the Linux and the Windows binaries
// (StepReader).
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "gamedata_recipes/disassembly.hpp"
#include "gamedata_recipes/gamedata.hpp"
#include "gamedata_recipes/platform.hpp"
#include "gamedata_recipes/recipes.hpp"

namespace gamedata_recipes {

struct Outcome {
	enum class Status { Computed, MissingBinary, Failed };

	const OffsetEntry *entry; // nullptr: a Windows value the file does not have
	Platform platform;
	Status status;
	long value = 0;      // Computed
	std::string message; // MissingBinary, Failed
};

// The binary of a library on a platform, or nullptr when it is not there.
// May throw any std::exception (an ElfError for a file that is not a binary,
// std::bad_alloc when it does not fit in memory); that fails only the
// offsets that need it, as does any exception of evaluating a recipe.
using BinaryLookup = std::function<const ElfImage *(Library library, Platform platform)>;

// An entry the recipes compute, with the steps of its recipe for the entry's
// platform.
struct SelectedEntry {
	const OffsetEntry *entry;
	Platform platform;
	const std::vector<Step> *steps;
};

// The entries of the given platforms that have a recipe, in file order.
// Entries without a recipe, of other platforms, of platforms their recipe
// has no step for (a recipe with only a "linux" subtable) and of game
// sections their recipe does not apply to are left out. A key of every
// platform is selected once for each of the given platforms its recipe has
// steps for, linux first.
std::vector<SelectedEntry> select_entries(const std::vector<OffsetEntry> &entries, const std::vector<Recipe> &recipes,
                                          const std::set<Platform> &platforms);

// Why the steps cannot compute a value of that section on that platform,
// whatever the binaries hold; none when they can. Offsets and Keys take any
// recipe. The values of MemPatches and Addresses are positions in the
// function of their signature, so every step must read a function, in one
// library, with value = "position" (a patch) or "position" or "operand" (an
// address). On Linux, where signature_symbol is the symbol the entry's
// signature names on that platform (symbol_on, see tf2_gamedata.hpp), the
// signature must name one and every step must read that function; Windows
// recipes name their function otherwise and ignore signature_symbol.
std::optional<std::string> recipe_problem(Section section, Platform platform, const std::vector<Step> &steps,
                                          const std::string &signature_symbol);

// What one step of a recipe gave.
struct Reading {
	enum class Status { Value, MissingBinary, Failed };

	Status status;
	long value = 0;      // Value
	std::string message; // MissingBinary, Failed: why there is no value
	// Value of a member step: the address of the function it read, from
	// whose start a position counts; 0 for a vtable step.
	std::uint64_t function = 0;
};

// The readings of all steps of a value combined into one, in order: Failed
// when a reading failed (listing every reading, numbered when there are
// several), else MissingBinary when a binary is missing (with the last such
// reading's message), else Failed when the values disagree, else a Value.
// With are_places, the values are positions in the functions read, so
// readings of different functions disagree whatever their values, and the
// listing names each one's function. There must be at least one reading
// (std::invalid_argument otherwise).
Reading combine_readings(const std::vector<Reading> &readings, bool are_places);

// Of a MemPatches value at that position of its function: why the patch
// does not fit there, none when it does. The "verify" bytes must stand at
// bytes (the binary's bytes at the position, nullptr when it has none
// there) and the "patch" must end on an instruction boundary of listing,
// that of the function.
std::optional<std::string> patch_problem(const PatchFields &patch, const std::uint8_t *bytes,
                                         const FunctionListing &listing, std::uint64_t position);

// Reads the steps of recipes from the binaries of one system: the seam
// between evaluate_value and the binaries, with one implementation for the
// Linux binaries (ElfStepReader) and one for the Windows binaries with
// their Linux partners (in windows_check.cpp).
class StepReader {
public:
	virtual ~StepReader() = default;

	// What the step gives on the platform. Never throws: a binary that
	// cannot be loaded or a step that finds nothing is a failed reading.
	virtual Reading read(const Step &step, Platform platform) = 0;

	// A computed MemPatches or Addresses value, the position in the function
	// at that address (Reading::function) that the steps found in a binary
	// of that library: the value as the file counts it, or Failed with why
	// it cannot be (a patch that does not fit there; on Windows, a signature
	// that does not match in that function). Never throws.
	virtual Outcome place(const Outcome &computed, std::uint64_t function, Library library) = 0;
};

// The value of an entry on a platform: Failed without a binary being read
// when the steps have a recipe_problem; otherwise the readings of the
// steps, combined, and a MemPatches or Addresses value placed by the
// reader. entry: nullptr for a Windows value the file does not have yet;
// signature_symbol as for recipe_problem. Throws std::invalid_argument when
// there are no steps.
Outcome evaluate_value(const OffsetEntry *entry, Section section, Platform platform, const std::vector<Step> &steps,
                       StepReader &reader, const std::string &signature_symbol = {});

// Reads steps from the Linux binaries. Each function is decoded once,
// however many steps and patches read it.
class ElfStepReader : public StepReader {
public:
	explicit ElfStepReader(BinaryLookup find_binary) : find_binary_(std::move(find_binary)) {}

	Reading read(const Step &step, Platform platform) override;

	// A patch's "verify" bytes must stand at its position and its "patch"
	// must end on an instruction boundary; an address is taken as it is.
	// function: one that read() has listed.
	Outcome place(const Outcome &computed, std::uint64_t function, Library library) override;

private:
	// Throws as FunctionListing::disassemble does.
	const FunctionListing &listing_of(Library library, Platform platform, const ElfImage &image,
	                                  const std::string &function);

	BinaryLookup find_binary_;
	std::map<std::tuple<Library, Platform, std::string>, FunctionListing> listings_;
	std::map<std::tuple<Library, Platform, std::uint64_t>, const FunctionListing *> listings_by_address_;
};

// One outcome per selected entry of the file, in file order, each evaluated
// with an ElfStepReader over find_binary and the signature a TF2 server
// reads for it.
std::vector<Outcome> evaluate_offsets(const GamedataFile &gamedata, const std::vector<Recipe> &recipes,
                                      const std::set<Platform> &platforms, const BinaryLookup &find_binary);

// A recipe whose name lacks the entry it computes, in the game sections it
// applies to.
struct RecipeWithoutEntry {
	enum class Lacks { Value, Signature };

	std::string name;
	Lacks lacks;
};

// The recipes that compute something on the given platforms the file has
// no entry for: readings need a value of an "Offsets", "MemPatches",
// "Addresses" or "Keys" entry of the name, a signature a "Signatures" entry.
// One per recipe, the value first, in the order of the recipes.
std::vector<RecipeWithoutEntry> recipes_without_entry(const GamedataFile &gamedata, const std::vector<Recipe> &recipes,
                                                      const std::set<Platform> &platforms);

} // namespace gamedata_recipes
