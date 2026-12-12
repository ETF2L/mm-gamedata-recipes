// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/windows_check.hpp"

#include <algorithm>
#include <filesystem>
#include <variant>

#include "gamedata_recipes/offsets.hpp"
#include "gamedata_recipes/signature.hpp"

namespace gamedata_recipes {

namespace {

const OffsetEntry *entry_on(const ValueGroup &group, Platform platform) {
	const auto found = group.by_platform.find(platform_key(platform));
	return found != group.by_platform.end() ? found->second : nullptr;
}

std::optional<long> number_of(const OffsetEntry &entry) {
	try {
		return parse_offset_value(entry.section(), entry.value);
	} catch (const GamedataError &) {
		return std::nullopt;
	}
}

std::string missing_binary(Library library, Platform platform, ServerBinaries &binaries) {
	const Platform missing = binaries.find(library, platform) == nullptr ? platform : linux_partner(platform);
	return std::string("no ") + library_key(library) + " binary for " + platform_key(missing);
}

// Where the file's Windows signature of an entry matches: the address when
// it matches once and holds no relocated address, why not otherwise.
struct SignatureMatch {
	std::optional<std::uint64_t> address;
	std::string problem;
};

SignatureMatch match_signature(const AnalyzedBinary &windows, const std::string &value) {
	if (value.rfind('@', 0) == 0) {
		return {std::nullopt, "the file names a symbol, which Windows binaries do not have"};
	}
	std::optional<Signature> parsed;
	try {
		parsed = parse_signature(value);
	} catch (const SignatureError &error) {
		return {std::nullopt, std::string("the file's is no signature (") + error.what() + ")"};
	}
	const Signature &signature = *parsed;
	const auto matches = find_signature(windows.binary, signature, 16);
	if (matches.size() != 1) {
		return {std::nullopt, matches.empty() ? "the file's matches nowhere"
		                                      : "the file's matches " + std::to_string(matches.size()) +
		                                            (matches.size() >= 16 ? " or more" : "") + " times"};
	}
	if (covers_relocation(windows.binary, signature, matches.front())) {
		return {std::nullopt, "the file's has fixed bytes on an address that Windows relocates"};
	}
	return {matches.front(), {}};
}

WindowsFinding check_signature(const SignatureEntry &entry, const SignatureRecipe &recipe, Platform platform,
                               ServerBinaries &binaries) {
	const Library library = recipe.library;
	const auto finding = [&](WindowsFinding::Status status, std::string detail, std::optional<WindowsEdit> edit = {}) {
		return WindowsFinding{status, platform, entry.game, signature_display_name(entry.name), std::move(detail), std::move(edit)};
	};
	// SourceMod looks the signature up in the library of its entry.
	if (const std::string &looked_up_in = entry.library_on(platform); looked_up_in != library_key(library)) {
		return finding(WindowsFinding::Status::Failed, std::string("the recipe reads ") + library_key(library) +
		                                                   ", SourceMod looks the signature up in " + looked_up_in);
	}
	const auto pair = binaries.pair(library, platform);
	if (!pair) {
		return finding(WindowsFinding::Status::Skipped, missing_binary(library, platform, binaries));
	}
	const std::string symbol = linux_symbol(entry, platform);
	WindowsSignature computed{nullptr, {}};
	try {
		computed = windows_signature(*pair, recipe.function, symbol);
	} catch (const std::exception &error) {
		return finding(WindowsFinding::Status::Failed, error.what());
	}
	WindowsEdit edit{KeyedSection::Signatures, entry.game_section, entry.name, platform_key(platform),
	                 computed.signature.text()};
	const auto value = entry.values.find(platform_key(platform));
	if (value == entry.values.end()) {
		return finding(WindowsFinding::Status::Missing, edit.text, edit);
	}
	const SignatureMatch match = match_signature(pair->windows, value->second);
	if (match.address == computed.function->address) {
		return finding(WindowsFinding::Status::Ok, value->second);
	}
	const std::string label = pair->windows.program.label_of(*computed.function);
	const std::string why = match.address ? "the file's matches at " + hex(*match.address) + ", not at " + label
	                                      : match.problem;
	return finding(WindowsFinding::Status::Differs, why + " -> " + edit.text, edit);
}

// Reads the steps of Windows tables: each with the Windows binary of its
// library and the Linux binary of the same word size as the guide. A
// position counts from the start of the function its step found until it is
// placed: then it counts from where the entry's signature matches.
class WindowsStepReader : public StepReader {
public:
	WindowsStepReader(ServerBinaries &binaries, const std::vector<SignatureEntry> &signatures)
	    : binaries_(binaries), signatures_(signatures) {}

