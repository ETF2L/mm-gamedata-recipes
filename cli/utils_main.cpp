// Copyright 2026 ETF2L Contributors, davenonymous
//
// gamedata-utils: the workbench for writing recipes. It proposes the
// recipes a gamedata file still lacks, and looks into the binaries of a TF2
// dedicated server: Linux symbols, texts, callers and annotated listings,
// and in the Windows binaries, with the Linux binaries of the same build as
// the guide, the Windows counterpart of a Linux function, byte signatures
// and vtable indices. gamedata-check evaluates the recipes. See
// docs/gamedata-utils.md.

#include <algorithm>
#include <cstdio>
#include <exception>
#include <regex>
#include <set>
#include <string>
#include <vector>

#include "arguments.hpp"
#include "gamedata_recipes/listing.hpp"
#include "gamedata_recipes/pairing.hpp"
#include "gamedata_recipes/server_binaries.hpp"
#include "gamedata_recipes/signature.hpp"
#include "gamedata_recipes/windows_recipes.hpp"
#include "propose.hpp"

using namespace gamedata_recipes;
using namespace gamedata_cli;
using namespace gamedata_utils;

namespace {

// The platforms of the commands that compare a Windows binary with its
// Linux partner, and of those that read any binary.
const std::initializer_list<Platform> kWindows = {Platform::Windows, Platform::Windows64};
const std::initializer_list<Platform> kEveryPlatform = {Platform::Linux, Platform::Linux64, Platform::Windows,
                                                        Platform::Windows64};

Platform parse_windows_platform(const std::string &text) {
	return parse_platform_argument(text, kWindows, "Windows platform");
}

constexpr int kExitOk = 0;
constexpr int kExitUnsure = 1;
constexpr int kExitFailed = 2;

// The most candidates find prints, and matches strings and scan print.
constexpr std::size_t kMaxCandidates = 5;
constexpr std::size_t kMaxMatches = 40;

std::string size_of(const Function &function) {
	return std::to_string(function.end - function.address) + " bytes";
}

// "\x55\x8B...  (unique)" for the address, or why there is none.
std::string signature_line(const Program &program, std::uint64_t address) {
	try {
		const MadeSignature made = make_signature(program, address);
		if (made.match_count == 1) {
			return made.signature.text() + "  (unique)";
		}
		return "none: the code of this function is in the binary " + std::to_string(made.match_count) +
		       (made.match_count >= 16 ? " or more" : "") + " times";
	} catch (const SignatureError &error) {
		return std::string("none: ") + error.what();
	}
}

int find(ServerBinaries &binaries, const std::string &library_text, const std::string &platform_text,
         const std::string &symbol) {
	const Library library = parse_library_argument(library_text);
	const Platform windows_platform = parse_windows_platform(platform_text);
	const AnalyzedBinary &linux_side = require_analyzed(binaries, library, linux_partner(windows_platform));
	const AnalyzedBinary &windows = require_analyzed(binaries, library, windows_platform);
	const Function &function = *parse_function_argument(linux_side, symbol).function;
	const Counterparts &counterparts = binaries.pair(library, windows_platform)->counterparts;

	std::printf("linux      %s\n", function.name.c_str());
	std::printf("           %s\n", demangled(function.name).c_str());
	std::printf("           at %s, %s\n", hex(function.address).c_str(), size_of(function).c_str());
	const auto names = linux_side.binary.names_at(function.address);
	std::set<std::string> signatures;
	for (const auto &name : names) {
		signatures.insert(method_signature(name));
	}
	if (signatures.size() > 1) {
		std::printf("           shares its code with %zu other functions (the linker folded them into one):\n"
		            "           what is found for one is found for all of them\n",
		            signatures.size() - 1);
	}
	for (const auto &text : counterparts.texts_of_linux(function)) {
		std::printf("           text %s\n", quoted_text(text, 70).c_str());
	}

	const std::vector<Counterpart> candidates = counterparts.of(function);
	for (std::size_t i = 0; i < candidates.size() && i < kMaxCandidates; ++i) {
		const Counterpart &candidate = candidates[i];
		const Function *found = windows.program.function_at(candidate.address);
		if (found == nullptr) {
			continue;
		}
		std::printf("candidate  %s  %s\n", windows.program.label_of(*found).c_str(),
		            candidate.strength == Counterpart::Strength::Strong ? "strong" : "weak");
		std::printf("           at %s, %s\n", hex(found->address).c_str(), size_of(*found).c_str());
		for (const auto &line : candidate.evidence) {
			std::printf("           - %s\n", line.c_str());
		}
		std::printf("           signature  %s\n", signature_line(windows.program, found->address).c_str());
	}
	if (candidates.size() > kMaxCandidates) {
		std::printf("           (%zu more candidates with less evidence)\n", candidates.size() - kMaxCandidates);
	}
	if (candidates.empty()) {
		std::printf("result     none: nothing points to a Windows function\n");
		return kExitUnsure;
	}
	const Function *best = windows.program.function_at(candidates.front().address);
	if (candidates.front().strength == Counterpart::Strength::Strong && best != nullptr) {
		std::printf("result     strong: %s is the Windows function\n", windows.program.label_of(*best).c_str());
		return kExitOk;
	}
	std::printf("result     weak: compare the candidates with the Linux function before you take one\n");
	return kExitUnsure;
}

int signature(ServerBinaries &binaries, const std::string &library_text, const std::string &platform_text,
              const std::string &where) {
	const Library library = parse_library_argument(library_text);
	const AnalyzedBinary &loaded = require_analyzed(binaries, library, parse_windows_platform(platform_text));
	const NamedFunction named = parse_function_argument(loaded, where);
	const MadeSignature made = make_signature(loaded.program, named.address);
	std::printf("function   %s at %s, %s\n", loaded.program.label_of(*named.function).c_str(),
	            hex(named.function->address).c_str(), size_of(*named.function).c_str());
	if (named.address != named.function->address) {
		std::printf("address    %s, %s bytes into the function: a signature for an address inside a function\n",
		            hex(named.address).c_str(), hex(named.address - named.function->address).c_str());
	}
	std::printf("signature  %s\n", made.signature.text().c_str());
	std::printf("length     %zu bytes, %zu of them fixed\n", made.signature.bytes.size(), made.signature.fixed_count());
	if (made.match_count == 1) {
		std::printf("result     unique: it matches only here\n");
		return kExitOk;
	}
	std::printf("result     not unique: the code from here to the end of the function is in the binary %zu%s times\n",
	            made.match_count, made.match_count >= 16 ? " or more" : "");
	return kExitUnsure;
}

int scan(ServerBinaries &binaries, const std::string &library_text, const std::string &platform_text,
         const std::string &text) {
	const Library library = parse_library_argument(library_text);
	const AnalyzedBinary &loaded = require_analyzed(binaries, library, parse_windows_platform(platform_text));
	const Signature parsed = parse_signature(text);
	const auto matches = find_signature(loaded.binary, parsed, kMaxMatches + 1);
	std::printf("signature  %zu bytes, %zu of them fixed\n", parsed.bytes.size(), parsed.fixed_count());
	for (std::size_t i = 0; i < matches.size() && i < kMaxMatches; ++i) {
		const Function *function = loaded.program.function_containing(matches[i]);
		std::string where = "outside any function";
		if (function != nullptr) {
			where = function->address == matches[i]
			            ? "the start of " + loaded.program.label_of(*function)
			            : hex(matches[i] - function->address) + " bytes into " + loaded.program.label_of(*function);
		}
		std::printf("match      %s  %s%s\n", hex(matches[i]).c_str(), where.c_str(),
		            covers_relocation(loaded.binary, parsed, matches[i])
		                ? "  (BROKEN: fixed bytes on an address Windows relocates)"
		                : "");
	}
	if (matches.size() == 1) {
		std::printf("result     unique\n");
		return covers_relocation(loaded.binary, parsed, matches.front()) ? kExitUnsure : kExitOk;
	}
	std::printf("result     %s\n", matches.empty() ? "no match"
	                                               : matches.size() > kMaxMatches ? "more than 40 matches"
	                                                                               : "not unique");
	return kExitUnsure;
}

std::string bytes_text(const std::vector<std::uint8_t> &bytes) {
	std::string text;
	char byte_text[4];
	for (const std::uint8_t byte : bytes) {
		std::snprintf(byte_text, sizeof(byte_text), "%02X", byte);
		text += (text.empty() ? "" : " ") + std::string(byte_text);
	}
	return text;
}

// Prints the instructions whose offsets lie in [first, last].
void print_listing(const AnalyzedBinary &loaded, const Function &function, const ListingNames &names, std::uint64_t first,
                   std::uint64_t last) {
	for (const auto &instruction : list_function(loaded.program, function, names)) {
		const std::uint64_t offset = instruction.address - function.address;
		if (offset < first || offset > last) {
			continue;
		}
		std::printf("%8llx  +%-5llx %-23s  %s%s%s\n", static_cast<unsigned long long>(instruction.address),
		            static_cast<unsigned long long>(offset), bytes_text(instruction.bytes).c_str(),
		            instruction.text.c_str(), instruction.note.empty() ? "" : "  ; ", instruction.note.c_str());
	}
}

int disassemble(ServerBinaries &binaries, const std::vector<std::string> &args) {
	const Library library = parse_library_argument(args[1]);
	const Platform platform = parse_platform_argument(args[2], kEveryPlatform);
	const AnalyzedBinary &loaded = require_analyzed(binaries, library, platform);
	const Function &function = *parse_function_argument(loaded, args[3]).function;
	const std::uint64_t first = args.size() > 4 ? std::stoull(args[4], nullptr, 16) : 0;
	const std::uint64_t last = args.size() > 5 ? std::stoull(args[5], nullptr, 16) : ~std::uint64_t{0};

	// A Windows listing shows the names recipes match on.
	ListingNames names;
	if (const auto pair = is_windows(platform) ? binaries.pair(library, platform) : std::nullopt) {
		names = windows_listing_names(*pair);
	}
	const AddressDescriber &describe = names.describe;

	std::printf("; %s at %s, %s\n", loaded.program.label_of(function).c_str(), hex(function.address).c_str(),
	            size_of(function).c_str());
	if (!function.name.empty()) {
		std::printf("; %s\n", demangled(function.name).c_str());
	} else if (const std::string name = describe(function.address); !name.empty()) {
		std::printf("; is %s\n", name.c_str());
	}
	std::printf("; address  +offset  bytes  instruction  ; what it refers to\n");
	print_listing(loaded, function, names, first, last);
	// The part of a Linux function that GCC moved away, error paths mostly.
	if (!function.name.empty()) {
		const auto colds = loaded.program.functions_named(function.name + ".cold");
		const Function *cold = colds.size() == 1 ? colds.front() : nullptr;
		if (cold != nullptr && args.size() <= 4) {
			std::printf("; %s: the part of the function the compiler moved away; its offsets count from its own start\n",
			            cold->name.c_str());
			print_listing(loaded, *cold, names, 0, ~std::uint64_t{0});
		}
	}
	return kExitOk;
}

// The base whose part a Linux vtable of a second base belongs to, as a
// recipe's "part" names it; empty for the primary vtable, for a Windows
// binary, and when no base names the part alone.
std::string part_of(const Binary &binary, const Vtable &vtable) {
	const auto typeinfo = typeinfo_symbol_of(vtable.class_name);
	if (vtable.offset == 0 || binary.elf() == nullptr || !typeinfo) {
		return {};
	}
	const BasePart *part = part_at(base_parts(*binary.elf(), *typeinfo), vtable.offset);
	return part != nullptr ? part->class_name : std::string();
}

int vtable(ServerBinaries &binaries, const std::vector<std::string> &args) {
	const Library library = parse_library_argument(args[1]);
	const Platform windows_platform = parse_windows_platform(args[2]);
	const std::string &class_name = args[3];
	const std::regex filter(args.size() > 4 ? args[4] : "", std::regex::icase);
	const AnalyzedBinary &linux_side = require_analyzed(binaries, library, linux_partner(windows_platform));
	const AnalyzedBinary &windows = require_analyzed(binaries, library, windows_platform);
	VtableTranslator &translator = linux_side.translator;
	const std::vector<VtablePair> pairs =
	    pair_class_vtables(class_name, translator, linux_side.classes, windows.classes);
	if (pairs.empty()) {
		throw UsageError("the Linux binary has no vtable of a class \"" + class_name +
		                 "\" (look for its _ZTV symbol: nm -C <binary> | grep 'vtable for')");
	}
	if (windows.classes.of_class(class_name).empty()) {
		std::printf("windows    the Windows binary has no vtable of %s: the class may have another name there or be "
		            "compiled away\n",
		            class_name.c_str());
	}
	// Reliable when every vtable shown accounts for every slot of its
	// Windows vtable, as gamedata-check requires of the indices it takes.
	bool is_reliable = true;
	for (const VtablePair &pair : pairs) {
		const Vtable &linux_vtable = pair.linux_vtable;
		const Vtable *windows_vtable = pair.windows_vtable;
		const std::vector<std::string> symbols = translator.slot_symbols(linux_vtable);
		// With a filter, a vtable none of whose rows match is left out.
		std::vector<std::string> rows(linux_vtable.slots.size());
		bool any_row = false;
		for (std::size_t index = 0; index < linux_vtable.slots.size(); ++index) {
			const bool is_empty = linux_vtable.slots[index].function == 0 && linux_vtable.slots[index].names.empty();
			const std::string name = !symbols[index].empty() ? demangled(symbols[index])
			                         : is_empty              ? "(destructor)"
			                                                 : "(no class names this slot)";
			const std::string row = name + "  [" + symbols[index] + "]";
			if (std::regex_search(row, filter)) {
				rows[index] = row;
				any_row = true;
			}
		}
		if (!any_row) {
			continue;
		}
		is_reliable = is_reliable && pair.accounts_for_every_slot();
		const std::string part = part_of(linux_side.binary, linux_vtable);
		std::printf("vtable     %s, %s (Linux at +%llu%s)\n", class_name.c_str(),
		            linux_vtable.offset == 0 ? "primary"
		            : part.empty()           ? "of a second or later base class"
		                                     : (part + " part").c_str(),
		            static_cast<unsigned long long>(linux_vtable.offset),
		            windows_vtable != nullptr
		                ? (", Windows at +" + std::to_string(windows_vtable->offset)).c_str()
		                : ", no Windows vtable");
		if (windows_vtable != nullptr) {
			std::printf("slots      Linux %zu, Windows %zu\n", linux_vtable.slots.size(), windows_vtable->slots.size());
			std::printf("translation  %s\n",
			            pair.accounts_for_every_slot()
			                ? "reliable: it accounts for every Windows slot"
			                : ("NOT reliable: it gives " + std::to_string(pair.windows_order.size()) +
			                   " Windows slots, the Windows vtable has " +
			                   std::to_string(windows_vtable->slots.size()) +
			                   ": check each index you take against the Windows function")
			                      .c_str());
		}
		std::vector<std::string> windows_index(linux_vtable.slots.size(), "-");
		std::vector<std::string> windows_function(linux_vtable.slots.size(), "-");
		for (std::size_t index = 0; index < pair.windows_order.size(); ++index) {
			const std::size_t linux_index = pair.windows_order[index];
			windows_index[linux_index] = std::to_string(index);
			if (windows_vtable != nullptr && index < windows_vtable->slots.size()) {
				const Function *function = windows.program.function_at(windows_vtable->slots[index].function);
				windows_function[linux_index] =
				    function != nullptr ? windows.program.label_of(*function) : hex(windows_vtable->slots[index].function);
			}
		}
		std::printf("linux  windows  windows function  linux function\n");
		for (std::size_t index = 0; index < linux_vtable.slots.size(); ++index) {
			if (rows[index].empty()) {
				continue;
			}
			std::printf("%-5zu  %-7s  %-16s  %s%s\n", index, windows_index[index].c_str(),
			            windows_function[index].c_str(), rows[index].c_str(),
			            windows_index[index] == "-" ? "  (no slot in this Windows vtable)" : "");
		}
	}
	return is_reliable ? kExitOk : kExitUnsure;
}

int strings(ServerBinaries &binaries, const std::vector<std::string> &args) {
	const Library library = parse_library_argument(args[1]);
	const Platform platform = parse_platform_argument(args[2], kEveryPlatform);
	const AnalyzedBinary &loaded = require_analyzed(binaries, library, platform);
	const std::regex pattern(args[3]);
	constexpr std::size_t kMinLength = 4;
	std::size_t found = 0;
	bool is_cut_short = false;
	loaded.binary.for_each_text(kMinLength, [&](std::uint64_t address, const std::string &text) {
		if (!std::regex_search(text, pattern)) {
			return true;
		}
		if (++found > kMaxMatches) {
			is_cut_short = true;
			return false;
		}
		std::printf("text       %s  at %s\n", quoted_text(text, 100).c_str(), hex(address).c_str());
		const auto users = loaded.program.references_to(address);
		for (const Reference *reference : users) {
			const Function &function = loaded.program.function_of(*reference);
			std::printf("           used by %s at %s (+%s)\n", loaded.program.label_of(function).c_str(),
			            hex(reference->from).c_str(), hex(reference->from - function.address).c_str() + 2);
		}
		if (users.empty()) {
			std::printf("           used by no function directly\n");
		}
		return true;
	});
	if (is_cut_short) {
		std::printf("...        more than %zu texts match: narrow the pattern\n", kMaxMatches);
		return kExitOk;
	}
	if (found == 0) {
		std::printf("result     no text matches\n");
		return kExitUnsure;
	}
	return kExitOk;
}

int xrefs(ServerBinaries &binaries, const std::vector<std::string> &args) {
	const Library library = parse_library_argument(args[1]);
	const Platform platform = parse_platform_argument(args[2], kEveryPlatform);
	const AnalyzedBinary &loaded = require_analyzed(binaries, library, platform);
	const auto pair = is_windows(platform) ? binaries.pair(library, platform) : std::nullopt;
	const Counterparts *counterparts = pair ? &pair->counterparts : nullptr;
	// A function, or a variable: a Linux symbol that is none, or an address
	// outside the code.
	std::uint64_t target = 0;
	const Function *target_function = nullptr;
	const std::vector<Symbol> named = loaded.binary.symbols_named(args[3]);
	if (named.size() == 1 && !named.front().is_function) {
		target = named.front().address;
		std::printf("target     %s at %s (a variable)\n", args[3].c_str(), hex(target).c_str());
	} else {
		try {
			target_function = parse_function_argument(loaded, args[3]).function;
			target = target_function->address;
			std::printf("target     %s at %s\n", loaded.program.label_of(*target_function).c_str(), hex(target).c_str());
		} catch (const UsageError &) {
			const bool is_address = args[3].find_first_not_of("0123456789abcdefABCDEFx") == std::string::npos;
			if (!is_address) {
				throw;
			}
			target = std::stoull(args[3], nullptr, 16);
			std::printf("target     %s (no function: a variable or other data)\n", hex(target).c_str());
		}
	}
	const auto references = loaded.program.references_to(target);
	for (const Reference *reference : references) {
		const Function &from = loaded.program.function_of(*reference);
		const char *kind = reference->kind == Reference::Kind::Call   ? "called by"
		                   : reference->kind == Reference::Kind::Jump ? "jumped to by"
		                   : target_function != nullptr               ? "address taken by"
		                                                              : "used by";
		std::string name = loaded.program.label_of(from);
		if (counterparts != nullptr) {
			const std::string linux_name = counterparts->linux_name_of(from.address);
			name += linux_name.empty() ? "" : " (" + demangled(linux_name) + ")";
		} else {
			name = demangled(name) + " [" + name + "]";
		}
		std::printf("%-16s %s at %s (+%s)\n", kind, name.c_str(), hex(reference->from).c_str(),
		            hex(reference->from - from.address).c_str() + 2);
	}
	// Pointers to the function in data: vtables.
	for (const Vtable &vtable : loaded.classes.vtables()) {
		for (std::size_t index = 0; index < vtable.slots.size(); ++index) {
			if (target_function != nullptr && vtable.slots[index].function == target) {
				const std::string part = part_of(loaded.binary, vtable);
				const std::string where = vtable.offset == 0 ? ""
				                          : part.empty()     ? " at +" + std::to_string(vtable.offset)
				                                             : ", " + part + " part";
				std::printf("in vtable        %s%s, index %zu\n", vtable.class_name.c_str(), where.c_str(), index);
			}
		}
	}
	if (references.empty()) {
		std::printf("result     no instruction refers to it directly\n");
	}
	return kExitOk;
}

// The function symbols of a Linux binary whose name, mangled or as people
// write it, the pattern matches.
int symbols(ServerBinaries &binaries, const std::vector<std::string> &args) {
	const Library library = parse_library_argument(args[1]);
	const auto platform = parse_platform(args[2]);
	if (!platform || is_windows(*platform)) {
		throw UsageError("symbols are in the Linux binaries only (platform linux or linux64)");
	}
	const AnalyzedBinary &loaded = require_analyzed(binaries, library, *platform);
	const std::regex pattern(args[3]);
	std::size_t found = 0;
	for (const Function &function : loaded.program.functions()) {
		for (const std::string &name : loaded.binary.names_at(function.address)) {
			const std::string readable = demangled(name);
			if (!std::regex_search(readable, pattern) && !std::regex_search(name, pattern)) {
				continue;
			}
			if (++found > kMaxMatches) {
				std::printf("...        more than %zu symbols match: narrow the pattern\n", kMaxMatches);
				return kExitOk;
			}
			std::printf("symbol     %s\n           %s, %s\n", name.c_str(), readable.c_str(), size_of(function).c_str());
		}
	}
	if (found == 0) {
		std::printf("result     no function symbol matches\n");
		return kExitUnsure;
	}
	return kExitOk;
}

const char *const kUsage =
    "usage: gamedata-utils propose <server-dir> <path/name.txt>\n"
    "       gamedata-utils find <server-dir> <library> <windows|windows64> <linux-symbol>\n"
    "       gamedata-utils vtable <server-dir> <library> <windows|windows64> <class> [<regex>]\n"
    "       gamedata-utils disassemble <server-dir> <library> <platform> <function> [<first-offset> [<last-offset>]]\n"
    "       gamedata-utils signature <server-dir> <library> <windows|windows64> <address>\n"
    "       gamedata-utils scan <server-dir> <library> <windows|windows64> <signature>\n"
    "       gamedata-utils symbols <server-dir> <library> <linux|linux64> <regex>\n"
    "       gamedata-utils strings <server-dir> <library> <platform> <regex>\n"
    "       gamedata-utils xrefs <server-dir> <library> <platform> <function>\n"
    "\n"
    "<library>: engine or server. <platform>: linux, linux64, windows or windows64.\n"
    "<function>: a mangled symbol (Linux); an address like sub_10398640 or a signature (Windows).\n";

} // namespace

