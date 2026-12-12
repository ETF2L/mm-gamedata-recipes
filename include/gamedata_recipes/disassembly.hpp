// Copyright 2026 ETF2L Contributors, davenonymous
//
// The disassembly of one function that member recipes match their patterns
// against: one instruction per line in Intel syntax, lowercase hex without
// padding, absolute addresses (call and jump targets, rip-relative
// operands) shown as the names of the symbols there (several joined by "|"),
// and calls whose displacement the loader fills (code built without -fPIC)
// as the symbol of that relocation.
#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "gamedata_recipes/elf.hpp"

namespace gamedata_recipes {

class DisassemblyError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

// A number encoded in an instruction: its displacement or an immediate
// (relative branch targets are none). A displacement relative to the
// instruction (64-bit) is the address it leads to, as the text shows it.
struct EncodedNumber {
	unsigned offset; // from the instruction's start
	std::int64_t value;
};

struct Instruction {
	std::uint64_t position; // from the function's start
	unsigned length;        // in bytes
	std::string text;       // in Intel syntax, without a newline
	std::vector<EncodedNumber> numbers;
};

class FunctionListing {
public:
	// Decodes the function of that symbol. Throws ElfError when the binary
	// has no such symbol or not its bytes, DisassemblyError when it is not a
	// function with a size or cannot be decoded or formatted.
	static FunctionListing disassemble(const ElfImage &image, const std::string &function);

	// A listing of instructions given as they are, for the function at that
	// address. They must follow each other without a gap from position 0
	// (std::invalid_argument otherwise).
	FunctionListing(std::string function, std::uint64_t address, std::vector<Instruction> instructions);

	const std::string &function() const { return function_; }

	// The function's address in the binary.
	std::uint64_t address() const { return address_; }

	// The function's size: where its last instruction ends.
	std::uint64_t size() const { return size_; }

	const std::vector<Instruction> &instructions() const { return instructions_; }

	// Every instruction's text in a line of its own, each ending in "\n".
	const std::string &text() const { return text_; }

	// The instruction in whose line of text() that offset lies. Throws
	// std::out_of_range for an offset outside the text.
	const Instruction &instruction_at(std::size_t text_offset) const;

	// Whether an instruction starts at that position, or the function ends
	// there.
	bool is_instruction_boundary(std::uint64_t position) const;

	// The lines of text(), each prefixed with the address of its instruction
	// in lowercase hex and two spaces, for writing patterns.
	std::vector<std::string> printable_lines() const;

private:
	std::string function_;
	std::uint64_t address_;
	std::uint64_t size_ = 0;
	std::vector<Instruction> instructions_;
	std::string text_;
	std::vector<std::size_t> line_starts_; // of each instruction's line in text_
};

} // namespace gamedata_recipes
