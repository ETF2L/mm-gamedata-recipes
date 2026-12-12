// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/offsets.hpp"

#include <algorithm>
#include <exception>
#include <stdexcept>
#include <variant>

#include "gamedata_recipes/binary.hpp"
#include "gamedata_recipes/tf2_gamedata.hpp"

namespace gamedata_recipes {

namespace {

// The symbol the signature of a patch's or an address's entry names on the
// platform, as a TF2 server reads the file; empty for other entries.
std::string signature_symbol_of(const std::vector<SignatureEntry> &signatures, const OffsetEntry &entry,
                                Platform platform) {
	const auto *patch = std::get_if<PatchFields>(&entry.fields);
	const auto *address = std::get_if<AddressFields>(&entry.fields);
	if (patch == nullptr && address == nullptr) {
		return {};
	}
	const SignatureEntry *signature = signature_named(signatures, patch != nullptr ? patch->signature : address->signature);
	return signature != nullptr ? symbol_on(*signature, platform) : std::string();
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
			const auto on_platform = recipe->second->platforms.find(platform);
			if (on_platform != recipe->second->platforms.end() && !on_platform->second.readings.empty()) {
				selected.push_back({&entry, platform, &on_platform->second.readings});
			}
		}
	}
	return selected;
}

std::optional<std::string> recipe_problem(Section section, Platform platform, const std::vector<Step> &steps,
                                          const std::string &signature_symbol) {
	if (section == Section::Offsets || section == Section::Keys) {
		return std::nullopt;
	}
	const bool is_patch = section == Section::MemPatches;
	const std::string what = is_patch ? "patch" : "address";
	const bool names_functions_by_symbol = !is_windows(platform);
	if (names_functions_by_symbol && signature_symbol.empty()) {
		return "the " + what + "'s signature is no @symbol on " + platform_key(platform) +
		       ", so its function is unknown";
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
		// The parser names every function of a Linux recipe by its symbol.
		const std::string *function = names_functions_by_symbol ? &std::get<std::string>(member->function.by) : nullptr;
		if (function != nullptr && *function != signature_symbol) {
			return "a recipe reads " + *function + ", the " + what + "'s signature is " + signature_symbol;
		}
		if (step.library != steps.front().library) {
			return "the " + what + "'s recipes read " + library_key(steps.front().library) + " and " +
			       library_key(step.library) + ", its signature is in one of them";
		}
	}
	return std::nullopt;
}

Reading combine_readings(const std::vector<Reading> &readings, bool are_places) {
	if (readings.empty()) {
		throw std::invalid_argument("no reading to combine");
	}
	const auto in_another_function = [&](const Reading &reading) {
		return reading.status == Reading::Status::Value && reading.function != readings.front().function;
	};
	const bool names_functions = are_places && std::any_of(readings.begin(), readings.end(), in_another_function);
	const bool numbered = readings.size() > 1;
	std::string listed;
	const Reading *missing_binary = nullptr;
	bool failed = false;
	for (std::size_t i = 0; i < readings.size(); ++i) {
		const Reading &reading = readings[i];
		listed += listed.empty() ? "" : "; ";
		listed += numbered ? "#" + std::to_string(i + 1) + ": " : "";
		if (reading.status != Reading::Status::Value) {
			listed += reading.message;
		} else {
			listed += std::to_string(reading.value);
			listed += names_functions ? " into the function at " + hex(reading.function) : "";
		}
		failed = failed || reading.status == Reading::Status::Failed;
		missing_binary = reading.status == Reading::Status::MissingBinary ? &reading : missing_binary;
	}
	if (failed) {
		return {Reading::Status::Failed, 0, listed};
	}
	if (missing_binary != nullptr) {
		return {Reading::Status::MissingBinary, 0, missing_binary->message};
	}
	const auto differs = [&](const Reading &reading) { return reading.value != readings.front().value; };
	if (names_functions || std::any_of(readings.begin(), readings.end(), differs)) {
		return {Reading::Status::Failed, 0, "the recipes disagree: " + listed};
	}
	return readings.front();
}

std::optional<std::string> patch_problem(const PatchFields &patch, const std::uint8_t *bytes,
                                         const FunctionListing &listing, std::uint64_t position) {
	const std::vector<std::uint8_t> verify = parse_patch_bytes(patch.verify);
	for (std::size_t i = 0; i < verify.size(); ++i) {
		if (bytes == nullptr || (verify[i] != '*' && verify[i] != bytes[i])) {
			return "the verify bytes are not there (byte " + std::to_string(i) + " differs)";
		}
	}
	if (!listing.is_instruction_boundary(position + parse_patch_bytes(patch.patch).size())) {
		return std::string("the patch ends inside an instruction");
	}
	return std::nullopt;
}

Outcome evaluate_value(const OffsetEntry *entry, Section section, Platform platform, const std::vector<Step> &steps,
                       StepReader &reader, const std::string &signature_symbol) {
	if (const auto problem = recipe_problem(section, platform, steps, signature_symbol)) {
		return {entry, platform, Outcome::Status::Failed, 0, *problem};
	}
	const bool is_place = section == Section::MemPatches || section == Section::Addresses;
	std::vector<Reading> readings;
	for (const Step &step : steps) {
		readings.push_back(reader.read(step, platform));
	}
	const Reading combined = combine_readings(readings, is_place);
	if (combined.status == Reading::Status::MissingBinary) {
		return {entry, platform, Outcome::Status::MissingBinary, 0, combined.message};
	}
	if (combined.status == Reading::Status::Failed) {
		return {entry, platform, Outcome::Status::Failed, 0, combined.message};
	}
	const Outcome computed{entry, platform, Outcome::Status::Computed, combined.value, {}};
	return is_place ? reader.place(computed, combined.function, steps.front().library) : computed;
}

