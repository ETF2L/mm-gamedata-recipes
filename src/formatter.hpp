// Copyright 2026 ETF2L Contributors, davenonymous
//
// The text of one instruction as both listings print it (disassembly.hpp
// for Linux recipes, listing.hpp for either system): Intel syntax, lowercase
// hex without padding, and a name in place of an address where the caller
// has one. And the numbers encoded in an instruction, which "operand"
// recipes find a captured number among. Internal: Zydis stays out of the
// public headers.
#pragma once

#include <Zydis/Zydis.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "instruction.hpp"
#include "gamedata_recipes/disassembly.hpp"

namespace gamedata_recipes {

// An address the text of an instruction shows: a call or jump target, the
// address an operand relative to the instruction leads to, an absolute
// memory operand, or an immediate.
struct AddressInText {
	std::uint64_t address;
	std::uint64_t field_address; // of the bytes in the instruction that encode it
	bool is_immediate;           // a number the instruction uses, which may or may not be an address
};

// The name an address goes by in the text; "" prints the number.
using AddressNamer = std::function<std::string(const AddressInText &)>;

class InstructionFormatter {
public:
	explicit InstructionFormatter(AddressNamer namer);

	// The instruction at that address in Intel syntax, in a buffer that
	// grows until the text fits (a name with many aliases or a long text
	// makes a long operand). None when Zydis cannot format it, or the text
	// would be longer than a MiB.
	std::optional<std::string> format(const Decoded &decoded, std::uint64_t address) const;

private:
	AddressNamer namer_;
	ZydisFormatter formatter_;
	ZydisFormatterFunc print_address_default_;
	ZydisFormatterFunc print_immediate_default_;

	friend struct FormatterHooks;
};

// The names of an address as the text shows them: sorted, joined by "|".
std::string joined_names(std::vector<std::string> names);

// The displacement and the immediates of an instruction (relative branch
// targets are none). A displacement relative to the instruction counts as
// the address it leads to, which is what the text shows.
std::vector<EncodedNumber> encoded_numbers(const Decoded &decoded, std::uint64_t address);

} // namespace gamedata_recipes
