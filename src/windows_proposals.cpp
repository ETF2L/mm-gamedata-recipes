// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/windows_proposals.hpp"

#include <algorithm>

#include "gamedata_recipes/tf2_gamedata.hpp"
#include "gamedata_recipes/windows_check.hpp"
#include "gamedata_recipes/windows_recipes.hpp"

namespace gamedata_recipes {

namespace {

bool has_recipe_of_any_kind(const std::vector<Recipe> &recipes, const std::string &name, const std::string &game) {
	return std::any_of(recipes.begin(), recipes.end(),
	                   [&](const Recipe &recipe) { return recipe.name == name && recipe.applies_to_game(game); });
}

// The "games" a new recipe needs to apply to its entry's game section: none
// for "tf" in a file whose recipes all apply to it, nor for another table
// of a recipe that applies to it already.
std::optional<std::string> games_of_new_recipe(const std::vector<Recipe> &recipes, const std::string &game,
                                               bool name_has_recipe) {
	const bool applies_anyway =
	    name_has_recipe || (game == "tf" && std::all_of(recipes.begin(), recipes.end(), [&](const Recipe &recipe) {
		                        return recipe.applies_to_game(game);
	                        }));
	return applies_anyway ? std::nullopt : std::optional<std::string>(game);
}

// The signature of a Linux symbol's counterpart is provable when the
// evidence for the counterpart is strong and it has a unique signature: what
// a recipe with an empty Windows table computes. Why not otherwise.
// The Linux symbol must be in the library SourceMod looks the Windows
// signature up in.
std::optional<std::string> why_signature_is_unprovable(const SignatureEntry &entry, Platform platform,
                                                       ServerBinaries &binaries) {
	const std::string &library_name = entry.library_on(platform);
	const auto library = parse_library(library_name);
	const auto pair = library ? binaries.pair(*library, platform) : std::nullopt;
	if (!pair) {
		return "no " + library_name + " binaries for " + platform_key(platform) + " and its Linux partner";
	}
	const std::string symbol = linux_symbol(entry, platform);
	if (symbol.empty()) {
		return std::string("the entry has no Linux symbol to start from: name the function by \"text\" or \"via\"");
	}
	const Platform linux_platform = *linux_reference_platform(entry.values, platform);
	if (const std::string &linux_library = entry.library_on(linux_platform); linux_library != library_name) {
		return "its " + std::string(platform_key(linux_platform)) + " signature is in " + linux_library + ", its " +
		       platform_key(platform) + " one in " + library_name + ": name the function by \"text\" or \"via\"";
	}
	try {
		windows_signature(*pair, FunctionRef{}, symbol);
		return std::nullopt;
	} catch (const std::exception &error) {
		return std::string(error.what());
	}
}

Proposal propose_signature(const SignatureEntry &entry, const std::vector<Recipe> &recipes,
                           ServerBinaries &binaries) {
	Proposal proposal{Proposal::Kind::Signature, entry.name, entry.game, signature_display_name(entry.name)};
	proposal.library = entry.library;
	for (const Platform platform : kWindowsPlatforms) {
		const PlatformRecipe *on_platform = recipe_for(recipes, entry.name, entry.game, platform);
		if (on_platform != nullptr && on_platform->signature) {
			continue;
		}
		if (const auto why = why_signature_is_unprovable(entry, platform, binaries)) {
			proposal.unprovable[platform] = *why;
			continue;
		}
		// The table's library is that of the first platform; a platform
		// whose signature is looked up in another names its own.
		if (proposal.provable.empty()) {
			proposal.library = entry.library_on(platform);
		}
		proposal.provable.insert(platform);
		proposal.libraries[platform] = entry.library_on(platform);
	}
	return proposal;
}

// The Windows index a vtable recipe computes on the platform; none when it
// computes none.
std::optional<long> windows_index_of(const VtableRecipe &recipe, Platform platform, ServerBinaries &binaries) {
	const auto pair = binaries.pair(recipe.library, platform);
	const auto symbol = vtable_symbol_of(recipe.class_name);
	if (!pair || !symbol) {
		return std::nullopt;
	}
	try {
		return windows_vtable_index(*pair, VtableStep{*symbol, recipe.method});
	} catch (const RecipeError &) {
		return std::nullopt;
	}
}

// An offset named "Class::Method" or "Method" is a vtable index when the
// Linux vtable of the class (or of a class it inherits from; for a bare
// method, of any class) has a function of that name at the file's Linux
// value, and the Windows index can be computed. Bare methods must give one
// Windows index whatever the class.
std::optional<VtableRecipe> vtable_recipe_of(const ValueGroup &group, Platform platform, ServerBinaries &binaries) {
	const OffsetEntry *const *reference = linux_reference(group.by_platform, platform);
	if (group.section != Section::Offsets || reference == nullptr) {
		return std::nullopt;
	}
	long linux_value = 0;
	try {
		linux_value = parse_offset_value(Section::Offsets, (*reference)->value);
	} catch (const GamedataError &) {
		return std::nullopt;
	}
	if (linux_value < 0) {
		return std::nullopt;
	}
	const std::size_t scope = group.name.rfind("::");
	const std::string method = scope == std::string::npos ? group.name : group.name.substr(scope + 2);
	for (const Library library : {Library::Server, Library::Engine}) {
		const auto pair = binaries.pair(library, platform);
		if (!pair) {
			continue;
		}
		const Classes &classes = pair->linux_binary.classes;
		std::vector<std::string> candidates;
		if (scope != std::string::npos) {
			candidates.push_back(group.name.substr(0, scope));
			for (auto &ancestor : classes.ancestors_of(candidates.front())) {
				candidates.push_back(std::move(ancestor));
			}
		} else {
			for (const Vtable &vtable : classes.vtables()) {
				if (vtable.offset == 0) {
					candidates.push_back(vtable.class_name);
				}
			}
		}
		std::optional<VtableRecipe> found;
		std::optional<long> windows_index;
		bool agrees = true;
		for (const std::string &class_name : candidates) {
			const Vtable *vtable = classes.primary_of(class_name);
			const auto index = static_cast<std::size_t>(linux_value);
			// A recipe names a class by its plain name.
			const auto symbol = vtable_symbol_of(class_name);
			if (vtable == nullptr || index >= vtable->slots.size() || !symbol || *symbol == class_name) {
				continue;
			}
			const auto &names = vtable->slots[index].names;
			const auto slot_symbol = std::find_if(names.begin(), names.end(),
			                                      [&](const std::string &name) { return method_name(name) == method; });
			if (slot_symbol == names.end()) {
				continue;
			}
			const VtableRecipe recipe{library, class_name, *slot_symbol};
			const auto computed = windows_index_of(recipe, platform, binaries);
			if (!computed) {
				continue;
			}
			agrees = agrees && (!windows_index || *windows_index == *computed);
			windows_index = computed;
			found = found ? found : recipe;
			if (scope != std::string::npos) {
				break;
			}
		}
		if (found && agrees) {
			return found;
		}
	}
	return std::nullopt;
}

Proposal propose_vtable_index(const ValueGroup &group, const std::vector<Recipe> &recipes, ServerBinaries &binaries) {
	Proposal proposal{Proposal::Kind::VtableIndex, group.name, group.game, display_name(group.section, group.name)};
	std::vector<Platform> lacking;
	for (const Platform platform : kWindowsPlatforms) {
		const PlatformRecipe *on_platform = recipe_for(recipes, group.name, group.game, platform);
		if (on_platform == nullptr || on_platform->readings.empty()) {
			lacking.push_back(platform);
		}
	}
	for (const Platform platform : lacking) {
		if ((proposal.vtable = vtable_recipe_of(group, platform, binaries))) {
			proposal.library = library_key(proposal.vtable->library);
			break;
		}
	}
	const std::string why = group.section == Section::Offsets
	                            ? "No vtable index the tool can prove: for a member offset, write a member recipe "
	                              "(function, pattern)."
	                            : "Write a recipe with value = \"position\" or \"operand\" (function, pattern); the file "
	                              "needs a section for the platform.";
	// One table of the recipe serves every platform: a platform is provable
	// when that recipe computes its index.
	for (const Platform platform : lacking) {
		if (proposal.vtable && windows_index_of(*proposal.vtable, platform, binaries)) {
			proposal.provable.insert(platform);
		} else {
			proposal.unprovable[platform] = why;
		}
	}
	return proposal;
}

std::string platform_list(const std::map<Platform, std::string> &platforms) {
	std::string list;
	for (const auto &[platform, why] : platforms) {
		list += (list.empty() ? "" : " and ") + std::string(platform_key(platform));
	}
	return list;
}

std::string quoted(const std::string &text) {
	return "\"" + text + "\"";
}

// The head of the new table: a comment and the table's name.
std::string table_head(const Proposal &proposal, const std::string &what) {
	if (!proposal.name_has_recipe) {
		return "# " + what + ".\n[" + quoted(proposal.name) + "]\n";
	}
	return "# " + proposal.title + ": its name has a recipe already. Add this as another table of it\n" +
	       "# (write every table of the name as [[" + quoted(proposal.name) + "]]):\n[[" + quoted(proposal.name) +
	       "]]\n";
}

// A table per platform, which names its library when it differs from the
// recipe's.
std::string windows_tables(const Proposal &proposal) {
	std::string tables;
	for (const Platform platform : proposal.provable) {
		const auto library = proposal.libraries.find(platform);
		const bool names_library = library != proposal.libraries.end() && library->second != proposal.library;
		tables += platform == Platform::Windows ? "windows   = " : "windows64 = ";
		tables += names_library ? "{ library = " + quoted(library->second) + " }\n" : std::string("{}\n");
	}
	return tables;
}

std::string games_line(const Proposal &proposal) {
	return proposal.games ? "games     = [" + quoted(*proposal.games) + "]\n" : std::string();
}

std::string signature_text(const Proposal &proposal) {
	std::string text;
	for (const auto &[platform, why] : proposal.unprovable) {
		text += "# " + proposal.title + ", " + platform_key(platform) + ": no recipe. " + why + "\n";
	}
	if (proposal.provable.empty()) {
		return text + "\n";
	}
	return text + table_head(proposal, "The signature of the entry's Linux symbol's counterpart") +
	       games_line(proposal) + "library   = " + quoted(proposal.library) + "\n" +
	       windows_tables(proposal) + "\n";
}

std::string vtable_index_text(const Proposal &proposal) {
	if (proposal.provable.empty()) {
		return "# " + proposal.title + ", " + platform_list(proposal.unprovable) + ": no recipe. " +
		       proposal.unprovable.begin()->second + "\n\n";
	}
	const VtableRecipe &recipe = *proposal.vtable;
	std::string text = table_head(proposal, "The index of " + demangled(recipe.method) + " in the vtable of " +
	                                            recipe.class_name) +
	                   games_line(proposal) + "library   = " + quoted(proposal.library) + "\n" +
	                   "vtable    = " + quoted(recipe.class_name) + "\n" + "method    = " + quoted(recipe.method) +
	                   "\n" + windows_tables(proposal);
	for (const auto &[platform, why] : proposal.unprovable) {
		text += "# " + proposal.title + ", " + platform_key(platform) + ": no vtable index the tool can prove.\n";
	}
	return text + "\n";
}

} // namespace

std::vector<Proposal> propose_windows_recipes(const GamedataFile &gamedata, const std::vector<Recipe> &recipes,
                                              ServerBinaries &binaries) {
	std::vector<Proposal> proposals;
	const auto add = [&](Proposal proposal) {
		if (proposal.provable.empty() && proposal.unprovable.empty()) {
			return;
		}
		proposal.name_has_recipe = has_recipe_of_any_kind(recipes, proposal.name, proposal.game);
		proposal.games = games_of_new_recipe(recipes, proposal.game, proposal.name_has_recipe);
		proposals.push_back(std::move(proposal));
	};
	for (const SignatureEntry &entry : tf2_signature_entries(gamedata)) {
		add(propose_signature(entry, recipes, binaries));
	}
	for (const ValueGroup &group : tf2_value_groups(gamedata)) {
		// Only an entry with a value for some platform has Windows values to
		// find: not one value for every platform, nor a send property
		// ("class" and "prop").
		const bool has_platform_values =
		    std::any_of(group.by_platform.begin(), group.by_platform.end(),
		                [](const auto &value) { return parse_platform(value.first).has_value(); });
		if (group.section != Section::Keys && has_platform_values) {
			add(propose_vtable_index(group, recipes, binaries));
		}
	}
	return proposals;
}

std::string proposal_text(const Proposal &proposal) {
	return proposal.kind == Proposal::Kind::Signature ? signature_text(proposal) : vtable_index_text(proposal);
}

} // namespace gamedata_recipes
