// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/counterparts.hpp"

#include <algorithm>
#include <cstdio>

#include "gamedata_recipes/pairing.hpp"
#include "instruction.hpp"

namespace gamedata_recipes {

namespace {

// Shorter texts ("%s", "%d\n") are in every other function and data that
// only looks like text is short.
constexpr std::size_t kMinTextLength = 5;

// A text that more Windows functions than this refer to points nowhere.
constexpr std::size_t kMaxTextUsers = 6;

// The most lines of one kind of evidence a candidate lists.
constexpr std::size_t kMaxEvidenceLines = 4;

constexpr double kVtableScore = 100;
constexpr double kOnlyUserScore = 40;
constexpr double kSharedTextScore = 10;
constexpr double kCallScore = 30; // times the similarity of callers and callees

// A function that more functions than this call says little about any one
// of them, and costs much to follow.
constexpr std::size_t kMaxCallersFollowed = 200;

// What settles a pair by its callers and callees.
constexpr std::size_t kMinSharedCalls = 4;
constexpr double kMinCallSimilarity = 0.7;
constexpr double kMaxNextSimilarity = 0.5; // of the next candidate's, relative to the first's

// How often pairs settled by calls are used to settle further pairs.
constexpr unsigned kCallRounds = 3;

const std::vector<std::uint64_t> &neighbours(const std::map<std::uint64_t, std::vector<std::uint64_t>> &graph,
                                             std::uint64_t address) {
	static const std::vector<std::uint64_t> none;
	const auto found = graph.find(address);
	return found != graph.end() ? found->second : none;
}

// The share of the texts of both functions that both refer to.
double text_overlap(const std::set<std::string> &a, const std::set<std::string> &b) {
	if (a.empty() || b.empty()) {
		return 0;
	}
	std::size_t shared = 0;
	for (const auto &text : a) {
		shared += b.count(text);
	}
	return static_cast<double>(shared) / static_cast<double>(a.size() + b.size() - shared);
}

const std::set<std::string> &texts_in(const std::map<std::uint64_t, std::set<std::string>> &by_function,
                                      std::uint64_t address) {
	static const std::set<std::string> none;
	const auto found = by_function.find(address);
	return found != by_function.end() ? found->second : none;
}

// What points to one candidate.
struct Clues {
	double score = 0;
	std::size_t vtable_slots = 0;
	std::size_t only_user_texts = 0;
	std::size_t calls = 0;
	std::vector<std::string> vtable_lines;
	std::vector<std::string> text_lines;
	std::vector<std::string> call_lines;

