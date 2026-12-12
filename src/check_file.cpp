// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/check_file.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>
#include <utility>

#include "gamedata_recipes/check.hpp"
#include "gamedata_recipes/files.hpp"
#include "gamedata_recipes/offsets.hpp"
#include "gamedata_recipes/tf2_gamedata.hpp"
#include "gamedata_recipes/windows_check.hpp"

namespace gamedata_recipes {

namespace fs = std::filesystem;

namespace {

std::string not_written(const std::string &detail, const std::string &reason) {
	return detail + ", not written: " + reason;
}

std::vector<CheckLine> lines_without_entry(const GamedataFile &gamedata, const std::vector<Recipe> &recipes,
                                           const std::string &file_name) {
	std::vector<CheckLine> lines;
	const std::set<Platform> all_platforms = {Platform::Linux, Platform::Linux64, Platform::Windows,
	                                          Platform::Windows64};
	for (const RecipeWithoutEntry &orphan : recipes_without_entry(gamedata, recipes, all_platforms)) {
		const char *lacks = orphan.lacks == RecipeWithoutEntry::Lacks::Value ? "offset" : "signature";
		lines.push_back({CheckLine::Status::Failed, std::nullopt, {}, orphan.name,
		                 std::string("has a recipe but no ") + lacks + " in " + file_name});
	}
	return lines;
}

// The lines of the Linux values. With a writer, the values that differ are
// written in one step; text is then the file's new text.
std::vector<CheckLine> check_linux_values(const fs::path &path, const GamedataFile &gamedata,
                                          const std::vector<Recipe> &recipes, ServerBinaries &binaries,
                                          const TextWriter *writer, std::string &text) {
	const std::vector<CheckedValue> values =
	    check_values(gamedata, recipes, {Platform::Linux, Platform::Linux64},
	                 [&](Library library, Platform platform) { return binaries.elf(library, platform); });
	std::vector<NewValue> changed;
	for (const CheckedValue &value : values) {
		if (value.verdict == CheckedValue::Verdict::Differs && !value.entry->is_for_every_platform()) {
			changed.push_back({value.entry, *value.computed});
		}
	}
	std::string write_failure;
	if (writer != nullptr && !changed.empty()) {
		const std::string new_text = gamedata.with_values(changed);
		try {
			(*writer)(path, new_text);
			text = new_text;
		} catch (const FileError &error) {
			write_failure = error.what();
		}
	}
	std::vector<CheckLine> lines;
	for (const CheckedValue &value : values) {
		const OffsetEntry &entry = *value.entry;
		const auto line = [&](CheckLine::Status status, std::string detail) {
			return CheckLine{status, value.platform, entry.game, display_name(entry.section(), entry.name),
			                 std::move(detail)};
		};
		switch (value.verdict) {
		case CheckedValue::Verdict::Ok:
			lines.push_back(line(CheckLine::Status::Ok, entry.value));
			break;
		case CheckedValue::Verdict::Differs: {
			const std::string change = entry.value + " -> " + format_like(entry.value, *value.computed);
			if (entry.is_for_every_platform()) {
				lines.push_back(line(CheckLine::Status::Differs, change + " (a key of every platform, never written)"));
			} else if (writer == nullptr) {
				lines.push_back(line(CheckLine::Status::Differs, change));
			} else if (!write_failure.empty()) {
				lines.push_back(line(CheckLine::Status::Failed, not_written(change, write_failure)));
			} else {
				lines.push_back(line(CheckLine::Status::Written, change));
			}
			break;
		}
		case CheckedValue::Verdict::Skipped:
			lines.push_back(line(CheckLine::Status::Skipped, value.message));
			break;
		case CheckedValue::Verdict::Failed:
			lines.push_back(line(CheckLine::Status::Failed, value.message));
			break;
		}
	}
	return lines;
}

CheckLine::Status status_of(WindowsFinding::Status status) {
	switch (status) {
	case WindowsFinding::Status::Ok:
		return CheckLine::Status::Ok;
	case WindowsFinding::Status::Differs:
		return CheckLine::Status::Differs;
	case WindowsFinding::Status::Missing:
		return CheckLine::Status::Missing;
	case WindowsFinding::Status::Skipped:
		return CheckLine::Status::Skipped;
	case WindowsFinding::Status::Failed:
		break;
	}
	return CheckLine::Status::Failed;
}

bool has_windows_table(const std::vector<Recipe> &recipes) {
	return std::any_of(recipes.begin(), recipes.end(), [](const Recipe &recipe) {
		return std::any_of(recipe.platforms.begin(), recipe.platforms.end(),
		                   [](const auto &on_platform) { return is_windows(on_platform.first); });
	});
}

// The lines of the Windows values of the file's text. With a writer, what
// is missing or differs is written first, pass by pass (see
// with_next_edits), until nothing is left to write.
std::vector<CheckLine> check_windows_values(const fs::path &path, std::string text, const std::vector<Recipe> &recipes,
                                            ServerBinaries &binaries, const TextWriter *writer) {
	using Key = std::tuple<Platform, std::string, std::string>; // a value: platform, game, name
	const auto key_of = [](const WindowsFinding &finding) {
		return Key{finding.platform, finding.game, finding.name};
	};
	std::map<Key, std::string> written; // what was written, as the finding said it
	std::string write_failure;
	// Every pass but the last writes something that was not right before:
	// each value once. The limit ends a run in which what was written does
	// not check as right; its values are then reported as they are.
	std::size_t passes_left = 0;
	for (bool is_first_pass = true;; is_first_pass = false) {
		const GamedataFile gamedata = GamedataFile::parse(text);
		const std::vector<WindowsFinding> findings = check_windows(gamedata, recipes, binaries);
		passes_left = is_first_pass ? 2 * findings.size() + 1 : passes_left - 1;
		const bool may_write = writer != nullptr && write_failure.empty() && passes_left > 0;
		if (const auto next = may_write ? with_next_edits(gamedata, findings) : std::nullopt) {
			try {
				(*writer)(path, next->text);
				text = next->text;
				for (const std::size_t applied : next->applied) {
					written[key_of(findings[applied])] = findings[applied].detail;
				}
				continue;
			} catch (const FileError &error) {
				write_failure = error.what();
			}
		}
		std::vector<CheckLine> lines;
		for (const WindowsFinding &finding : findings) {
			const auto line = [&](CheckLine::Status status, std::string detail) {
				return CheckLine{status, finding.platform, finding.game, finding.name, std::move(detail)};
			};
			const auto change = written.find(key_of(finding));
			if (finding.edit && !write_failure.empty()) {
				lines.push_back(line(CheckLine::Status::Failed, not_written(finding.detail, write_failure)));
			} else if (change != written.end() && finding.status == WindowsFinding::Status::Ok) {
				lines.push_back(line(CheckLine::Status::Written, change->second));
			} else {
				lines.push_back(line(status_of(finding.status), finding.detail));
			}
		}
		return lines;
	}
}

} // namespace

std::vector<CheckLine> check_file(const fs::path &gamedata_path, ServerBinaries &binaries, const TextWriter *writer) {
	required_recipes_path(gamedata_path);
	const GamedataFile gamedata = read_gamedata_file(gamedata_path);
	const std::vector<Recipe> recipes = read_recipe_file(gamedata_path);
	std::vector<CheckLine> lines = lines_without_entry(gamedata, recipes, gamedata_path.filename().string());
	std::string text = gamedata.text();
	for (auto &line : check_linux_values(gamedata_path, gamedata, recipes, binaries, writer, text)) {
		lines.push_back(std::move(line));
	}
	if (!has_windows_table(recipes)) {
		return lines;
	}
	// The Windows values read the file as the Linux values left it.
	for (auto &line : check_windows_values(gamedata_path, std::move(text), recipes, binaries, writer)) {
		lines.push_back(std::move(line));
	}
	return lines;
}

} // namespace gamedata_recipes