	Reading read(const Step &step, Platform platform) override {
		try {
			const auto pair = binaries_.pair(step.library, platform);
			if (!pair) {
				return {Reading::Status::MissingBinary, 0, missing_binary(step.library, platform, binaries_)};
			}
			if (const auto *vtable = std::get_if<VtableStep>(&step.how)) {
				return {Reading::Status::Value, windows_vtable_index(*pair, *vtable), {}};
			}
			const WindowsMemberValue found = windows_member_value(*pair, std::get<MemberStep>(step.how));
			return {Reading::Status::Value, found.value, {}, found.function->address};
		} catch (const std::exception &error) {
			return {Reading::Status::Failed, 0, error.what()};
		}
	}

	Outcome place(const Outcome &computed, std::uint64_t function_address, Library library) override {
		try {
			return place_in(computed, function_address, library);
		} catch (const std::exception &error) {
			return failed(computed, error.what());
		}
	}

private:
	static Outcome failed(const Outcome &computed, std::string message) {
		return {computed.entry, computed.platform, Outcome::Status::Failed, 0, std::move(message)};
	}

	// Throws what reading the binaries throws.
	Outcome place_in(const Outcome &computed, std::uint64_t function_address, Library library) {
		const Platform platform = computed.platform;
		const WindowsPair pair = *binaries_.pair(library, platform);
		const Function &function = *pair.windows.program.function_at(function_address);
		const std::string label = pair.windows.program.label_of(function);
		const long value = computed.value;
		const OffsetEntry *entry = computed.entry;
		if (entry == nullptr) {
			return failed(computed, "its recipe finds it " + std::to_string(value) + " bytes (" +
			                            hex(static_cast<std::uint64_t>(value)) + ") into " + label +
			                            ", but the file has no \"" + platform_key(platform) +
			                            "\" section for it to write the value into");
		}
		const auto *patch = std::get_if<PatchFields>(&entry->fields);
		const std::string &signature_name =
		    patch != nullptr ? patch->signature : std::get<AddressFields>(entry->fields).signature;
		const SignatureEntry *signature = signature_named(signatures_, signature_name);
		if (signature != nullptr && signature->library_on(platform) != library_key(library)) {
			return failed(computed, "its recipe reads " + std::string(library_key(library)) + ", its signature \"" +
			                            signature_name + "\" is in " + signature->library_on(platform));
		}
		const auto signature_value = signature != nullptr ? signature->values.find(platform_key(platform))
		                                                  : std::map<std::string, std::string>::const_iterator();
		const SignatureMatch match = signature != nullptr && signature_value != signature->values.end()
		                                 ? match_signature(pair.windows, signature_value->second)
		                                 : SignatureMatch{std::nullopt, "the file has none"};
		const std::uint64_t place = function.address + static_cast<std::uint64_t>(value);
		const bool counts_from_there = match.address && *match.address >= function.address && *match.address <= place;
		if (!counts_from_there) {
			return failed(computed, "its signature \"" + signature_name + "\" must match once in " + label +
			                            ", at or before the place the recipe finds" +
			                            (match.problem.empty() ? "" : " (" + match.problem + ")"));
		}
		const auto placed = static_cast<long>(place - *match.address);
		if (patch != nullptr) {
			const std::uint64_t position = place - function.address;
			const std::uint8_t *bytes = pair.windows.binary.data_at(place, parse_patch_bytes(patch->verify).size());
			const FunctionListing listing = windows_pattern_listing(pair, function, {});
			if (const auto problem = patch_problem(*patch, bytes, listing, position)) {
				return failed(computed, "at " + format_like(entry->value, placed) + ": " + *problem);
			}
		}
		return {entry, platform, Outcome::Status::Computed, placed, {}};
	}

