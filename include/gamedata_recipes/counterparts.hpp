// Copyright 2026 ETF2L Contributors, davenonymous
//
// Which function of a Windows binary is the one a Linux binary of the same
// build has under a given symbol. Windows binaries name no functions, so
// this is a matter of evidence:
//
//   - vtables: both binaries name the classes of their vtables, and the
//     slot of a Linux function translates to a Windows slot (pairing.hpp);
//   - text: a string that one function refers to in each binary;
//   - calls: the functions that call it and that it calls, where their own
//     counterparts are known. The Windows function with nearly the same
//     callers and callees is the counterpart; pairs found this way make
//     further pairs known, so the pairing is repeated a few times.
//
// Compilers inline differently, so one piece of evidence can mislead: a
// candidate is strong only when the evidence is of a kind that does not, or
// several pieces agree.
#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "gamedata_recipes/analysis.hpp"

namespace gamedata_recipes {

struct Counterpart {
	enum class Strength {
		Strong, // take it
		Weak,   // compare the two functions before taking it
	};
	std::uint64_t address; // of the Windows function
	Strength strength;
	double score;                      // higher is better; only for ordering
	std::vector<std::string> evidence; // one line each, for people
};

class Counterparts {
public:
	// Pairs the functions of a Linux and a Windows binary of the same
	// library and word size, with the Linux binary's vtable translator. Both
	// must outlive the object.
	Counterparts(const AnalyzedBinary &linux_binary, const AnalyzedBinary &windows);

	// The candidates for a Linux function, best first; empty when nothing
	// points to any.
	std::vector<Counterpart> of(const Function &linux_function) const;

	// The Linux function a Windows function is known to be: its symbol, or
	// "" when none or several are paired with it.
	std::string linux_name_of(std::uint64_t windows_address) const;

	// The texts a Linux function refers to, for comparing two functions by
	// eye.
	std::vector<std::string> texts_of_linux(const Function &function) const;

private:
	// How much the callers and callees of a Linux function and of a Windows
	// function have in common, among the functions whose counterparts are
	// settled.
	struct CallMatch {
		std::uint64_t address;   // of the Windows function
		std::size_t shared;      // the callers and callees both have
		std::size_t linux_total; // the settled callers and callees of the Linux function
		std::size_t windows_total;
		// shared / (linux_total + windows_total - shared): 1 when they are
		// the same.
		double similarity() const {
			return static_cast<double>(shared) / static_cast<double>(linux_total + windows_total - shared);
		}
	};

	// The Windows functions that share callers or callees with the Linux
	// function, most similar first.
	std::vector<CallMatch> call_matches(std::uint64_t linux_address) const;

	// Whether the first of the matches is so much like the Linux function,
	// and so much more than the next, that it settles the pair.
	static bool settles(const std::vector<CallMatch> &matches);

	// The texts the functions of one binary refer to.
	struct Texts {
		std::map<std::uint64_t, std::set<std::string>> by_function; // by its address
		std::map<std::string, std::set<std::uint64_t>> users;       // the functions, by text
	};

	const Program &linux_;
	const Program &windows_;
	Texts linux_texts_;
	Texts windows_texts_;
	// Linux function -> Windows function -> where vtables pair them.
	std::map<std::uint64_t, std::map<std::uint64_t, std::vector<std::string>>> vtable_pairs_;
	// The pairs that vtables or texts settle, both ways.
	std::map<std::uint64_t, std::uint64_t> settled_;
	std::multimap<std::uint64_t, std::uint64_t> settled_reverse_;

	// Who calls whom, among the functions of one binary: sorted, each once.
	using CallGraph = std::map<std::uint64_t, std::vector<std::uint64_t>>;
	CallGraph linux_callers_;
	CallGraph linux_callees_;
	CallGraph windows_callers_;
	CallGraph windows_callees_;
	std::map<std::uint64_t, std::size_t> windows_settled_neighbours_;

	// The function that a part the compiler split off belongs to
	// ("f.cold", "f.part.0"); the function itself otherwise.
	std::uint64_t owner_of(const Function &linux_function) const;

	void pair_vtables(const AnalyzedBinary &linux_binary, const Classes &windows_classes);
	std::uint64_t windows_slot_function(std::uint64_t address) const;
	std::uint64_t linux_slot_function(const VtableSlot &slot) const;
	void settle_pairs();
	void build_call_graphs();
	void settle_by_calls();
	void count_settled_neighbours();
	bool is_taken(std::uint64_t windows_address, std::uint64_t by_other_than) const;
	std::uint64_t only_text_partner(std::uint64_t linux_address) const;
};

} // namespace gamedata_recipes