	static void add_line(std::vector<std::string> &lines, std::string line) {
		if (lines.size() < kMaxEvidenceLines && std::find(lines.begin(), lines.end(), line) == lines.end()) {
			lines.push_back(std::move(line));
		}
	}
};

bool is_call(const Reference &reference) {
	return reference.kind == Reference::Kind::Call || reference.kind == Reference::Kind::Jump;
}

} // namespace

Counterparts::Counterparts(const AnalyzedBinary &linux_binary, const AnalyzedBinary &windows)
    : linux_(linux_binary.program), windows_(windows.program) {
	const auto collect = [](const Program &program, Texts &texts, const auto &owner_of) {
		for (const auto &function : program.functions()) {
			const std::uint64_t owner = owner_of(function);
			const auto [first, last] = program.references_from(function);
			for (auto reference = first; reference != last; ++reference) {
				if (reference->kind != Reference::Kind::Data) {
					continue;
				}
				if (auto text = program.binary().string_at(reference->target, kMinTextLength)) {
					texts.users[*text].insert(owner);
					texts.by_function[owner].insert(std::move(*text));
				}
			}
		}
	};
	collect(linux_, linux_texts_, [this](const Function &function) { return owner_of(function); });
	collect(windows_, windows_texts_, [](const Function &function) { return function.address; });
	pair_vtables(linux_binary, windows.classes);
	settle_pairs();
	build_call_graphs();
	count_settled_neighbours();
	for (unsigned round = 0; round < kCallRounds; ++round) {
		settle_by_calls();
		count_settled_neighbours();
	}
}

// How many of the callers and callees of each Windows function are settled,
// counted the way call_matches follows them.
void Counterparts::count_settled_neighbours() {
	windows_settled_neighbours_.clear();
	const auto is_settled = [&](std::uint64_t windows_address) {
		return settled_reverse_.count(windows_address) != 0;
	};
	for (const auto &function : windows_.functions()) {
		std::size_t count = 0;
		for (const std::uint64_t caller : neighbours(windows_callers_, function.address)) {
			count += is_settled(caller);
		}
		for (const std::uint64_t callee : neighbours(windows_callees_, function.address)) {
			count += is_settled(callee) && neighbours(windows_callers_, callee).size() <= kMaxCallersFollowed;
		}
		if (count != 0) {
			windows_settled_neighbours_[function.address] = count;
		}
	}
}

void Counterparts::build_call_graphs() {
	const auto build = [](const Program &program, CallGraph &callers, CallGraph &callees, const auto &owner_of) {
		for (const auto &function : program.functions()) {
			const std::uint64_t from = owner_of(function);
			const auto [first, last] = program.references_from(function);
			for (auto reference = first; reference != last; ++reference) {
				const Function *target = is_call(*reference) ? program.function_at(reference->target) : nullptr;
				if (target == nullptr) {
					continue;
				}
				const std::uint64_t to = owner_of(*target);
				if (to != from) {
					callees[from].push_back(to);
					callers[to].push_back(from);
				}
			}
		}
		for (CallGraph *graph : {&callers, &callees}) {
			for (auto &[address, others] : *graph) {
				std::sort(others.begin(), others.end());
				others.erase(std::unique(others.begin(), others.end()), others.end());
			}
		}
	};
	build(linux_, linux_callers_, linux_callees_, [this](const Function &function) { return owner_of(function); });
	build(windows_, windows_callers_, windows_callees_, [](const Function &function) { return function.address; });
}

bool Counterparts::is_taken(std::uint64_t windows_address, std::uint64_t by_other_than) const {
	const auto [first, last] = settled_reverse_.equal_range(windows_address);
	return first != last && std::none_of(first, last, [&](const auto &pair) { return pair.second == by_other_than; });
}

std::vector<Counterparts::CallMatch> Counterparts::call_matches(std::uint64_t linux_address) const {
	// The Windows functions that the counterparts of its callers call, and
	// that call the counterparts of its callees.
	std::map<std::uint64_t, std::size_t> shared;
	std::size_t linux_total = 0;
	for (const std::uint64_t caller : neighbours(linux_callers_, linux_address)) {
		const auto settled = settled_.find(caller);
		if (settled == settled_.end()) {
			continue;
		}
		++linux_total;
		for (const std::uint64_t candidate : neighbours(windows_callees_, settled->second)) {
			++shared[candidate];
		}
	}
	for (const std::uint64_t callee : neighbours(linux_callees_, linux_address)) {
		const auto settled = settled_.find(callee);
		if (settled == settled_.end() || neighbours(windows_callers_, settled->second).size() > kMaxCallersFollowed) {
			continue;
		}
		++linux_total;
		for (const std::uint64_t candidate : neighbours(windows_callers_, settled->second)) {
			++shared[candidate];
		}
	}
	std::vector<CallMatch> matches;
	for (const auto &[candidate, count] : shared) {
		if (is_taken(candidate, linux_address)) {
			continue;
		}
		const auto known = windows_settled_neighbours_.find(candidate);
		const std::size_t windows_total = known != windows_settled_neighbours_.end() ? known->second : 0;
		// Several Linux functions may share one counterpart, so a Windows
		// function can have fewer settled neighbours than are shared.
		matches.push_back({candidate, count, linux_total, std::max(windows_total, count)});
	}
	std::sort(matches.begin(), matches.end(), [](const CallMatch &a, const CallMatch &b) {
		return a.similarity() != b.similarity() ? a.similarity() > b.similarity() : a.address < b.address;
	});
	return matches;
}

bool Counterparts::settles(const std::vector<CallMatch> &matches) {
	if (matches.empty() || matches.front().shared < kMinSharedCalls ||
	    matches.front().similarity() < kMinCallSimilarity) {
		return false;
	}
	return matches.size() == 1 || matches[1].similarity() <= kMaxNextSimilarity * matches.front().similarity();
}

// Settles the pairs that the settled ones around them leave no doubt
// about. All are judged by what was settled before the round.
void Counterparts::settle_by_calls() {
	std::vector<std::pair<std::uint64_t, std::uint64_t>> found;
	for (const auto &function : linux_.functions()) {
		if (settled_.count(function.address) != 0 || vtable_pairs_.count(function.address) != 0 ||
		    owner_of(function) != function.address) {
			continue;
		}
		const std::vector<CallMatch> matches = call_matches(function.address);
		if (settles(matches)) {
			found.push_back({function.address, matches.front().address});
		}
	}
	// Two Linux functions that claim one Windows function: neither is sure.
	std::map<std::uint64_t, std::size_t> claims;
	for (const auto &[linux_function, windows_function] : found) {
		++claims[windows_function];
	}
	for (const auto &[linux_function, windows_function] : found) {
		if (claims[windows_function] == 1) {
			settled_[linux_function] = windows_function;
			settled_reverse_.emplace(windows_function, linux_function);
		}
	}
}

std::uint64_t Counterparts::owner_of(const Function &linux_function) const {
	const std::size_t dot = linux_function.name.find('.');
	if (dot == std::string::npos || dot == 0) {
		return linux_function.address;
	}
	const auto owners = linux_.functions_named(linux_function.name.substr(0, dot));
	return owners.size() == 1 ? owners.front()->address : linux_function.address;
}

// The function a Windows vtable slot leads to: the slot's own, or the one
// a thunk that only adjusts "this" (add or sub ecx/rcx, <number>) and jumps
// on jumps to. A small function that does anything else before it jumps is
// a function of its own.
std::uint64_t Counterparts::windows_slot_function(std::uint64_t address) const {
	const Function *function = windows_.function_at(address);
	const std::vector<std::uint64_t> instructions =
	    function != nullptr ? windows_.instructions_of(*function) : std::vector<std::uint64_t>();
	if (instructions.size() != 2) {
		return address;
	}
	const auto adjust = Code(windows_.binary()).decode(address, function->end);
	if (!adjust) {
		return address;
	}
	const Decoded &decoded = adjust->decoded;
	const ZydisDecodedOperand &register_operand = decoded.operands[0];
	const bool adjusts_this =
	    (decoded.instruction.mnemonic == ZYDIS_MNEMONIC_ADD || decoded.instruction.mnemonic == ZYDIS_MNEMONIC_SUB) &&
	    decoded.instruction.operand_count_visible == 2 && register_operand.type == ZYDIS_OPERAND_TYPE_REGISTER &&
	    (register_operand.reg.value == ZYDIS_REGISTER_ECX || register_operand.reg.value == ZYDIS_REGISTER_RCX) &&
	    decoded.operands[1].type == ZYDIS_OPERAND_TYPE_IMMEDIATE;
	const auto [first, last] = windows_.references_from(*function);
	const bool jumps_on = last - first == 1 && first->kind == Reference::Kind::Jump && first->from == instructions[1];
	return adjusts_this && jumps_on ? first->target : address;
}

// The function a Linux vtable slot leads to: for the slot of a thunk the
// function it adjusts "this" for.
std::uint64_t Counterparts::linux_slot_function(const VtableSlot &slot) const {
	for (const auto &name : slot.names) {
		const std::string target = thunk_target(name);
		if (target == name) {
			continue;
		}
		const auto targets = linux_.functions_named(target);
		if (targets.size() == 1) {
			return targets.front()->address;
		}
	}
	return slot.function;
}

void Counterparts::pair_vtables(const AnalyzedBinary &linux_binary, const Classes &windows_classes) {
	const Classes &linux_classes = linux_binary.classes;
	std::string class_name;
	for (const Vtable &linux_vtable : linux_classes.vtables()) {
		if (linux_vtable.class_name == class_name) {
			continue;
		}
		class_name = linux_vtable.class_name;
		for (const VtablePair &pair :
		     pair_class_vtables(class_name, linux_binary.translator, linux_classes, windows_classes)) {
			// Only a translation that accounts for every Windows slot counts.
			if (!pair.accounts_for_every_slot()) {
				continue;
			}
			const std::string where = "vtable of " + class_name +
			                          (pair.linux_vtable.offset != 0
			                               ? " at +" + std::to_string(pair.linux_vtable.offset)
			                               : "");
			for (std::size_t index = 0; index < pair.windows_order.size(); ++index) {
				const std::size_t linux_index = pair.windows_order[index];
				const std::uint64_t linux_function = linux_slot_function(pair.linux_vtable.slots[linux_index]);
				if (linux_function == 0) {
					continue;
				}
				vtable_pairs_[linux_function][windows_slot_function(pair.windows_vtable->slots[index].function)]
				    .push_back(where + ": Linux index " + std::to_string(linux_index) + ", Windows index " +
				               std::to_string(index));
			}
		}
	}
}

// The Windows function that alone shares texts with the Linux function
// that only the two refer to, when the texts of both mostly agree; 0
// otherwise.
std::uint64_t Counterparts::only_text_partner(std::uint64_t linux_address) const {
	std::map<std::uint64_t, std::size_t> partners;
	const auto &texts = texts_in(linux_texts_.by_function, linux_address);
	for (const auto &text : texts) {
		const auto windows_users = windows_texts_.users.find(text);
		if (linux_texts_.users.at(text).size() == 1 && windows_users != windows_texts_.users.end() &&
		    windows_users->second.size() == 1) {
			++partners[*windows_users->second.begin()];
		}
	}
	if (partners.size() != 1) {
		return 0;
	}
	const auto [partner, shared] = *partners.begin();
	const bool agrees = shared >= 2 || text_overlap(texts, texts_in(windows_texts_.by_function, partner)) >= 0.5;
	return agrees ? partner : 0;
}

void Counterparts::settle_pairs() {
	for (const auto &[linux_function, windows_functions] : vtable_pairs_) {
		if (windows_functions.size() == 1) {
			settled_[linux_function] = windows_functions.begin()->first;
		}
	}
	for (const auto &[linux_function, texts] : linux_texts_.by_function) {
		if (vtable_pairs_.count(linux_function) != 0) {
			continue;
		}
		if (const std::uint64_t partner = only_text_partner(linux_function)) {
			settled_[linux_function] = partner;
		}
	}
	for (const auto &[linux_function, windows_function] : settled_) {
		settled_reverse_.emplace(windows_function, linux_function);
	}
}

std::vector<Counterpart> Counterparts::of(const Function &linux_function) const {
	std::map<std::uint64_t, Clues> candidates;
	const std::uint64_t address = linux_function.address;

	const auto pairs = vtable_pairs_.find(address);
	if (pairs != vtable_pairs_.end()) {
		for (const auto &[windows_function, lines] : pairs->second) {
			Clues &clues = candidates[windows_function];
			clues.vtable_slots += lines.size();
			clues.score += kVtableScore;
			for (const auto &line : lines) {
				Clues::add_line(clues.vtable_lines, line);
			}
		}
	}

	const std::set<std::string> &texts = texts_in(linux_texts_.by_function, address);
	for (const auto &text : texts) {
		const auto found = windows_texts_.users.find(text);
		if (found == windows_texts_.users.end() || found->second.size() > kMaxTextUsers) {
			continue;
		}
		const std::size_t linux_users = linux_texts_.users.at(text).size();
		const std::size_t windows_users = found->second.size();
		const bool is_only_user = linux_users == 1 && windows_users == 1;
		for (const std::uint64_t windows_function : found->second) {
			Clues &clues = candidates[windows_function];
			if (is_only_user) {
				++clues.only_user_texts;
				clues.score += kOnlyUserScore;
				Clues::add_line(clues.text_lines, "the only function with " + quoted_text(text, 60) + " in both binaries");
			} else {
				clues.score += kSharedTextScore / static_cast<double>(linux_users * windows_users);
				Clues::add_line(clues.text_lines,
				                "has " + quoted_text(text, 60) + " (" + std::to_string(linux_users) +
				                    " Linux functions, " + std::to_string(windows_users) + " Windows functions have it)");
			}
		}
	}

	const std::vector<CallMatch> matches = call_matches(address);
	for (std::size_t i = 0; i < matches.size() && i < kMaxEvidenceLines; ++i) {
		const CallMatch &match = matches[i];
		Clues &clues = candidates[match.address];
		clues.calls = match.shared;
		clues.score += kCallScore * match.similarity();
		char similarity[16];
		std::snprintf(similarity, sizeof(similarity), "%.0f%%", 100 * match.similarity());
		Clues::add_line(clues.call_lines,
		                "shares " + std::to_string(match.shared) + " of " + std::to_string(match.linux_total) +
		                    " identified callers and callees of the Linux function, and has " +
		                    std::to_string(match.windows_total) + " itself (" + similarity + " alike)");
	}
	const std::uint64_t by_calls = settles(matches) ? matches.front().address : 0;

	std::vector<Counterpart> result;
	const auto others_have = [&](std::uint64_t except, std::size_t Clues::*count) {
		return std::any_of(candidates.begin(), candidates.end(),
		                   [&](const auto &candidate) { return candidate.first != except && candidate.second.*count != 0; });
	};
	for (const auto &[windows_function, clues] : candidates) {
		const double overlap = text_overlap(texts, texts_in(windows_texts_.by_function, windows_function));
		const bool by_vtable = clues.vtable_slots != 0 && !others_have(windows_function, &Clues::vtable_slots);
		const bool no_vtable = !others_have(0, &Clues::vtable_slots);
		const bool by_text = clues.only_user_texts != 0 && !others_have(windows_function, &Clues::only_user_texts) &&
		                     no_vtable && (clues.only_user_texts >= 2 || overlap >= 0.5 || clues.calls != 0);
		// Calls settle it unless a text only one other function has says
		// otherwise.
		const bool by_calls_alone = windows_function == by_calls && no_vtable &&
		                            !others_have(windows_function, &Clues::only_user_texts);
		const bool is_strong = by_vtable || by_text || by_calls_alone;
		Counterpart counterpart{windows_function,
		                        is_strong ? Counterpart::Strength::Strong : Counterpart::Strength::Weak,
		                        clues.score,
		                        {}};
		// What settles it comes first.
		const bool calls_first = by_calls_alone && !by_vtable && !by_text;
		for (const auto *lines : {calls_first ? &clues.call_lines : &clues.vtable_lines, &clues.text_lines,
		                          calls_first ? &clues.vtable_lines : &clues.call_lines}) {
			counterpart.evidence.insert(counterpart.evidence.end(), lines->begin(), lines->end());
		}
		result.push_back(std::move(counterpart));
	}
	std::sort(result.begin(), result.end(), [](const Counterpart &a, const Counterpart &b) {
		return a.score != b.score ? a.score > b.score : a.address < b.address;
	});
	return result;
}

std::string Counterparts::linux_name_of(std::uint64_t windows_address) const {
	const auto [first, last] = settled_reverse_.equal_range(windows_address);
	if (first == last || std::next(first) != last) {
		return {};
	}
	const Function *function = linux_.function_at(first->second);
	return function != nullptr ? function->name : std::string();
}

std::vector<std::string> Counterparts::texts_of_linux(const Function &function) const {
	const auto &texts = texts_in(linux_texts_.by_function, function.address);
	return {texts.begin(), texts.end()};
}

} // namespace gamedata_recipes
