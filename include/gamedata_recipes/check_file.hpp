// Copyright 2026 ETF2L Contributors, davenonymous
//
// gamedata-check's check of one gamedata file on all four platforms, and
// the writing of what its recipes compute: the Linux values (check.hpp),
// then the Windows signatures and values (windows_check.hpp), as lines of
// one report. Apart from check.hpp, so that the plugin, which checks the
// Linux values alone, does not take in the Windows modules.
#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "gamedata_recipes/platform.hpp"
#include "gamedata_recipes/server_binaries.hpp"

namespace gamedata_recipes {

// One line of the report: what became of a value, or of a recipe without
// an entry.
struct CheckLine {
	enum class Status {
		Ok,      // the file's value is what the recipes compute
		Differs, // it is another; detail "<old> -> <new>"
		Missing, // the file has none; detail the new value
		Written, // it differed or was missing and has been written
		Skipped, // a binary the recipes need is not there
		Failed,  // the recipes compute nothing, or it could not be written
	};

	Status status;
	std::optional<Platform> platform; // none for a recipe without an entry
	std::string game;                 // empty for a recipe without an entry
	std::string name;                 // see display_name
	std::string detail;
};

// Writes a file's new text; throws FileError when it cannot.
using TextWriter = std::function<void(const std::filesystem::path &path, const std::string &text)>;

// The lines of a gamedata file checked against its recipes: the recipes
// without an entry, the Linux values, the Windows signatures, the other
// Windows values, each in file order. With a writer, what differs or is
// missing is written and reported as Written, or as Failed with the
// writer's reason: the Linux values in one step, then the Windows values a
// key at a time, each moving the text behind it, and the numbers, again
// while that makes more computable (a patch counts from its signature).
// Throws what read_gamedata_file and read_recipe_file throw.
std::vector<CheckLine> check_file(const std::filesystem::path &gamedata_path, ServerBinaries &binaries,
                                  const TextWriter *writer);

} // namespace gamedata_recipes
