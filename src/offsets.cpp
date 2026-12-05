// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/offsets.hpp"

#include <algorithm>
#include <exception>
#include <functional>
#include <map>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "gamedata_recipes/disassembly.hpp"
#include "gamedata_recipes/elf.hpp"

namespace gamedata_recipes {

namespace {

// The listings of the functions that recipes read, each decoded once per
// evaluation, however many readings and checks need it.
class Listings {
public:
	// Throws as FunctionListing::disassemble does.
	const FunctionListing &of(Library library, Platform platform, const ElfImage &image,
	                          const std::string &function) {
		auto key = std::make_tuple(library, platform, function);
		const auto cached = listings_.find(key);
		if (cached != listings_.end()) {
			return cached->second;
		}
		return listings_.emplace(std::move(key), FunctionListing::disassemble(image, function)).first->second;
	}

private:
	std::map<std::tuple<Library, Platform, std::string>, FunctionListing> listings_;
};

// Never throws: a binary that cannot be loaded or a step that finds nothing
// is a failed reading.
Reading read_step(const Step &step, Platform platform, const BinaryLookup &find_binary, Listings &listings) {
	try {
		const ElfImage *image = find_binary(step.library, platform);
		if (image == nullptr) {
			return {Reading::Status::MissingBinary, 0,
			        std::string("no ") + library_key(step.library) + " binary for " + platform_key(platform)};
		}
		if (const auto *vtable = std::get_if<VtableStep>(&step.how)) {
			return {Reading::Status::Value, evaluate_vtable(*vtable, *image), {}};
		}
		const auto &member = std::get<MemberStep>(step.how);
		const FunctionListing &listing = listings.of(step.library, platform, *image, member.function);
		return {Reading::Status::Value, evaluate_member(member, listing), {}};
	} catch (const std::exception &error) {
		return {Reading::Status::Failed, 0, error.what()};
	}
}

// Of a MemPatches value: why the patch does not fit at that position of its
// function, none when it does: the "verify" bytes must stand there and the
// "patch" must end on an instruction boundary. listing: that of the
// patch's function.
std::optional<std::string> patch_problem(const PatchFields &patch, const ElfImage &image,
                                         const FunctionListing &listing, long position) {
	const Symbol &function = image.symbol(patch.signature_symbol);
	const auto verify = parse_patch_bytes(patch.verify);
	const auto actual = image.bytes_at(function.address + static_cast<std::uint64_t>(position), verify.size());
	for (std::size_t i = 0; i < verify.size(); ++i) {
		if (verify[i] != '*' && verify[i] != actual[i]) {
			return "the verify bytes are not there (byte " + std::to_string(i) + " differs)";
		}
	}
	const auto patch_end = static_cast<std::uint64_t>(position) + parse_patch_bytes(patch.patch).size();
	if (!listing.is_instruction_boundary(patch_end)) {
		return "the patch ends inside an instruction";
	}
	return std::nullopt;
}

// The outcome of a computed MemPatches value, after its verification in the
// binary its recipes read.
Outcome verify_patch(const Outcome &computed, const PatchFields &patch, Library library,
                     const BinaryLookup &find_binary, Listings &listings) {
	const OffsetEntry &entry = *computed.entry;
	try {
		const ElfImage &image = *find_binary(library, computed.platform);
		const FunctionListing &listing = listings.of(library, computed.platform, image, patch.signature_symbol);
		const auto problem = patch_problem(patch, image, listing, computed.value);
		if (problem) {
			return {&entry, computed.platform, Outcome::Status::Failed, 0,
			        "at " + format_like(entry.value, computed.value) + ": " + *problem};
		}
	} catch (const std::exception &error) {
		return {&entry, computed.platform, Outcome::Status::Failed, 0, error.what()};
	}
	return computed;
}

Outcome evaluate_entry(const SelectedEntry &selected, const BinaryLookup &find_binary, Listings &listings) {
	const OffsetEntry &entry = *selected.entry;
	if (const auto problem = recipe_problem(entry, *selected.steps)) {
		return {&entry, selected.platform, Outcome::Status::Failed, 0, *problem};
	}
	std::vector<Reading> readings;
	for (const Step &step : *selected.steps) {
		readings.push_back(read_step(step, selected.platform, find_binary, listings));
	}
	const Outcome outcome = combine_readings(entry, selected.platform, readings);
	const auto *patch = std::get_if<PatchFields>(&entry.fields);
	if (outcome.status != Outcome::Status::Computed || patch == nullptr) {
		return outcome;
	}
	return verify_patch(outcome, *patch, selected.steps->front().library, find_binary, listings);
}

} // namespace

std::vector<SelectedEntry> select_entries(const std::vector<OffsetEntry> &entries, const std::vector<Recipe> &recipes,
                                          const std::set<Platform> &platforms) {
	std::map<std::string, const Recipe *> recipe_by_name;
	for (const auto &recipe : recipes) {
		recipe_by_name[recipe.name] = &recipe;
	}
	std::vector<SelectedEntry> selected;
	for (const auto &entry : entries) {
		const auto recipe = recipe_by_name.find(entry.name);
		if (recipe == recipe_by_name.end() || !recipe->second->applies_to_game(entry.game)) {
			continue;
		}
		// std::set keeps the platforms in order: linux before linux64.
		std::set<Platform> entry_platforms;
		if (entry.is_for_every_platform()) {
			entry_platforms = platforms;
		} else if (const auto platform = parse_platform(entry.platform); platform && platforms.count(*platform) != 0) {
			entry_platforms = {*platform};
		}
		for (const Platform platform : entry_platforms) {
			const auto steps = recipe->second->steps.find(platform);
			if (steps != recipe->second->steps.end()) {
				selected.push_back({&entry, platform, &steps->second});
			}
		}
	}
	return selected;
}

std::optional<std::string> recipe_problem(const OffsetEntry &entry, const std::vector<Step> &steps) {
	const Section section = entry.section();
	if (section == Section::Offsets || section == Section::Keys) {
		return std::nullopt;
	}
	const bool is_patch = section == Section::MemPatches;
	const std::string what = is_patch ? "patch" : "address";
	const std::string signature_symbol = is_patch ? std::get<PatchFields>(entry.fields).signature_symbol
	                                              : std::get<AddressFields>(entry.fields).signature_symbol;
	if (signature_symbol.empty()) {
		return "the " + what + "'s signature is no @symbol on " + entry.platform + ", so its function is unknown";
	}
	for (const Step &step : steps) {
		const auto *member = std::get_if<MemberStep>(&step.how);
		const bool is_position = member != nullptr && member->value == MemberStep::Value::Position;
		const bool is_operand = member != nullptr && member->value == MemberStep::Value::Operand;
		if (is_patch && !is_position) {
			return std::string("a patch's recipes must have value = \"position\"");
		}
		if (!is_position && !is_operand) {
			return std::string("an address's recipes must have value = \"operand\" or \"position\"");
		}
		if (member->function != signature_symbol) {
			return "a recipe reads " + member->function + ", the " + what + "'s signature is " + signature_symbol;
		}
		if (step.library != steps.front().library) {
			return "the " + what + "'s recipes read " + library_key(steps.front().library) + " and " +
			       library_key(step.library) + ", its signature is in one of them";
		}
	}
	return std::nullopt;
}

Outcome combine_readings(const OffsetEntry &entry, Platform platform, const std::vector<Reading> &readings) {
	if (readings.empty()) {
		throw std::invalid_argument("no reading of " + entry.name + " to combine");
	}
	const bool numbered = readings.size() > 1;
	std::string listed;
	const Reading *missing_binary = nullptr;
	bool failed = false;
	for (std::size_t i = 0; i < readings.size(); ++i) {
		const Reading &reading = readings[i];
		listed += listed.empty() ? "" : "; ";
		listed += numbered ? "#" + std::to_string(i + 1) + ": " : "";
		listed += reading.status == Reading::Status::Value ? std::to_string(reading.value) : reading.message;
		failed = failed || reading.status == Reading::Status::Failed;
		missing_binary = reading.status == Reading::Status::MissingBinary ? &reading : missing_binary;
	}
	if (failed) {
		return {&entry, platform, Outcome::Status::Failed, 0, listed};
	}
	if (missing_binary != nullptr) {
		return {&entry, platform, Outcome::Status::MissingBinary, 0, missing_binary->message};
	}
	const auto differs = [&](const Reading &reading) { return reading.value != readings.front().value; };
	if (std::any_of(readings.begin(), readings.end(), differs)) {
		return {&entry, platform, Outcome::Status::Failed, 0, "the recipes disagree: " + listed};
	}
	return {&entry, platform, Outcome::Status::Computed, readings.front().value, {}};
}

std::vector<Outcome> evaluate_offsets(const std::vector<OffsetEntry> &entries, const std::vector<Recipe> &recipes,
                                      const std::set<Platform> &platforms, const BinaryLookup &find_binary) {
	Listings listings;
	std::vector<Outcome> outcomes;
	for (const auto &selected : select_entries(entries, recipes, platforms)) {
		outcomes.push_back(evaluate_entry(selected, find_binary, listings));
	}
	return outcomes;
}

std::vector<std::string> recipes_without_offset(const std::vector<OffsetEntry> &entries,
                                                const std::vector<Recipe> &recipes) {
	std::vector<std::string> names;
	for (const auto &recipe : recipes) {
		const bool has_entry = std::any_of(entries.begin(), entries.end(), [&](const OffsetEntry &entry) {
			return entry.name == recipe.name && recipe.applies_to_game(entry.game);
		});
		if (!has_entry) {
			names.push_back(recipe.name);
		}
	}
	return names;
}

} // namespace gamedata_recipes
