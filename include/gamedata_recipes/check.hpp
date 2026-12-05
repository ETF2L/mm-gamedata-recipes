// Copyright 2026 ETF2L Contributors, davenonymous
//
// Checking a gamedata file against its recipes, for gamedata-check and the
// plugin alike: which recipe file belongs to which gamedata file, the
// binaries the recipes read, and the verdict on every value the recipes
// compute.
#pragma once

#include <exception>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gamedata_recipes/elf.hpp"
#include "gamedata_recipes/gamedata.hpp"
#include "gamedata_recipes/offsets.hpp"
#include "gamedata_recipes/platform.hpp"

namespace gamedata_recipes {

// A gamedata file <name>.txt gets its recipes from <name>.recipes.toml next
// to it.
inline constexpr std::string_view kGamedataSuffix = ".txt";
inline constexpr std::string_view kRecipesSuffix = ".recipes.toml";

// The recipe file of a gamedata file, none when the file name does not end
// in ".txt" after a name.
std::optional<std::filesystem::path> recipes_path_for(const std::filesystem::path &gamedata_path);

// The gamedata file of a recipe file, none when the file name does not end
// in ".recipes.toml" after a name.
std::optional<std::filesystem::path> gamedata_path_for(const std::filesystem::path &recipes_path);

// Where the binary of a library on a platform is, none when there is none.
using BinaryResolver = std::function<std::optional<std::filesystem::path>(Library library, Platform platform)>;

// The binaries recipes read, each loaded at most once: a binary that fails
// to load fails the same way every time it is asked for again.
class Binaries {
public:
	explicit Binaries(BinaryResolver resolve) : resolve_(std::move(resolve)) {}
	Binaries(const Binaries &) = delete;
	Binaries &operator=(const Binaries &) = delete;

	// The binary, or nullptr when the resolver has none or there is no file
	// where it points. Throws FileError when that cannot be told, and what
	// ElfImage::read_file throws when the file is no binary.
	const ElfImage *find(Library library, Platform platform);

	// What evaluate_offsets looks binaries up with; it refers to this object.
	BinaryLookup lookup() {
		return [this](Library library, Platform platform) { return find(library, platform); };
	}

private:
	// Of one library and platform: the image, nullptr for none, or why it
	// cannot be loaded.
	struct Loaded {
		std::unique_ptr<ElfImage> image;
		std::exception_ptr failure;
	};

	BinaryResolver resolve_;
	std::map<std::pair<Library, Platform>, Loaded> loaded_;
};

// What a value of the gamedata file is, next to what its recipes computed.
struct CheckedValue {
	enum class Verdict { Ok, Differs, Failed, Skipped };

	const OffsetEntry *entry;
	Platform platform;
	Verdict verdict;
	// What the recipes computed (Ok, Differs; Failed when only the file's
	// value cannot be read as a number).
	std::optional<long> computed;
	std::string message; // Failed, Skipped: why
};

// The verdict on an outcome: Ok when the computed value equals the file's,
// read the way its section's reader reads it (see parse_offset_value),
// Differs when not, Failed when the recipes failed or the file's value is
// no number, Skipped when a binary is missing.
CheckedValue judge(const Outcome &outcome);

// A gamedata file checked against its recipes. Its values point into
// gamedata, so it can be moved but not copied.
struct CheckResult {
	GamedataFile gamedata;
	std::vector<std::string> orphan_recipes; // recipes without an entry, see recipes_without_offset
	std::vector<CheckedValue> values;        // in file order

	CheckResult(GamedataFile gamedata, std::vector<std::string> orphan_recipes, std::vector<CheckedValue> values)
	    : gamedata(std::move(gamedata)), orphan_recipes(std::move(orphan_recipes)), values(std::move(values)) {}
	CheckResult(CheckResult &&) = default;
	CheckResult &operator=(CheckResult &&) = default;
	CheckResult(const CheckResult &) = delete;
	CheckResult &operator=(const CheckResult &) = delete;

	// The computed values that differ from the file's and can be written into
	// it: a key of every platform cannot (see GamedataFile::with_values).
	std::vector<NewValue> changed_values() const;

	// Every computed value, whether it differs or not.
	std::vector<NewValue> computed_values() const;
};

// Reads the gamedata file and its recipes (see recipes_path_for) and checks
// the values of the given platforms. Throws std::invalid_argument when the
// path does not end in ".txt"; FileError when either file cannot be read;
// GamedataError or RecipeError, with the path of the file in the message,
// when either has an error.
CheckResult check_gamedata(const std::filesystem::path &gamedata_path, const std::set<Platform> &platforms,
                           Binaries &binaries);

} // namespace gamedata_recipes
