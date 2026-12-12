// Copyright 2026 ETF2L Contributors, davenonymous
//
// The code of a binary as functions that refer to each other and to data:
// where every function starts and ends, what its instructions call, jump to
// and read, and who refers to an address.
//
// A Linux binary names its functions in its symbol table. A Windows binary
// does not: its functions are found by following the code from what is
// known to start one (exports, the 64-bit function table, pointers to code
// in data such as vtables, the targets of calls) and from the padding
// between functions.
#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "gamedata_recipes/binary.hpp"

namespace gamedata_recipes {

class ProgramError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

struct Function {
	std::uint64_t address;
	std::uint64_t end; // where its last instruction ends
	// Its symbol (ELF; of several the first in byte order); empty in a
	// Windows binary.
	std::string name;
};

// What one instruction refers to.
struct Reference {
	enum class Kind {
		Call, // calls the target
		Jump, // jumps to the target, the start of another function
		Data, // reads, writes or takes the address of the target
	};
	std::uint64_t from;     // the instruction's address
	std::uint64_t target;
	Kind kind;
	std::uint32_t function; // the index of the function the instruction is in
};

class Program {
public:
	// Finds the functions and references of the binary, which must outlive
	// the program. Code that cannot be decoded is left out. A Linux function
	// ends where its symbol's size says, or where its code does, whichever
	// comes first.
	static Program analyze(const Binary &binary);

	const Binary &binary() const { return *binary_; }

	// Every function, in ascending order of address.
	const std::vector<Function> &functions() const { return functions_; }

	// The function that starts at the address, or nullptr.
	const Function *function_at(std::uint64_t address) const;

	// The function whose code holds the address, or nullptr.
	const Function *function_containing(std::uint64_t address) const;

	// The functions that start where a symbol of that name is defined, one
	// per address, in ascending order; empty when there is none (always in a
	// Windows binary, which names no symbols).
	std::vector<const Function *> functions_named(const std::string &symbol) const;

	// The one function that starts where a symbol of that name is defined.
	// Throws ProgramError when there is none, or when symbols of that name
	// start functions at several addresses.
	const Function &function_named(const std::string &symbol) const;

	// The function the reference's instruction is in. Throws ProgramError
	// when the reference is not of this program.
	const Function &function_of(const Reference &reference) const;

	// The position of the function in functions(). Throws ProgramError when
	// the function is not of this program.
	std::uint32_t index_of(const Function &function) const;

	// The references of a function's instructions, in ascending order of
	// instruction: [first, second). Throws ProgramError when the function is
	// not of this program.
	std::pair<const Reference *, const Reference *> references_from(const Function &function) const;

	// Every reference to the address, in ascending order of instruction.
	std::vector<const Reference *> references_to(std::uint64_t address) const;

	// The addresses of the function's instructions, in ascending order.
	std::vector<std::uint64_t> instructions_of(const Function &function) const;

	// "sub_<address>" for a function without a name, like disassemblers
	// name it; the name otherwise.
	std::string label_of(const Function &function) const;

private:
	explicit Program(const Binary &binary) : binary_(&binary) {}

	// Which bytes of an executable range start an instruction.
	struct CodeMap {
		std::uint64_t address;
		std::vector<std::uint8_t> flags; // per byte: kInstructionStart, kCovered
	};

	const Binary *binary_;
	std::vector<Function> functions_;
	std::vector<Reference> references_;            // by function, then instruction
	std::vector<std::uint32_t> by_target_;         // indices into references_, by target
	std::vector<std::pair<std::uint32_t, std::uint32_t>> reference_spans_; // of each function, in references_
	std::vector<CodeMap> code_;

	friend class ProgramBuilder;
};

} // namespace gamedata_recipes