	ServerBinaries &binaries_;
	const std::vector<SignatureEntry> &signatures_;
};

// An offset or key: the number its recipe computes. A patch or address:
// the place its recipe finds, counted from where its signature matches.
WindowsFinding check_value(const ValueGroup &group, const std::vector<Step> &steps, Platform platform,
                           StepReader &reader) {
	const OffsetEntry *entry = entry_on(group, platform);
	const auto finding = [&](WindowsFinding::Status status, std::string detail, std::optional<WindowsEdit> edit = {}) {
		return WindowsFinding{status, platform, group.game, display_name(group.section, group.name), std::move(detail), std::move(edit)};
	};
	const Outcome outcome = evaluate_value(entry, group.section, platform, steps, reader);
	if (outcome.status == Outcome::Status::MissingBinary) {
		return finding(WindowsFinding::Status::Skipped, outcome.message);
	}
	if (outcome.status == Outcome::Status::Failed) {
		return finding(WindowsFinding::Status::Failed, outcome.message);
	}
	const long value = outcome.value;
	if (entry == nullptr) {
		if (group.section != Section::Offsets) {
			return finding(WindowsFinding::Status::Failed, "its recipe computes " + std::to_string(value) +
			                                                   ", but the file has no \"" + platform_key(platform) +
			                                                   "\" value for it");
		}
		return finding(WindowsFinding::Status::Missing, std::to_string(value),
		               WindowsEdit{KeyedSection::Offsets, group.game_section, group.name, platform_key(platform),
		                           std::to_string(value)});
	}
	if (number_of(*entry) == value) {
		return finding(WindowsFinding::Status::Ok, entry->value);
	}
	WindowsEdit edit;
	edit.entry = entry;
	edit.number = value;
	return finding(WindowsFinding::Status::Differs, entry->value + " -> " + format_like(entry->value, value), edit);
}

} // namespace

const PlatformRecipe *recipe_for(const std::vector<Recipe> &recipes, const std::string &name, const std::string &game,
                                 Platform platform) {
	for (const Recipe &recipe : recipes) {
		const auto on_platform = recipe.platforms.find(platform);
		if (recipe.name == name && recipe.applies_to_game(game) && on_platform != recipe.platforms.end()) {
			return &on_platform->second;
		}
	}
	return nullptr;
}

std::vector<WindowsFinding> check_windows(const GamedataFile &gamedata, const std::vector<Recipe> &recipes,
                                          ServerBinaries &binaries) {
	const std::vector<SignatureEntry> signatures = tf2_signature_entries(gamedata);
	std::vector<WindowsFinding> findings;
	for (const SignatureEntry &entry : signatures) {
		for (const Platform platform : kWindowsPlatforms) {
			const PlatformRecipe *recipe = recipe_for(recipes, entry.name, entry.game, platform);
			if (recipe != nullptr && recipe->signature) {
				try {
					findings.push_back(check_signature(entry, *recipe->signature, platform, binaries));
				} catch (const std::exception &error) {
					findings.push_back({WindowsFinding::Status::Failed, platform, entry.game, signature_display_name(entry.name),
					                    error.what(), {}});
				}
			}
		}
	}
	WindowsStepReader reader(binaries, signatures);
	for (const ValueGroup &group : tf2_value_groups(gamedata)) {
		// A key without a platform section holds every platform's value: no
		// Windows table computes it.
		const bool is_for_every_platform = group.by_platform.size() == 1 && group.by_platform.count("") != 0;
		for (const Platform platform : kWindowsPlatforms) {
			const PlatformRecipe *recipe = recipe_for(recipes, group.name, group.game, platform);
			if (is_for_every_platform || recipe == nullptr || recipe->readings.empty()) {
				continue;
			}
			try {
				findings.push_back(check_value(group, recipe->readings, platform, reader));
			} catch (const std::exception &error) {
				findings.push_back({WindowsFinding::Status::Failed, platform, group.game, display_name(group.section, group.name), error.what(), {}});
			}
		}
	}
	return findings;
}

std::optional<NextEdits> with_next_edits(const GamedataFile &gamedata, const std::vector<WindowsFinding> &findings) {
	std::vector<NewValue> numbers;
	std::vector<std::size_t> with_numbers;
	for (std::size_t i = 0; i < findings.size(); ++i) {
		const std::optional<WindowsEdit> &edit = findings[i].edit;
		if (!edit) {
			continue;
		}
		if (edit->entry == nullptr) {
			return NextEdits{gamedata.with_key(edit->section, edit->game_section, edit->name, edit->key, edit->text), {i}};
		}
		numbers.push_back({edit->entry, edit->number});
		with_numbers.push_back(i);
	}
	if (numbers.empty()) {
		return std::nullopt;
	}
	return NextEdits{gamedata.with_values(numbers), std::move(with_numbers)};
}

} // namespace gamedata_recipes
