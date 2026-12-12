// Copyright 2026 ETF2L Contributors, davenonymous
//
// The disassembly of a function of either system for people who compare a
// Linux function with its Windows counterpart: every instruction with its
// address, its bytes and a note on what it refers to (the text of a string,
// the name of a function or variable).
//
// The instruction text is that of disassembly.hpp (Intel syntax, lowercase
// hex, one formatter for both), with names in place of addresses that have
// one. On Linux: symbols.
// On Windows, where nothing has a name of its own: imported functions
// ("call [Msg]"), the text of a string in double quotes ("push "hello""),
// whatever name the caller has for an address (the Linux symbol of a
// function's counterpart, the class of a vtable), and "sub_<address>" for
// any other function. The patterns of Windows recipes match this text, so
// they can use the same landmarks as people do.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "gamedata_recipes/disassembly.hpp"
#include "gamedata_recipes/program.hpp"

namespace gamedata_recipes {

struct ListedInstruction {
	std::uint64_t address;
	std::vector<std::uint8_t> bytes;
	std::string text;
	std::string note; // empty when it refers to nothing with a name
	// Its displacement and immediates, as disassembly.hpp has them.
	std::vector<EncodedNumber> numbers;
};

// What else is known about an address. Returns "" for nothing.
using AddressDescriber = std::function<std::string(std::uint64_t address)>;

// The names a listing shows that the binary itself does not have.
struct ListingNames {
	// The name that stands for the address in the instruction text.
	AddressDescriber name = [](std::uint64_t) { return std::string(); };
	// What the note says about an address the instruction refers to.
	AddressDescriber describe = [](std::uint64_t) { return std::string(); };
};

// The instructions of the function in ascending order of address. Bytes
// between them that are no instructions (jump tables) are left out. Throws
// DisassemblyError when an instruction cannot be decoded or formatted.
std::vector<ListedInstruction> list_function(const Program &program, const Function &function,
                                             const ListingNames &names);

// How long a text is shown in a listing before it is cut.
inline constexpr std::size_t kListedTextLength = 100;

} // namespace gamedata_recipes
