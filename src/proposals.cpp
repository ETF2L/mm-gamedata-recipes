// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/proposals.hpp"

#include <algorithm>
#include <iterator>
#include <tuple>

#include "gamedata_recipes/classes.hpp"
#include "gamedata_recipes/offsets.hpp"
#include "gamedata_recipes/pairing.hpp"

#include "gamedata_recipes/tf2_gamedata.hpp"
#include "gamedata_recipes/windows_check.hpp"
#include "gamedata_recipes/windows_recipes.hpp"

namespace gamedata_recipes {

namespace {

bool has_recipe_of_any_kind(const std::vector<Recipe> &recipes, const std::string &name, const std::string &game) {
	return std::any_of(recipes.begin(), recipes.end(),
	                   [&](const Recipe &recipe) { return recipe.name == name && recipe.applies_to_game(game); });
}

// The "games" a new recipe needs to apply to its entry's game section alone:
// none for "tf" in a file whose recipes all apply to it, unless another
// section the check reads has a value of the name (a recipe for every game
// would check that one too); none for another table of a recipe that applies
// to it already.
std::optional<std::string> games_of_new_recipe(const std::vector<Recipe> &recipes, const std::string &game,
                                               bool name_has_recipe, bool name_is_read_elsewhere) {
	const bool applies_to_all = std::all_of(recipes.begin(), recipes.end(),
	                                        [&](const Recipe &recipe) { return recipe.applies_to_game(game); });
	const bool applies_anyway = name_has_recipe || (game == "tf" && applies_to_all && !name_is_read_elsewhere);
	return applies_anyway ? std::nullopt : std::optional<std::string>(game);
}

// Another game section than the group's, which the check reads, has a value
// of the group's name for some platform in the same section.
bool is_read_elsewhere(const GamedataFile &gamedata, const ValueGroup &group) {
	return std::any_of(gamedata.entries().begin(), gamedata.entries().end(), [&](const OffsetEntry &entry) {
		return entry.name == group.name && entry.section() == group.section && entry.game != group.game &&
		       !entry.platform.empty() && tf2_reads(gamedata.game_sections()[entry.game_section], entry.at);
	});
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
                           ServerBinaries &binaries, const std::set<Platform> &platforms) {
	Proposal proposal{Proposal::Kind::Signature, entry.name, entry.game, signature_display_name(entry.name)};
	proposal.library = entry.library;
	for (const Platform platform : kWindowsPlatforms) {
		const PlatformRecipe *on_platform = recipe_for(recipes, entry.name, entry.game, platform);
		if (platforms.count(platform) == 0 || (on_platform != nullptr && on_platform->signature)) {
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

// What a recipe's step gives on a Linux platform, as gamedata-check reads
// it; none when it gives nothing.
std::optional<long> linux_value_of(const Step &step, Platform platform, StepReader &reader) {
	const Reading reading = reader.read(step, platform);
	return reading.status == Reading::Status::Value ? std::optional<long>(reading.value) : std::nullopt;
}

Step vtable_step(const VtableRecipe &recipe) {
	return Step{recipe.library,
	            VtableStep{*vtable_symbol_of(recipe.class_name), recipe.method,
	                       recipe.part ? typeinfo_symbol_of(*recipe.part) : std::nullopt}};
}

// The file's value of the group on a platform, as its section's reader
// reads it; none when the file has none there or it is no number.
std::optional<long> file_value(const ValueGroup &group, Platform platform) {
	const auto entry = group.by_platform.find(platform_key(platform));
	if (entry == group.by_platform.end()) {
		return std::nullopt;
	}
	try {
		return parse_offset_value(group.section, entry->second->value);
	} catch (const GamedataError &) {
		return std::nullopt;
	}
}

// The Linux platforms the file has a value of the group for.
std::set<Platform> file_linux_platforms(const ValueGroup &group) {
	std::set<Platform> platforms;
	for (const Platform platform : kLinuxPlatforms) {
		if (group.by_platform.count(platform_key(platform)) != 0) {
			platforms.insert(platform);
		}
	}
	return platforms;
}

// The step computes the file's value on the Linux platform.
bool computes_file_value(const Step &step, const ValueGroup &group, Platform platform, StepReader &reader) {
	const auto expected = file_value(group, platform);
	return expected && linux_value_of(step, platform, reader) == expected;
}

// The Linux platforms of the file whose value the step computes.
std::set<Platform> computed_linux_platforms(const Step &step, const ValueGroup &group, StepReader &reader) {
	std::set<Platform> computed;
	for (const Platform platform : file_linux_platforms(group)) {
		if (computes_file_value(step, group, platform, reader)) {
			computed.insert(platform);
		}
	}
	return computed;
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
		return windows_vtable_index(*pair, std::get<VtableStep>(vtable_step(recipe).how));
	} catch (const RecipeError &) {
		return std::nullopt;
	}
}

// The classes whose primary vtable may hold the method an offset's name
// names: the class of "Class::Method" and those it inherits from, or for a
// bare "Method" every class.
std::vector<std::string> candidate_classes(const std::string &name, const Classes &classes) {
	const std::size_t scope = name.rfind("::");
	std::vector<std::string> candidates;
	if (scope != std::string::npos) {
		candidates.push_back(name.substr(0, scope));
		for (auto &ancestor : classes.ancestors_of(candidates.front())) {
			candidates.push_back(std::move(ancestor));
		}
		return candidates;
	}
	for (const Vtable &vtable : classes.vtables()) {
		if (vtable.offset == 0) {
			candidates.push_back(vtable.class_name);
		}
	}
	return candidates;
}

std::string method_of(const std::string &name) {
	const std::size_t scope = name.rfind("::");
	return scope == std::string::npos ? name : name.substr(scope + 2);
}

// The symbol of the function of the name's method in the vtable's slot: of
// the function itself where the slot holds a thunk to it; none when the
// slot holds no function of that name.
std::optional<std::string> method_in_slot(const Vtable &vtable, std::size_t slot, const std::string &method) {
	if (slot >= vtable.slots.size()) {
		return std::nullopt;
	}
	const auto &names = vtable.slots[slot].names;
	const auto slot_symbol = std::find_if(names.begin(), names.end(),
	                                      [&](const std::string &each) { return method_name(each) == method; });
	return slot_symbol != names.end() ? std::optional<std::string>(thunk_target(*slot_symbol)) : std::nullopt;
}

// The vtable recipes whose slot at the value index holds a function of the
// name's method, in the Linux classes given: those of primary vtables
// first, then those of the parts of second bases, which the image's
// typeinfo names. A part comes after the primary vtable of its class, which
// may have the method at the same index: GCC gives an override of a second
// base's function a slot there too, which MSVC does not, so on Windows only
// the part can have it.
std::vector<VtableRecipe> vtable_candidates(const std::string &name, long index, Library library,
                                            const Classes &classes, const ElfImage &image) {
	std::vector<VtableRecipe> found;
	if (index < 0) {
		return found;
	}
	const std::string method = method_of(name);
	const auto slot = static_cast<std::size_t>(index);
	std::vector<std::string> named_classes;
	for (const std::string &class_name : candidate_classes(name, classes)) {
		// A recipe names a class by its plain name.
		const auto symbol = vtable_symbol_of(class_name);
		if (symbol && *symbol != class_name) {
			named_classes.push_back(class_name);
		}
	}
	for (const std::string &class_name : named_classes) {
		const Vtable *vtable = classes.primary_of(class_name);
		const auto symbol = vtable != nullptr ? method_in_slot(*vtable, slot, method) : std::nullopt;
		if (symbol) {
			found.push_back(VtableRecipe{library, class_name, *symbol});
		}
	}
	for (const std::string &class_name : named_classes) {
		const std::vector<BasePart> parts = base_parts(image, *typeinfo_symbol_of(class_name));
		for (const Vtable *vtable : classes.of_class(class_name)) {
			const BasePart *part = vtable->offset != 0 ? part_at(parts, vtable->offset) : nullptr;
			const auto symbol = part != nullptr ? method_in_slot(*vtable, slot, method) : std::nullopt;
			if (!symbol) {
				continue;
			}
			found.push_back(VtableRecipe{library, class_name, *symbol, part_key_of(*part)});
		}
	}
	return found;
}

// An offset named "Class::Method" or "Method" is a vtable index on Windows
// when the Linux vtable of the class (or of a class it inherits from; for a
// bare method, of any class) has a function of that name at the file's
// Linux value, and the Windows index can be computed: the first candidate
// that gives one counts, a primary vtable before a part. Bare methods must
// give one Windows index whatever the class.
std::optional<VtableRecipe> windows_vtable_recipe_of(const ValueGroup &group, Platform platform,
                                                     ServerBinaries &binaries) {
	const OffsetEntry *const *reference = linux_reference(group.by_platform, platform);
	if (reference == nullptr) {
		return std::nullopt;
	}
	long linux_value = 0;
	try {
		linux_value = parse_offset_value(group.section, (*reference)->value);
	} catch (const GamedataError &) {
		return std::nullopt;
	}
	const bool is_bare = group.name.find("::") == std::string::npos;
	for (const Library library : {Library::Server, Library::Engine}) {
		const auto pair = binaries.pair(library, platform);
		if (!pair) {
			continue;
		}
		std::optional<VtableRecipe> found;
		std::optional<long> windows_index;
		bool agrees = true;
		for (const VtableRecipe &recipe :
		     vtable_candidates(group.name, linux_value, library, pair->linux_binary.classes,
		                       *pair->linux_binary.binary.elf())) {
			const auto computed = windows_index_of(recipe, platform, binaries);
			if (!computed) {
				continue;
			}
			agrees = agrees && (!windows_index || *windows_index == *computed);
			windows_index = computed;
			found = found ? found : recipe;
			if (!is_bare) {
				break;
			}
		}
		if (found && agrees) {
			return found;
		}
	}
	return std::nullopt;
}

// An offset named like a virtual function is a vtable index on a Linux
// platform when a class's vtable has a function of that name at the file's
// value there; the recipe computes it, as gamedata-check reads it.
std::optional<VtableRecipe> linux_vtable_recipe_of(const ValueGroup &group, Platform platform,
                                                   ServerBinaries &binaries, StepReader &reader) {
	const auto value = file_value(group, platform);
	if (!value) {
		return std::nullopt;
	}
	for (const Library library : {Library::Server, Library::Engine}) {
		const AnalyzedBinary *binary = binaries.analyzed(library, platform);
		if (binary == nullptr) {
			continue;
		}
		for (const VtableRecipe &recipe :
		     vtable_candidates(group.name, *value, library, binary->classes, *binary->binary.elf())) {
			if (computes_file_value(vtable_step(recipe), group, platform, reader)) {
				return recipe;
			}
		}
	}
	return std::nullopt;
}

// A function of a Linux binary as people write it: its class and method
// ("CBaseClient::GetNetChannel") and the number of its parameters.
struct NamedFunction {
	std::string qualified;
	std::string symbol;
	std::size_t parameters = 0;
	std::uint64_t address = 0;
};

std::size_t parameter_count(const std::string &parameters) {
	if (parameters.empty() || parameters == "void") {
		return 0;
	}
	std::size_t count = 1;
	int depth = 0;
	for (const char c : parameters) {
		depth += (c == '<' || c == '(') ? 1 : (c == '>' || c == ')') ? -1 : 0;
		count += (c == ',' && depth == 0) ? 1 : 0;
	}
	return count;
}

using FunctionsByName = std::multimap<std::string, NamedFunction>; // by qualified name

// The functions of a Linux binary whose readable name is "Class::Method(...)".
FunctionsByName named_functions(const AnalyzedBinary &binary) {
	FunctionsByName functions;
	for (const Function &function : binary.program.functions()) {
		for (const std::string &symbol : binary.binary.names_at(function.address)) {
			const std::string readable = demangled(symbol);
			const std::size_t open = readable.find('(');
			const std::size_t close = readable.rfind(')');
			if (open == std::string::npos || close == std::string::npos || close < open ||
			    readable.find("::") > open) {
				continue;
			}
			const std::string qualified = readable.substr(0, open);
			functions.emplace(qualified,
			                  NamedFunction{qualified, symbol,
			                                parameter_count(readable.substr(open + 1, close - open - 1)),
			                                function.address});
		}
	}
	return functions;
}

// The named functions of the Linux binaries, each binary's worked out at its
// first request: demangling every symbol of a binary takes a while.
class FunctionNames {
public:
	explicit FunctionNames(ServerBinaries &binaries) : binaries_(binaries) {}

	// The analyzed binary and its functions; none when there is no binary.
	// Throws what ServerBinaries::analyzed throws.
	std::optional<std::pair<const AnalyzedBinary *, const FunctionsByName *>> of(Library library, Platform platform) {
		const AnalyzedBinary *binary = binaries_.analyzed(library, platform);
		if (binary == nullptr) {
			return std::nullopt;
		}
		auto found = by_binary_.find({library, platform});
		if (found == by_binary_.end()) {
			found = by_binary_.emplace(std::make_pair(library, platform), named_functions(*binary)).first;
		}
		return std::make_pair(binary, &found->second);
	}

private:
	ServerBinaries &binaries_;
	std::map<std::pair<Library, Platform>, FunctionsByName> by_binary_;
};

// The part of a member's name that its getter and setter carry: "m_iHealth"
// gives "Health", "m_NetChannel" "NetChannel"; none for a name that is not
// "m_..." or has nothing after its type prefix.
std::optional<std::string> accessor_stem(const std::string &member) {
	if (member.rfind("m_", 0) != 0) {
		return std::nullopt;
	}
	std::string stem = member.substr(2);
	const auto first_upper = std::find_if(stem.begin(), stem.end(), [](char c) { return c >= 'A' && c <= 'Z'; });
	const bool all_lower_before =
	    std::all_of(stem.begin(), first_upper, [](char c) { return c >= 'a' && c <= 'z'; });
	if (first_upper != stem.end() && all_lower_before) {
		stem.erase(stem.begin(), first_upper);
	}
	if (stem.empty()) {
		return std::nullopt;
	}
	stem[0] = static_cast<char>(stem[0] >= 'a' && stem[0] <= 'z' ? stem[0] - 'a' + 'A' : stem[0]);
	return stem;
}

// The plain shapes of a getter, which returns the member, and of a setter,
// which stores its only argument into it, on 32-bit and 64-bit Linux.
struct AccessorPattern {
	bool is_setter;
	const char *source;
};
const AccessorPattern kAccessorPatterns[] = {
    {false, R"(^mov [er]ax, \[(?!e[bs]p)\w+\+(0x[0-9a-f]+)\]\n(?:pop ebp\n)?ret$)"},
    {false, R"(^movzx eax, (?:byte|word) ptr \[(?!e[bs]p)\w+\+(0x[0-9a-f]+)\]\n(?:pop ebp\n)?ret$)"},
    {false, R"(^(?:fld|movss xmm0,) dword ptr \[(?!e[bs]p)\w+\+(0x[0-9a-f]+)\]\n(?:pop ebp\n)?ret$)"},
    {true, R"(^mov (?:\w+ ptr )?\[rdi\+(0x[0-9a-f]+)\], (?:rsi|esi|si|sil)\nret$)"},
    {true, R"(^mov \w+, \[ebp\+0xc\]\n(?:.*\n){0,2}?)"
           R"(mov (?:\w+ ptr )?\[(?!e[bs]p)\w+\+(0x[0-9a-f]+)\], \w+\n(?:pop ebp\n)?ret$)"},
};

// The accessors of a member that may show its offset: in its class and the
// classes it inherits from, getters "Get<Stem>", "Is<Stem>" and "<Stem>"
// without parameters and setters "Set<Stem>" with one, in that order.
std::vector<NamedFunction> accessors_of(const std::string &name, const AnalyzedBinary &binary,
                                        const FunctionsByName &functions) {
	const std::size_t scope = name.rfind("::");
	const auto stem = scope == std::string::npos ? std::nullopt : accessor_stem(name.substr(scope + 2));
	if (!stem) {
		return {};
	}
	std::vector<std::string> classes{name.substr(0, scope)};
	for (auto &ancestor : binary.classes.ancestors_of(classes.front())) {
		classes.push_back(std::move(ancestor));
	}
	std::vector<NamedFunction> accessors;
	for (const std::string &class_name : classes) {
		const std::pair<std::string, std::size_t> wanted[] = {
		    {"Get" + *stem, 0}, {"Is" + *stem, 0}, {*stem, 0}, {"Set" + *stem, 1}};
		for (const auto &[method, parameters] : wanted) {
			const auto [first, last] = functions.equal_range(class_name + "::" + method);
			for (auto function = first; function != last; ++function) {
				if (function->second.parameters == parameters) {
					accessors.push_back(function->second);
				}
			}
		}
	}
	return accessors;
}

// The member recipe of an accessor on the Linux platforms given: for each,
// the first pattern of the accessor's kind that computes the file's value
// there; none when it computes it nowhere.
std::optional<MemberRecipe> accessor_recipe(const NamedFunction &accessor, Library library, const ValueGroup &group,
                                            const std::vector<Platform> &platforms, StepReader &reader) {
	const bool is_setter = accessor.parameters == 1;
	MemberRecipe recipe{library, accessor.symbol, is_setter, {}};
	for (const Platform platform : platforms) {
		for (const AccessorPattern &pattern : kAccessorPatterns) {
			if (pattern.is_setter != is_setter) {
				continue;
			}
			MemberStep member{FunctionRef{accessor.symbol}, Pattern::compile(pattern.source), std::nullopt};
			const Step step{library, std::move(member)};
			if (computes_file_value(step, group, platform, reader)) {
				recipe.patterns[platform] = pattern.source;
				break;
			}
		}
	}
	return recipe.patterns.empty() ? std::nullopt : std::optional<MemberRecipe>(recipe);
}

// A function of a Linux binary: its library, platform and address.
using FunctionAt = std::tuple<Library, Platform, std::uint64_t>;

// A function of a Linux binary by the symbol that names it.
using SymbolOn = std::tuple<Library, Platform, std::string>;

// The functions a symbol names in the Linux binary of a library and
// platform; none without the binary.
std::set<FunctionAt> functions_named(const SymbolOn &symbol, FunctionNames &names) {
	const auto &[library, platform, name] = symbol;
	const auto binary = names.of(library, platform);
	if (!binary) {
		return {};
	}
	std::set<FunctionAt> functions;
	for (const Symbol &named : binary->first->binary.symbols_named(name)) {
		functions.emplace(library, platform, named.address);
	}
	return functions;
}

// The member recipes a value still wants: each Linux platform of wanted
// wants that many more readings, and the functions read_already names have
// one already on their platform. The accessors are taken in the order of
// the most platforms they compute the file's value on (in the order found
// on a tie), each on the platforms that still want a reading and where it
// reads no function taken or read already, under another symbol as well.
std::vector<MemberRecipe> member_recipes_of(const ValueGroup &group, std::map<Platform, unsigned> wanted,
                                            const std::set<SymbolOn> &read_already, FunctionNames &names,
                                            StepReader &reader) {
	std::vector<Platform> platforms;
	for (const auto &[platform, count] : wanted) {
		platforms.push_back(platform);
	}
	std::vector<MemberRecipe> candidates;
	std::set<std::pair<Library, std::string>> tried;
	for (const Platform platform : platforms) {
		for (const Library library : {Library::Server, Library::Engine}) {
			const auto binary = names.of(library, platform);
			if (!binary) {
				continue;
			}
			for (const NamedFunction &accessor : accessors_of(group.name, *binary->first, *binary->second)) {
				if (!tried.emplace(library, accessor.symbol).second) {
					continue;
				}
				if (auto recipe = accessor_recipe(accessor, library, group, platforms, reader)) {
					candidates.push_back(std::move(*recipe));
				}
			}
		}
	}
	std::stable_sort(candidates.begin(), candidates.end(), [](const MemberRecipe &a, const MemberRecipe &b) {
		return a.patterns.size() > b.patterns.size();
	});
	std::set<FunctionAt> taken;
	for (const SymbolOn &symbol : read_already) {
		taken.merge(functions_named(symbol, names));
	}
	std::vector<MemberRecipe> recipes;
	for (MemberRecipe &candidate : candidates) {
		std::set<FunctionAt> reads;
		for (auto pattern = candidate.patterns.begin(); pattern != candidate.patterns.end();) {
			std::set<FunctionAt> functions =
			    functions_named({candidate.library, pattern->first, candidate.function}, names);
			const bool reads_taken = std::any_of(functions.begin(), functions.end(),
			                                     [&](const FunctionAt &function) { return taken.count(function); });
			if (wanted[pattern->first] == 0 || reads_taken) {
				pattern = candidate.patterns.erase(pattern);
				continue;
			}
			reads.merge(functions);
			++pattern;
		}
		if (candidate.patterns.empty()) {
			continue;
		}
		for (const auto &[platform, pattern] : candidate.patterns) {
			--wanted[platform];
		}
		taken.merge(reads);
		recipes.push_back(std::move(candidate));
	}
	return recipes;
}

// How many more readings a member offset wants on each Linux platform it
// has a value on, and the functions its recipes read there already: two
// where it has no reading, one where its one reading reads a function.
// None where it has two, or a vtable index.
struct MemberWants {
	std::map<Platform, unsigned> readings;
	std::set<SymbolOn> read_already;
};

MemberWants member_wants(const ValueGroup &group, const std::vector<Recipe> &recipes,
                         const std::set<Platform> &platforms) {
	MemberWants wants;
	for (const Platform platform : kLinuxPlatforms) {
		if (platforms.count(platform) == 0 || !file_value(group, platform)) {
			continue;
		}
		const PlatformRecipe *on_platform = recipe_for(recipes, group.name, group.game, platform);
		if (on_platform == nullptr || on_platform->readings.empty()) {
			wants.readings[platform] = 2;
			continue;
		}
		const Step &first = on_platform->readings.front();
		const auto *member = std::get_if<MemberStep>(&first.how);
		if (on_platform->readings.size() != 1 || member == nullptr) {
			continue;
		}
		wants.readings[platform] = 1;
		// A Linux step names its function by its symbol.
		wants.read_already.emplace(first.library, platform, std::get<std::string>(member->function.by));
	}
	return wants;
}

// The Linux tables of a member recipe: its platforms, unless it computes
// every Linux value of the file with one pattern.
std::set<Platform> member_linux_tables(const MemberRecipe &recipe, const ValueGroup &group) {
	std::set<Platform> proven;
	std::set<std::string> patterns;
	for (const auto &[platform, pattern] : recipe.patterns) {
		proven.insert(platform);
		patterns.insert(pattern);
	}
	return proven == file_linux_platforms(group) && patterns.size() == 1 ? std::set<Platform>{} : proven;
}

const char *const kWindowsValueWhy = "No vtable index the tool can prove: for a member offset, write a member recipe "
                                     "(function, pattern).";
const char *const kLinuxValueWhy = "No vtable index and no getter or setter the tool can prove: write a member "
                                   "recipe (function, pattern).";
const char *const kWindowsPlaceWhy = "Write a recipe with value = \"position\" or \"operand\" (function, pattern); "
                                     "the file needs a section for the platform.";
const char *const kLinuxPlaceWhy = "Write a recipe with value = \"position\" or \"operand\" (function, pattern).";

bool lacks_recipe(const std::vector<Recipe> &recipes, const ValueGroup &group, Platform platform) {
	const PlatformRecipe *on_platform = recipe_for(recipes, group.name, group.game, platform);
	return on_platform == nullptr || on_platform->readings.empty();
}

Proposal propose_value(const ValueGroup &group, const std::vector<Recipe> &recipes, ServerBinaries &binaries,
                       const std::set<Platform> &platforms, StepReader &reader, FunctionNames &names) {
	Proposal proposal{Proposal::Kind::VtableIndex, group.name, group.game, display_name(group.section, group.name)};
	const bool is_value = group.section == Section::Offsets || group.section == Section::Keys;
	std::vector<Platform> lacking_linux;
	for (const Platform platform : kLinuxPlatforms) {
		// A value that is no number (a key's text) is no recipe's.
		if (platforms.count(platform) != 0 && file_value(group, platform) && lacks_recipe(recipes, group, platform)) {
			lacking_linux.push_back(platform);
		}
	}
	std::vector<Platform> lacking_windows;
	for (const Platform platform : kWindowsPlatforms) {
		if (platforms.count(platform) != 0 && group.section != Section::Keys &&
		    lacks_recipe(recipes, group, platform)) {
			lacking_windows.push_back(platform);
		}
	}
	// A recipe found for Windows holds on its Linux reference as well; one
	// found for Linux serves Windows when its index translates.
	if (is_value) {
		for (const Platform platform : lacking_windows) {
			if ((proposal.vtable = windows_vtable_recipe_of(group, platform, binaries))) {
				break;
			}
		}
		for (const Platform platform : lacking_linux) {
			if (proposal.vtable) {
				break;
			}
			proposal.vtable = linux_vtable_recipe_of(group, platform, binaries, reader);
		}
	}
	if (proposal.vtable) {
		proposal.library = library_key(proposal.vtable->library);
		const std::set<Platform> computed = computed_linux_platforms(vtable_step(*proposal.vtable), group, reader);
		const std::set<Platform> in_file = file_linux_platforms(group);
		for (const Platform platform : lacking_linux) {
			if (computed.count(platform) != 0) {
				proposal.provable.insert(platform);
			}
		}
		// The table's own keys apply to Linux: it serves Windows only when it
		// gives some of the file's Linux values, and then a platform only with
		// the index the Windows rules give there (for a bare method, the one
		// every class that has it at that Linux index agrees on).
		for (const Platform platform : lacking_windows) {
			const auto rule = windows_vtable_recipe_of(group, platform, binaries);
			const auto index = windows_index_of(*proposal.vtable, platform, binaries);
			if ((!computed.empty() || in_file.empty()) && rule && index &&
			    windows_index_of(*rule, platform, binaries) == index) {
				proposal.provable.insert(platform);
			}
		}
		proposal.linux_tables = computed == in_file ? std::set<Platform>{} : computed;
	} else if (is_value) {
		const MemberWants wants = member_wants(group, recipes, platforms);
		proposal.members = member_recipes_of(group, wants.readings, wants.read_already, names, reader);
		for (MemberRecipe &member : proposal.members) {
			for (const auto &[platform, pattern] : member.patterns) {
				proposal.provable.insert(platform);
			}
			member.linux_tables = member_linux_tables(member, group);
		}
		if (!proposal.members.empty()) {
			proposal.kind = Proposal::Kind::Member;
			proposal.library = library_key(proposal.members.front().library);
		}
	}
	for (const Platform platform : lacking_linux) {
		if (proposal.provable.count(platform) == 0) {
			proposal.unprovable[platform] = is_value ? kLinuxValueWhy : kLinuxPlaceWhy;
		}
	}
	for (const Platform platform : lacking_windows) {
		if (proposal.provable.count(platform) == 0) {
			proposal.unprovable[platform] = is_value ? kWindowsValueWhy : kWindowsPlaceWhy;
		}
	}
	return proposal;
}

// "<a> and <b>: no recipe. <why>" lines, one per reason, the platforms with
// the same reason in one line.
std::string unprovable_lines(const Proposal &proposal) {
	std::vector<std::pair<std::string, std::string>> by_why; // why, platforms
	for (const auto &[platform, why] : proposal.unprovable) {
		const auto same = std::find_if(by_why.begin(), by_why.end(), [&](const auto &each) { return each.first == why; });
		if (same == by_why.end()) {
			by_why.emplace_back(why, platform_key(platform));
		} else {
			same->second += std::string(" and ") + platform_key(platform);
		}
	}
	std::string lines;
	for (const auto &[why, platforms] : by_why) {
		lines += "# " + proposal.title + ", " + platforms + ": no recipe. " + why + "\n";
	}
	return lines;
}

std::string quoted(const std::string &text) {
	return "\"" + text + "\"";
}

// The comment that says to add the tables that follow to the recipe the
// name has already.
std::string has_recipe_lines(const Proposal &proposal, std::size_t tables) {
	return "# " + proposal.title + ": its name has a recipe already. Add " +
	       (tables == 1 ? "this as another table" : "these as more tables") + " of it\n" +
	       "# (write every table of the name as [[" + quoted(proposal.name) + "]]):\n";
}

// The name line of a new table.
std::string table_name_line(const Proposal &proposal) {
	const bool in_array = proposal.name_has_recipe || proposal.shares_name;
	return (in_array ? "[[" + quoted(proposal.name) + "]]" : "[" + quoted(proposal.name) + "]") + "\n";
}

// The head of the new table: a comment and the table's name.
std::string table_head(const Proposal &proposal, const std::string &what) {
	if (proposal.name_has_recipe) {
		return has_recipe_lines(proposal, 1) + table_name_line(proposal);
	}
	return "# " + what + ".\n" + table_name_line(proposal);
}

// "<platform> = " with the key padded like the table's other keys.
std::string platform_key_column(Platform platform) {
	std::string key = platform_key(platform);
	key.resize(9, ' ');
	return key + " = ";
}

// A table per provable Windows platform, which names its library when it
// differs from the recipe's.
std::string windows_tables(const Proposal &proposal) {
	std::string tables;
	for (const Platform platform : proposal.provable) {
		if (!is_windows(platform)) {
			continue;
		}
		const auto library = proposal.libraries.find(platform);
		const bool names_library = library != proposal.libraries.end() && library->second != proposal.library;
		tables += platform_key_column(platform);
		tables += names_library ? "{ library = " + quoted(library->second) + " }\n" : std::string("{}\n");
	}
	return tables;
}

std::string games_line(const Proposal &proposal) {
	return proposal.games ? "games     = [" + quoted(*proposal.games) + "]\n" : std::string();
}

std::string signature_text(const Proposal &proposal) {
	const std::string text = unprovable_lines(proposal);
	if (proposal.provable.empty()) {
		return text + "\n";
	}
	return text + table_head(proposal, "The signature of the entry's Linux symbol's counterpart") +
	       games_line(proposal) + "library   = " + quoted(proposal.library) + "\n" +
	       windows_tables(proposal) + "\n";
}

std::string vtable_index_text(const Proposal &proposal) {
	if (proposal.provable.empty()) {
		return unprovable_lines(proposal) + "\n";
	}
	const VtableRecipe &recipe = *proposal.vtable;
	const std::string vtable_of =
	    recipe.part ? recipe.class_name + "'s " + readable_class(*recipe.part) + " part" : recipe.class_name;
	std::string text = table_head(proposal, "The index of " + demangled(recipe.method) + " in the vtable of " +
	                                            vtable_of) +
	                   games_line(proposal) + "library   = " + quoted(proposal.library) + "\n" +
	                   "vtable    = " + quoted(recipe.class_name) + "\n" +
	                   (recipe.part ? "part      = " + quoted(*recipe.part) + "\n" : std::string()) +
	                   "method    = " + quoted(recipe.method) + "\n";
	for (const Platform platform : proposal.linux_tables) {
		text += platform_key_column(platform) + "{}\n";
	}
	text += windows_tables(proposal);
	for (const auto &[platform, why] : proposal.unprovable) {
		text += "# " + proposal.title + ", " + platform_key(platform) + ": no vtable index the tool can prove.\n";
	}
	return text + "\n";
}

std::string literal(const std::string &pattern) {
	return "'" + pattern + "'";
}

// The table of one member recipe, without the empty line after it.
std::string member_table(const Proposal &proposal, const MemberRecipe &recipe) {
	const std::string what =
	    demangled(recipe.function) + (recipe.is_setter ? " stores its argument into it" : " returns it");
	std::string text = "# " + what + ".\n" + table_name_line(proposal) + games_line(proposal) + "library   = " +
	                   quoted(library_key(recipe.library)) + "\n" + "function  = " + quoted(recipe.function) + "\n";
	if (recipe.linux_tables.empty()) {
		return text + "pattern   = " + literal(recipe.patterns.begin()->second) + "\n";
	}
	for (const auto &[platform, pattern] : recipe.patterns) {
		text += platform_key_column(platform) + "{ pattern = " + literal(pattern) + " }\n";
	}
	return text;
}

// The tables of a member's recipes, each with the accessor it reads, after
// the comment that says to add them to the name's recipe, if it has one.
std::string member_text(const Proposal &proposal) {
	std::string text = unprovable_lines(proposal);
	if (proposal.name_has_recipe) {
		text += has_recipe_lines(proposal, proposal.members.size());
	}
	for (const MemberRecipe &recipe : proposal.members) {
		text += member_table(proposal, recipe) + "\n";
	}
	return text;
}

} // namespace

std::set<Platform> platforms_with_binaries(ServerBinaries &binaries) {
	std::set<Platform> platforms;
	const auto add_when_present = [&](Platform platform) {
		if (binaries.find(Library::Server, platform) != nullptr || binaries.find(Library::Engine, platform) != nullptr) {
			platforms.insert(platform);
		}
	};
	std::for_each(std::begin(kLinuxPlatforms), std::end(kLinuxPlatforms), add_when_present);
	std::for_each(std::begin(kWindowsPlatforms), std::end(kWindowsPlatforms), add_when_present);
	return platforms;
}

std::vector<Proposal> propose_recipes(const GamedataFile &gamedata, const std::vector<Recipe> &recipes,
                                      ServerBinaries &binaries, const std::set<Platform> &platforms) {
	std::vector<Proposal> proposals;
	const auto add = [&](Proposal proposal, bool name_is_read_elsewhere) {
		if (proposal.provable.empty() && proposal.unprovable.empty()) {
			return;
		}
		proposal.name_has_recipe = has_recipe_of_any_kind(recipes, proposal.name, proposal.game);
		proposal.games =
		    games_of_new_recipe(recipes, proposal.game, proposal.name_has_recipe, name_is_read_elsewhere);
		proposals.push_back(std::move(proposal));
	};
	// A Windows signature counts in the one entry the server reads last.
	for (const SignatureEntry &entry : tf2_signature_entries(gamedata)) {
		add(propose_signature(entry, recipes, binaries, platforms), false);
	}
	ElfStepReader reader([&](Library library, Platform platform) { return binaries.elf(library, platform); });
	FunctionNames names(binaries);
	for (const ValueGroup &group : tf2_value_groups(gamedata)) {
		// Only an entry with a value for some platform has values a recipe
		// writes: not one value for every platform, nor a send property
		// ("class" and "prop").
		const bool has_platform_values =
		    std::any_of(group.by_platform.begin(), group.by_platform.end(),
		                [](const auto &value) { return parse_platform(value.first).has_value(); });
		if (has_platform_values) {
			add(propose_value(group, recipes, binaries, platforms, reader, names), is_read_elsewhere(gamedata, group));
		}
	}
	std::map<std::string, unsigned> tables_per_name;
	for (const Proposal &proposal : proposals) {
		tables_per_name[proposal.name] += static_cast<unsigned>(table_count(proposal));
	}
	for (Proposal &proposal : proposals) {
		proposal.shares_name = tables_per_name[proposal.name] > 1;
	}
	return proposals;
}

std::size_t table_count(const Proposal &proposal) {
	if (proposal.provable.empty()) {
		return 0;
	}
	return proposal.kind == Proposal::Kind::Member ? proposal.members.size() : 1;
}

std::string proposal_text(const Proposal &proposal) {
	switch (proposal.kind) {
	case Proposal::Kind::Signature:
		return signature_text(proposal);
	case Proposal::Kind::VtableIndex:
		return vtable_index_text(proposal);
	case Proposal::Kind::Member:
		return member_text(proposal);
	}
	return {};
}

} // namespace gamedata_recipes
