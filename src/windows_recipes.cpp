// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/windows_recipes.hpp"

#include <algorithm>
#include <cstring>
#include <set>

namespace gamedata_recipes {

namespace {

// The addresses at which the text stands in the binary's data as a whole
// string, ended by a zero byte.
std::vector<std::uint64_t> addresses_of_text(const Binary &binary, const std::string &text) {
	std::vector<std::uint64_t> addresses;
	for (const auto &range : binary.ranges()) {
		if (range.executable || range.size <= text.size()) {
			continue;
		}
		const std::uint8_t *end = range.data + range.size - text.size();
		for (const std::uint8_t *at = range.data; at < end; ++at) {
			at = static_cast<const std::uint8_t *>(std::memchr(at, text[0], static_cast<std::size_t>(end - at)));
			if (at == nullptr) {
				break;
			}
			if (std::memcmp(at, text.data(), text.size()) == 0 && at[text.size()] == 0) {
				addresses.push_back(range.address + static_cast<std::uint64_t>(at - range.data));
			}
		}
	}
	return addresses;
}

const Function &function_with_text(const WindowsPair &pair, const std::string &text) {
	const Program &program = pair.windows.program;
	std::set<const Function *> users;
	for (const std::uint64_t address : addresses_of_text(pair.windows.binary, text)) {
		for (const Reference *reference : program.references_to(address)) {
			users.insert(&program.function_of(*reference));
		}
	}
	if (users.size() != 1) {
		throw RecipeError(std::to_string(users.size()) + " Windows functions refer to the text " + quoted_text(text) +
		                  ", not one");
	}
	return **users.begin();
}

const Function &counterpart_of(const WindowsPair &pair, const std::string &symbol) {
	const Function &linux_function = [&]() -> const Function & {
		try {
			return pair.linux_binary.program.function_named(symbol);
		} catch (const ProgramError &error) {
			throw RecipeError(error.what());
		}
	}();
	const auto candidates = pair.counterparts.of(linux_function);
	const Function *found =
	    !candidates.empty() ? pair.windows.program.function_at(candidates.front().address) : nullptr;
	if (found == nullptr) {
		throw RecipeError("nothing points to a Windows counterpart of " + symbol +
		                  " (it may be inlined; name the function by a \"text\" only it refers to)");
	}
	if (candidates.front().strength != Counterpart::Strength::Strong) {
		throw RecipeError("only weak evidence for the Windows counterpart of " + symbol + " (best: " +
		                  pair.windows.program.label_of(*found) + ", " + candidates.front().evidence.front() +
		                  "); name the function by a \"text\" only it refers to");
	}
	return *found;
}

} // namespace

ListingNames windows_listing_names(const WindowsPair &pair) {
	// The names outlive the pair they were made from: they hold their own
	// copy of it, which refers to the same binaries.
	const auto vtable_at = [pair](std::uint64_t address) { return pair.windows.classes.vtable_at(address); };
	ListingNames names;
	names.name = [pair, vtable_at](std::uint64_t address) -> std::string {
		if (const Vtable *vtable = vtable_at(address)) {
			return "vtable:" + vtable->class_name + (vtable->offset != 0 ? "+" + std::to_string(vtable->offset) : "");
		}
		return pair.counterparts.linux_name_of(address);
	};
	names.describe = [pair, vtable_at](std::uint64_t address) -> std::string {
		if (vtable_at(address) != nullptr) {
			return {};
		}
		const std::string name = pair.counterparts.linux_name_of(address);
		return name.empty() ? std::string() : demangled(name);
	};
	return names;
}

FunctionListing windows_pattern_listing(const WindowsPair &pair, const Function &function, const std::string &name) {
	std::vector<Instruction> instructions;
	std::uint64_t end = function.address;
	for (auto &listed : list_function(pair.windows.program, function, windows_listing_names(pair))) {
		// Bytes between instructions that are none themselves (padding, a
		// jump table) stand in the listing as one line, so that positions
		// keep counting from the function's start.
		if (listed.address != end) {
			instructions.push_back({end - function.address, static_cast<unsigned>(listed.address - end),
			                        kNoInstructionsLine, {}});
			end = listed.address;
		}
		end += listed.bytes.size();
		instructions.push_back({listed.address - function.address, static_cast<unsigned>(listed.bytes.size()),
		                        std::move(listed.text), std::move(listed.numbers)});
	}
	return FunctionListing(name, function.address, std::move(instructions));
}

namespace {

// The function that the instruction the site's pattern marks calls or
// jumps to, in the function the site names.
const Function &called_at(const WindowsPair &pair, const CallSite &site) {
	const Function &caller = windows_function(pair, site.caller);
	const std::string label = pair.windows.program.label_of(caller);
	const FunctionListing listing = windows_pattern_listing(pair, caller, label);
	const std::string where = "\"via_pattern\" in " + label;
	const PatternMatch match = site.pattern.find_nth(listing.text(), where, site.nth);
	if (!match) {
		throw RecipeError(where + " matched without its capture group, which marks the call");
	}
	const Instruction &instruction = listing.instruction_at(match->start);
	const std::uint64_t address = caller.address + instruction.position;
	const Program &program = pair.windows.program;
	const auto [first, last] = program.references_from(caller);
	const Reference *branch = std::find_if(first, last, [&](const Reference &reference) {
		return reference.from == address &&
		       (reference.kind == Reference::Kind::Call || reference.kind == Reference::Kind::Jump);
	});
	const Function *called = branch != last ? program.function_at(branch->target) : nullptr;
	if (called == nullptr) {
		throw RecipeError(where + " marks \"" + instruction.text + "\", which calls no function directly");
	}
	return *called;
}

} // namespace

const Function &windows_function(const WindowsPair &pair, const FunctionRef &function,
                                 std::string_view entry_symbol) {
	if (const auto *site = std::get_if<std::shared_ptr<const CallSite>>(&function.by)) {
		return called_at(pair, **site);
	}
	if (const auto *text = std::get_if<FunctionRef::Text>(&function.by)) {
		return function_with_text(pair, text->text);
	}
	const std::string &named = std::get<std::string>(function.by);
	const std::string symbol = named.empty() ? std::string(entry_symbol) : named;
	if (symbol.empty()) {
		throw RecipeError("no function is named: give \"function\" (a Linux symbol) or \"text\"");
	}
	return counterpart_of(pair, symbol);
}

long windows_vtable_index(const WindowsPair &pair, const VtableStep &step) {
	const std::string class_name = class_of_symbol(step.vtable_symbol);
	const std::vector<VtablePair> pairs = pair_class_vtables(class_name, pair.linux_binary.translator,
	                                                         pair.linux_binary.classes, pair.windows.classes);
	if (pairs.empty() || pairs.front().linux_vtable.offset != 0) {
		throw RecipeError("the Linux binary has no vtable " + step.vtable_symbol);
	}
	const VtablePair &primary = pairs.front();
	const Vtable *vtable = &primary.linux_vtable;
	std::vector<std::size_t> slots;
	for (std::size_t index = 0; index < vtable->slots.size(); ++index) {
		const auto &names = vtable->slots[index].names;
		if (std::find(names.begin(), names.end(), step.method) != names.end()) {
			slots.push_back(index);
		}
	}
	if (slots.size() != 1) {
		throw RecipeError(step.method + " fills " + std::to_string(slots.size()) + " slots of " + step.vtable_symbol +
		                  ", not one");
	}
	if (!primary.accounts_for_every_slot()) {
		throw RecipeError("the translation of " + step.vtable_symbol + " gives " +
		                  std::to_string(primary.windows_order.size()) + " slots, which no Windows vtable of " +
		                  class_name + " has");
	}
	const auto index = primary.windows_index_of(slots.front());
	if (!index) {
		throw RecipeError(step.method + " has no slot in the Windows vtable of " + class_name +
		                  ": it overrides a function of a second base class and is in that base's vtable only");
	}
	return static_cast<long>(*index);
}

WindowsMemberValue windows_member_value(const WindowsPair &pair, const MemberStep &step) {
	const Function &function = windows_function(pair, step.function);
	const FunctionListing listing = windows_pattern_listing(pair, function, pair.windows.program.label_of(function));
	return {evaluate_member(step, listing), &function};
}

WindowsSignature windows_signature(const WindowsPair &pair, const FunctionRef &named,
                                   const std::string &entry_symbol) {
	const Function &function = windows_function(pair, named, entry_symbol);
	MadeSignature made = [&] {
		try {
			return make_signature(pair.windows.program, function.address);
		} catch (const SignatureError &error) {
			throw RecipeError(error.what());
		}
	}();
	if (made.match_count != 1) {
		throw RecipeError("the code of " + pair.windows.program.label_of(function) + " is in the binary " +
		                  std::to_string(made.match_count) + " times: it has no unique signature");
	}
	return {&function, std::move(made.signature)};
}

} // namespace gamedata_recipes
