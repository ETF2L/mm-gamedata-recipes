// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/check.hpp"

#include <stdexcept>
#include <system_error>

#include "gamedata_recipes/files.hpp"
#include "gamedata_recipes/recipes.hpp"
#include "gamedata_recipes/tf2_gamedata.hpp"

namespace gamedata_recipes {

namespace fs = std::filesystem;

namespace {

// The path with the file name's suffix replaced, none when the file name
// is not a name followed by the suffix.
std::optional<fs::path> with_suffix_replaced(const fs::path &path, std::string_view suffix,
                                             std::string_view replacement) {
	const std::string name = path.filename().string();
	if (name.size() <= suffix.size() || name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0) {
		return std::nullopt;
	}
	return path.parent_path() / (name.substr(0, name.size() - suffix.size()) + std::string(replacement));
}

} // namespace

fs::path server_binary_path(const fs::path &server_dir, Library library, Platform platform) {
	const bool is_engine = library == Library::Engine;
	const fs::path folder = is_engine ? server_dir / "bin" : server_dir / "tf" / "bin";
	switch (platform) {
	case Platform::Linux:
		return folder / (is_engine ? "engine_srv.so" : "server_srv.so");
	case Platform::Linux64:
		return folder / "linux64" / (is_engine ? "engine_srv.so" : "server_srv.so");
	case Platform::Windows:
		return folder / (is_engine ? "engine.dll" : "server.dll");
	case Platform::Windows64:
		return folder / "x64" / (is_engine ? "engine.dll" : "server.dll");
	}
	return {};
}

std::optional<fs::path> recipes_path_for(const fs::path &gamedata_path) {
	return with_suffix_replaced(gamedata_path, kGamedataSuffix, kRecipesSuffix);
}

fs::path required_recipes_path(const fs::path &gamedata_path) {
	const auto recipes_path = recipes_path_for(gamedata_path);
	if (!recipes_path) {
		throw std::invalid_argument(gamedata_path.string() + " does not end in " + std::string(kGamedataSuffix));
	}
	return *recipes_path;
}

std::optional<fs::path> gamedata_path_for(const fs::path &recipes_path) {
	return with_suffix_replaced(recipes_path, kRecipesSuffix, kGamedataSuffix);
}

const ElfImage *Binaries::find(Library library, Platform platform) {
	const auto key = std::make_pair(library, platform);
	auto cached = loaded_.find(key);
	if (cached == loaded_.end()) {
		Loaded loaded;
		try {
			const auto path = resolve_(library, platform);
			std::error_code error;
			const bool exists = path && fs::exists(*path, error);
			if (error) {
				throw FileError("cannot inspect " + path->string() + ": " + error.message());
			}
			if (exists) {
				loaded.image = std::make_unique<ElfImage>(ElfImage::read_file(*path));
			}
		} catch (...) {
			loaded.failure = std::current_exception();
		}
		cached = loaded_.emplace(key, std::move(loaded)).first;
	}
	if (cached->second.failure) {
		std::rethrow_exception(cached->second.failure);
	}
	return cached->second.image.get();
}

CheckedValue judge(const Outcome &outcome) {
	const OffsetEntry &entry = *outcome.entry;
	if (outcome.status == Outcome::Status::MissingBinary) {
		return {&entry, outcome.platform, CheckedValue::Verdict::Skipped, std::nullopt, outcome.message};
	}
	if (outcome.status == Outcome::Status::Failed) {
		return {&entry, outcome.platform, CheckedValue::Verdict::Failed, std::nullopt, outcome.message};
	}
	long in_file = 0;
	try {
		in_file = parse_offset_value(entry.section(), entry.value);
	} catch (const GamedataError &error) {
		return {&entry, outcome.platform, CheckedValue::Verdict::Failed, outcome.value, error.what()};
	}
	const auto verdict = outcome.value == in_file ? CheckedValue::Verdict::Ok : CheckedValue::Verdict::Differs;
	return {&entry, outcome.platform, verdict, outcome.value, {}};
}

std::vector<NewValue> CheckResult::changed_values() const {
	std::vector<NewValue> changed;
	for (const auto &value : values) {
		if (value.verdict == CheckedValue::Verdict::Differs && !value.entry->is_for_every_platform()) {
			changed.push_back({value.entry, *value.computed});
		}
	}
	return changed;
}

std::vector<NewValue> CheckResult::computed_values() const {
	std::vector<NewValue> computed;
	for (const auto &value : values) {
		if (value.computed) {
			computed.push_back({value.entry, *value.computed});
		}
	}
	return computed;
}

GamedataFile read_gamedata_file(const fs::path &gamedata_path) {
	// The parser's errors name the line; the file is added here.
	std::string text = read_text_file(gamedata_path);
	try {
		return GamedataFile::parse(std::move(text));
	} catch (const GamedataError &error) {
		throw GamedataError(gamedata_path.string() + ": " + error.what());
	}
}

std::vector<Recipe> read_recipe_file(const fs::path &gamedata_path) {
	const fs::path recipes_path = required_recipes_path(gamedata_path);
	const std::string text = read_text_file(recipes_path);
	try {
		return parse_recipes(text);
	} catch (const RecipeError &error) {
		throw RecipeError(recipes_path.string() + ": " + error.what());
	}
}

std::vector<CheckedValue> check_values(const GamedataFile &gamedata, const std::vector<Recipe> &recipes,
                                       const std::set<Platform> &platforms, const BinaryLookup &find_binary) {
	// A "#default" section that is for other engines and games holds their
	// values: what the TF2 binaries give says nothing about them.
	std::vector<CheckedValue> values;
	for (const auto &outcome : evaluate_offsets(gamedata, recipes, platforms, find_binary)) {
		if (tf2_reads(gamedata.game_sections()[outcome.entry->game_section], outcome.entry->at)) {
			values.push_back(judge(outcome));
		}
	}
	return values;
}

CheckResult check_gamedata(const fs::path &gamedata_path, const std::set<Platform> &platforms, Binaries &binaries) {
	required_recipes_path(gamedata_path);
	GamedataFile gamedata = read_gamedata_file(gamedata_path);
	const std::vector<Recipe> recipes = read_recipe_file(gamedata_path);
	std::vector<CheckedValue> values = check_values(gamedata, recipes, platforms, binaries.lookup());
	std::vector<std::string> orphans;
	for (const RecipeWithoutEntry &orphan : recipes_without_entry(gamedata, recipes, platforms)) {
		orphans.push_back(orphan.name);
	}
	return CheckResult(std::move(gamedata), std::move(orphans), std::move(values));
}

} // namespace gamedata_recipes