int main(int argc, char **argv) {
	const std::vector<std::string> args(argv + 1, argv + argc);
	const auto is = [&](const char *command, std::size_t min_count, std::size_t max_count) {
		return !args.empty() && args[0] == command && args.size() - 1 >= min_count && args.size() - 1 <= max_count;
	};
	try {
		if (args.size() < 2) {
			std::fputs(kUsage, stderr);
			return kExitFailed;
		}
		ServerBinaries binaries(server_folder(args[1]));
		const std::vector<std::string> rest(args.begin() + 1, args.end());
		if (is("propose", 2, 2)) {
			return propose(binaries, args[1], args[2]);
		}
		if (is("find", 4, 4)) {
			return find(binaries, args[2], args[3], args[4]);
		}
		if (is("vtable", 4, 5)) {
			return vtable(binaries, rest);
		}
		if (is("disassemble", 4, 6)) {
			return disassemble(binaries, rest);
		}
		if (is("signature", 4, 4)) {
			return signature(binaries, args[2], args[3], args[4]);
		}
		if (is("scan", 4, 4)) {
			return scan(binaries, args[2], args[3], args[4]);
		}
		if (is("symbols", 4, 4)) {
			return symbols(binaries, rest);
		}
		if (is("strings", 4, 4)) {
			return strings(binaries, rest);
		}
		if (is("xrefs", 4, 4)) {
			return xrefs(binaries, rest);
		}
		std::fputs(kUsage, stderr);
		return kExitFailed;
	} catch (const std::exception &error) {
		std::fprintf(stderr, "gamedata-utils: %s\n", error.what());
		return kExitFailed;
	}
}