const FunctionListing &ElfStepReader::listing_of(Library library, Platform platform, const ElfImage &image,
                                                 const std::string &function) {
	auto key = std::make_tuple(library, platform, function);
	const auto cached = listings_.find(key);
	if (cached != listings_.end()) {
		return cached->second;
	}
	const FunctionListing &listing =
	    listings_.emplace(std::move(key), FunctionListing::disassemble(image, function)).first->second;
	listings_by_address_[std::make_tuple(library, platform, listing.address())] = &listing;
	return listing;
}

Reading ElfStepReader::read(const Step &step, Platform platform) {
	try {
		const ElfImage *image = find_binary_(step.library, platform);
		if (image == nullptr) {
			return {Reading::Status::MissingBinary, 0,
			        std::string("no ") + library_key(step.library) + " binary for " + platform_key(platform)};
		}
		if (const auto *vtable = std::get_if<VtableStep>(&step.how)) {
			return {Reading::Status::Value, evaluate_vtable(*vtable, *image), {}};
		}
		const auto &member = std::get<MemberStep>(step.how);
		const auto &symbol = std::get<std::string>(member.function.by);
		const FunctionListing &listing = listing_of(step.library, platform, *image, symbol);
		return {Reading::Status::Value, evaluate_member(member, listing), {}, listing.address()};
	} catch (const std::exception &error) {
		return {Reading::Status::Failed, 0, error.what()};
	}
}

Outcome ElfStepReader::place(const Outcome &computed, std::uint64_t function, Library library) {
	const OffsetEntry &entry = *computed.entry;
	const auto *patch = std::get_if<PatchFields>(&entry.fields);
	if (patch == nullptr) {
		return computed;
	}
	const auto failed = [&](std::string message) {
		return Outcome{&entry, computed.platform, Outcome::Status::Failed, 0, std::move(message)};
	};
	try {
		const auto listed = listings_by_address_.find(std::make_tuple(library, computed.platform, function));
		if (listed == listings_by_address_.end()) {
			throw std::invalid_argument("no step has read the function at " + hex(function));
		}
		const FunctionListing &listing = *listed->second;
		const ElfImage &image = *find_binary_(library, computed.platform);
		const auto position = static_cast<std::uint64_t>(computed.value);
		const std::vector<std::uint8_t> bytes =
		    image.bytes_at(listing.address() + position, parse_patch_bytes(patch->verify).size());
		if (const auto problem = patch_problem(*patch, bytes.data(), listing, position)) {
			return failed("at " + format_like(entry.value, computed.value) + ": " + *problem);
		}
	} catch (const std::exception &error) {
		return failed(error.what());
	}
	return computed;
}

std::vector<Outcome> evaluate_offsets(const GamedataFile &gamedata, const std::vector<Recipe> &recipes,
                                      const std::set<Platform> &platforms, const BinaryLookup &find_binary) {
	const std::vector<SignatureEntry> signatures = tf2_signature_entries(gamedata);
	ElfStepReader reader(find_binary);
	std::vector<Outcome> outcomes;
	for (const auto &selected : select_entries(gamedata.entries(), recipes, platforms)) {
		const OffsetEntry &entry = *selected.entry;
		outcomes.push_back(evaluate_value(&entry, entry.section(), selected.platform, *selected.steps, reader,
		                                  signature_symbol_of(signatures, entry, selected.platform)));
	}
	return outcomes;
}

std::vector<RecipeWithoutEntry> recipes_without_entry(const GamedataFile &gamedata, const std::vector<Recipe> &recipes,
                                                      const std::set<Platform> &platforms) {
	std::vector<RecipeWithoutEntry> without;
	for (const auto &recipe : recipes) {
		bool computes_value = false;
		bool computes_signature = false;
		for (const auto &[platform, on_platform] : recipe.platforms) {
			const bool is_asked_for = platforms.count(platform) != 0;
			computes_value = computes_value || (is_asked_for && !on_platform.readings.empty());
			computes_signature = computes_signature || (is_asked_for && on_platform.signature.has_value());
		}
		const auto &entries = gamedata.entries();
		const bool has_value = std::any_of(entries.begin(), entries.end(), [&](const OffsetEntry &entry) {
			return entry.name == recipe.name && recipe.applies_to_game(entry.game);
		});
		const auto &keys = gamedata.signature_keys();
		const bool has_signature = std::any_of(keys.begin(), keys.end(), [&](const SignatureKey &key) {
			return key.name == recipe.name && recipe.applies_to_game(key.game);
		});
		if (computes_value && !has_value) {
			without.push_back({recipe.name, RecipeWithoutEntry::Lacks::Value});
		} else if (computes_signature && !has_signature) {
			without.push_back({recipe.name, RecipeWithoutEntry::Lacks::Signature});
		}
	}
	return without;
}

} // namespace gamedata_recipes
