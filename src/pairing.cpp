// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/pairing.hpp"

#include <algorithm>
#include <set>

namespace gamedata_recipes {

std::string thunk_target(const std::string &symbol) {
	if (symbol.rfind("_ZThn", 0) != 0) {
		return symbol;
	}
	const std::size_t underscore = symbol.find('_', 5);
	return underscore == std::string::npos ? symbol : "_Z" + symbol.substr(underscore + 1);
}

bool names_method(const std::vector<std::string> &names, const std::string &method) {
	return std::any_of(names.begin(), names.end(), [&](const std::string &name) { return thunk_target(name) == method; });
}

namespace {

// Where the parameters start in a demangled function: the first "(" outside
// template arguments that does not belong to "operator()".
std::size_t parameters_start(const std::string &text) {
	int depth = 0;
	for (std::size_t i = 0; i < text.size(); ++i) {
		const char c = text[i];
		if (c == '<') {
			++depth;
		} else if (c == '>') {
			--depth;
		} else if (c == '(' && depth == 0) {
			const bool is_call_operator = i >= 8 && text.compare(i - 8, 8, "operator") == 0;
			if (!is_call_operator) {
				return i;
			}
		}
	}
	return text.size();
}

// Where the function's own name starts: after the last "::" outside
// template arguments, before the parameters.
std::size_t name_start(const std::string &text, std::size_t parameters) {
	int depth = 0;
	for (std::size_t i = parameters; i-- > 1;) {
		const char c = text[i];
		if (c == '>') {
			++depth;
		} else if (c == '<') {
			--depth;
		} else if (c == ':' && text[i - 1] == ':' && depth == 0) {
			return i + 1;
		}
	}
	return 0;
}

// Whether the names of the slot's function all declare one function (a
// destructor goes by two names), so that they tell which virtual function
// the slot is for.
bool names_its_function(const VtableSlot &slot) {
	if (slot.names.empty() || slot.names.front() == "__cxa_pure_virtual" ||
	    slot.names.front() == "__cxa_deleted_virtual") {
		return false;
	}
	const std::string signature = method_signature(slot.names.front());
	return std::all_of(slot.names.begin() + 1, slot.names.end(),
	                   [&](const std::string &name) { return method_signature(name) == signature; });
}

// The signatures of the functions that override one of a second or later
// base of the class: its other vtables reach them through thunks.
std::set<std::string> secondary_overrides(const Classes &classes, const std::string &class_name) {
	std::set<std::string> signatures;
	for (const Vtable *vtable : classes.of_class(class_name)) {
		if (vtable->offset == 0) {
			continue;
		}
		for (const auto &slot : vtable->slots) {
			for (const auto &name : slot.names) {
				if (name.rfind("_ZThn", 0) == 0) {
					signatures.insert(method_signature(name));
				}
			}
		}
	}
	return signatures;
}

} // namespace

std::string method_signature(const std::string &symbol) {
	const std::string text = demangled(thunk_target(symbol));
	const std::size_t parameters = parameters_start(text);
	const std::size_t name = name_start(text, parameters);
	if (name < text.size() && text[name] == '~') {
		return "~";
	}
	return text.substr(name);
}

std::string method_name(const std::string &symbol) {
	const std::string signature = method_signature(symbol);
	return signature.substr(0, parameters_start(signature));
}

std::vector<VtableTranslator::Level> VtableTranslator::chain_of(const Vtable &vtable) const {
	std::vector<Level> chain{{vtable.class_name, vtable.slots.size()}};
	// The vtable of a second or later base: which class that is and what
	// its bases added is not known, so it counts as one class's slots.
	if (vtable.offset != 0) {
		return chain;
	}
	for (std::string base = classes_.primary_base_of(vtable.class_name); !base.empty();
	     base = classes_.primary_base_of(base)) {
		const Vtable *primary = classes_.primary_of(base);
		if (primary == nullptr) {
			break;
		}
		chain.push_back({base, std::min(primary->slots.size(), chain.back().slot_count)});
	}
	return chain;
}

// Every class that derives from the one that adds a slot has the same
// virtual function there: the first of them, nearest first, whose slot
// holds a function with one name tells which.
const std::string &VtableTranslator::declared_symbol(const std::string &adding_class, std::size_t index) {
	const auto key = std::make_pair(adding_class, index);
	const auto known = declared_.find(key);
	if (known != declared_.end()) {
		return known->second;
	}
	std::string &symbol = declared_[key];
	std::vector<std::string> pending{adding_class};
	for (std::size_t next = 0; next < pending.size(); ++next) {
		const Vtable *vtable = classes_.primary_of(pending[next]);
		if (vtable != nullptr && index < vtable->slots.size() && names_its_function(vtable->slots[index])) {
			symbol = vtable->slots[index].names.front();
			break;
		}
		for (auto &derived : classes_.derived_of(pending[next])) {
			pending.push_back(std::move(derived));
		}
	}
	return symbol;
}

std::vector<std::string> VtableTranslator::slot_symbols(const Vtable &vtable) {
	const std::vector<Level> chain = chain_of(vtable);
	std::vector<std::string> symbols(vtable.slots.size());
	if (vtable.offset != 0) {
		for (std::size_t index = 0; index < vtable.slots.size(); ++index) {
			if (names_its_function(vtable.slots[index])) {
				symbols[index] = vtable.slots[index].names.front();
			}
		}
		return symbols;
	}
	std::set<std::string> taken; // the names of the functions that slots are known to hold
	std::size_t level = chain.size() - 1;
	for (std::size_t index = 0; index < vtable.slots.size(); ++index) {
		while (index >= chain[level].slot_count) {
			--level;
		}
		const VtableSlot &slot = vtable.slots[index];
		if (names_its_function(slot)) {
			symbols[index] = slot.names.front();
			taken.insert(method_name(symbols[index]));
			continue;
		}
		const std::string &declared = declared_symbol(chain[level].class_name, index);
		if (declared.empty()) {
			continue;
		}
		// The slot's own symbol for that function, when it has one.
		const std::string signature = method_signature(declared);
		const auto own = std::find_if(slot.names.begin(), slot.names.end(), [&](const std::string &name) {
			return method_signature(name) == signature;
		});
		symbols[index] = own != slot.names.end() ? *own : declared;
		taken.insert(method_name(symbols[index]));
	}
	// What is left are folded functions no class of the family overrides:
	// each slot takes a name of its function that no other slot has.
	for (std::size_t index = 0; index < vtable.slots.size(); ++index) {
		const auto &names = vtable.slots[index].names;
		if (!symbols[index].empty() || names.size() < 2) {
			continue;
		}
		const auto free_name = std::find_if(names.begin(), names.end(), [&](const std::string &name) {
			return taken.count(method_name(name)) == 0;
		});
		if (free_name != names.end()) {
			symbols[index] = *free_name;
			taken.insert(method_name(*free_name));
		}
	}
	return symbols;
}

std::vector<std::size_t> VtableTranslator::windows_order(const Vtable &vtable) {
	const std::vector<Level> chain = chain_of(vtable);
	const std::vector<std::string> symbols = slot_symbols(vtable);
	std::vector<std::size_t> order;
	for (std::size_t level = chain.size(); level-- > 0;) {
		const std::size_t low = level + 1 < chain.size() ? chain[level + 1].slot_count : 0;
		const std::size_t high = chain[level].slot_count;
		const std::set<std::string> overrides =
		    vtable.offset == 0 ? secondary_overrides(classes_, chain[level].class_name) : std::set<std::string>();
		// The slots MSVC has as well, each with its function's name, in the
		// order the class declares them.
		std::vector<std::pair<std::size_t, std::string>> declared;
		for (std::size_t i = low; i < high; ++i) {
			// GCC leaves only the destructors of an abstract class empty.
			const bool is_empty = vtable.slots[i].function == 0 && vtable.slots[i].names.empty();
			const std::string signature =
			    !symbols[i].empty() ? method_signature(symbols[i]) : is_empty ? std::string("~") : std::string();
			if (overrides.count(signature) != 0) {
				continue;
			}
			// MSVC's one destructor slot deletes the object, like the second
			// of GCC's two.
			const bool is_deleting_destructor =
			    signature == "~" && !declared.empty() && declared.back().second == "~" && declared.back().first + 1 == i;
			if (is_deleting_destructor) {
				declared.back().first = i;
				continue;
			}
			// A slot nothing names stands alone.
			declared.push_back({i, signature == "~"       ? signature
			                       : symbols[i].empty() ? "?" + std::to_string(i)
			                                            : method_name(symbols[i])});
		}
		// The overloads of a name stand where the first was declared, the
		// last declared first.
		std::map<std::string, std::vector<std::size_t>> overloads;
		for (const auto &[index, name] : declared) {
			overloads[name].push_back(index);
		}
		for (const auto &[index, name] : declared) {
			std::vector<std::size_t> &group = overloads[name];
			order.insert(order.end(), group.rbegin(), group.rend());
			group.clear();
		}
	}
	return order;
}

std::optional<std::size_t> VtablePair::windows_index_of(std::size_t linux_slot) const {
	const auto found = std::find(windows_order.begin(), windows_order.end(), linux_slot);
	if (found == windows_order.end()) {
		return std::nullopt;
	}
	return static_cast<std::size_t>(found - windows_order.begin());
}

std::vector<VtablePair> pair_class_vtables(const std::string &class_name, VtableTranslator &translator,
                                           const Classes &linux_classes, const Classes &windows_classes) {
	const std::vector<const Vtable *> windows_vtables = windows_classes.of_class(class_name);
	std::vector<std::uint64_t> windows_offsets; // ascending, each once
	for (const Vtable *vtable : windows_vtables) {
		if (windows_offsets.empty() || windows_offsets.back() != vtable->offset) {
			windows_offsets.push_back(vtable->offset);
		}
	}
	std::vector<VtablePair> pairs;
	for (const Vtable *linux_vtable : linux_classes.of_class(class_name)) {
		const std::size_t rank = pairs.size();
		VtablePair pair{*linux_vtable, nullptr, translator.windows_order(*linux_vtable)};
		const bool has_rank = rank < windows_offsets.size() && (rank == 0) == (windows_offsets[rank] == 0);
		for (const Vtable *candidate : windows_vtables) {
			if (!has_rank || candidate->offset != windows_offsets[rank]) {
				continue;
			}
			if (pair.windows_vtable == nullptr) {
				pair.windows_vtable = candidate;
			}
			if (candidate->slots.size() == pair.windows_order.size()) {
				pair.windows_vtable = candidate;
				break;
			}
		}
		pairs.push_back(std::move(pair));
	}
	return pairs;
}

} // namespace gamedata_recipes
