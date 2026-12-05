// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/overrides.hpp"

#include <exception>
#include <optional>
#include <system_error>
#include <vector>

#include "gamedata_recipes/files.hpp"
#include "gamedata_recipes/gamedata.hpp"

namespace gamedata_recipes {

namespace fs = std::filesystem;

namespace {

// Who wrote a file of custom/: nobody when it is not there, the plugin when
// its first line is the mark, someone else otherwise.
enum class Owner { Nobody, Plugin, Someone };

// Throws FileError when the file cannot be inspected or read.
Owner owner_of(const fs::path &path) {
	std::error_code error;
	const fs::file_status status = fs::status(path, error);
	if (status.type() == fs::file_type::not_found) {
		return Owner::Nobody;
	}
	if (error) {
		throw FileError("cannot inspect " + path.string() + ": " + error.message());
	}
	const std::string first_line = "// " + std::string(kOverrideMark);
	return read_text_file(path).rfind(first_line, 0) == 0 ? Owner::Plugin : Owner::Someone;
}

fs::path override_path_for(const fs::path &gamedata_path) {
	return gamedata_path.parent_path() / "custom" / gamedata_path.filename();
}

// Calls visit with the path of every regular file in the directory. A
// directory or entry that cannot be read is logged and skipped.
template <typename Visit>
void for_each_regular_file(const fs::path &directory, const OverrideLog &log, Visit visit) {
	std::error_code error;
	fs::directory_iterator file(directory, error);
	for (; !error && file != fs::directory_iterator(); file.increment(error)) {
		std::error_code type_error;
		const bool is_regular = file->is_regular_file(type_error);
		if (type_error) {
			log("cannot inspect " + file->path().string() + ": " + type_error.message());
			continue;
		}
		if (is_regular) {
			visit(file->path());
		}
	}
	if (error) {
		log("cannot read the directory " + directory.string() + ": " + error.message());
	}
}

// Removes the override at that path when the plugin wrote it. Never throws:
// what goes wrong is logged.
void drop_override(const fs::path &path, const std::string &why, const OverrideLog &log) {
	try {
		if (owner_of(path) != Owner::Plugin) {
			return;
		}
		std::error_code error;
		if (!fs::remove(path, error) && error) {
			log("cannot remove " + path.string() + " (" + why + "): " + error.message());
			return;
		}
		log("removed " + path.string() + ": " + why);
	} catch (const std::exception &failure) {
		log(path.string() + " is left (" + why + "): " + failure.what());
	}
}

std::vector<std::string> override_header(const fs::path &gamedata_path, Platform platform) {
	return {
	    std::string(kOverrideMark) + " from " + recipes_path_for(gamedata_path)->filename().string() + " for " +
	        platform_key(platform) + ".",
	    "It is written anew at every server start; changes to it are lost.",
	};
}

// Writes the override of the gamedata file, unless someone else wrote the
// file there. Returns why the file gets no override when its recipes
// compute no value. Throws when a file cannot be read, parsed or written.
std::optional<std::string> write_override(const fs::path &gamedata_path, Platform platform, Binaries &binaries,
                                          const OverrideLog &log) {
	const std::string file_name = gamedata_path.filename().string();
	const fs::path override_path = override_path_for(gamedata_path);
	if (owner_of(override_path) == Owner::Someone) {
		log(override_path.string() + " was not written by this plugin, left alone");
		return std::nullopt;
	}

	const CheckResult result = check_gamedata(gamedata_path, {platform}, binaries);
	for (const auto &recipe : result.orphan_recipes) {
		log(file_name + ": recipe \"" + recipe + "\" has no offset there");
	}
	for (const auto &value : result.values) {
		if (!value.computed) {
			log(file_name + ": " + value.entry->name + " not computed, its value stays: " + value.message);
		}
	}
	const std::vector<NewValue> values = result.computed_values();
	if (values.empty()) {
		log(file_name + ": no offset computed, no override");
		return "no offset computed";
	}

	std::error_code error;
	fs::create_directories(override_path.parent_path(), error);
	if (error) {
		throw FileError("cannot create " + override_path.parent_path().string() + ": " + error.message());
	}
	replace_file(override_path, render_override(override_header(gamedata_path, platform), values));
	log(file_name + ": " + std::to_string(values.size()) + " of " + std::to_string(result.values.size()) +
	    " offsets computed, written to " + override_path.string());
	return std::nullopt;
}

// Writes the override of the gamedata file, or removes the one there when
// it gets none.
void sync_override(const fs::path &gamedata_path, Platform platform, Binaries &binaries, const OverrideLog &log) {
	std::optional<std::string> why_none;
	try {
		why_none = write_override(gamedata_path, platform, binaries, log);
	} catch (const std::exception &failure) {
		log(gamedata_path.filename().string() + ": " + failure.what() + "; no override");
		why_none = "it was not written anew";
	}
	if (why_none) {
		drop_override(override_path_for(gamedata_path), *why_none, log);
	}
}

// Removes the overrides of custom/ whose recipe file is gone.
void remove_orphaned_overrides(const fs::path &gamedata_dir, const OverrideLog &log) {
	const fs::path custom_dir = gamedata_dir / "custom";
	std::error_code error;
	if (!fs::is_directory(custom_dir, error)) {
		return;
	}
	for_each_regular_file(custom_dir, log, [&](const fs::path &path) {
		const auto recipes_path = recipes_path_for(gamedata_dir / path.filename());
		if (!recipes_path) {
			return;
		}
		std::error_code exists_error;
		const bool has_recipes = fs::exists(*recipes_path, exists_error);
		if (exists_error) {
			log(path.string() + " is left: cannot tell whether its recipes are there: " + exists_error.message());
			return;
		}
		if (!has_recipes) {
			drop_override(path, "its recipes are gone", log);
		}
	});
}

} // namespace

void sync_overrides(const fs::path &gamedata_dir, Platform platform, Binaries &binaries, const OverrideLog &log) {
	std::error_code error;
	if (!fs::is_directory(gamedata_dir, error)) {
		log("no SourceMod gamedata at " + gamedata_dir.string() + ", nothing to do");
		return;
	}
	for_each_regular_file(gamedata_dir, log, [&](const fs::path &path) {
		const auto gamedata_path = gamedata_path_for(path);
		if (gamedata_path) {
			sync_override(*gamedata_path, platform, binaries, log);
		}
	});
	remove_orphaned_overrides(gamedata_dir, log);
}

} // namespace gamedata_recipes
