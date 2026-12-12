// Copyright 2026 ETF2L Contributors, davenonymous
//
// The instructions of a binary's code and which of their fields are
// addresses: where a call or jump goes, what an operand relative to the
// instruction leads to, which numbers the loader relocates, and what a
// relocation of a call names. Every module that walks code (program,
// listing, signature, counterparts, windows_recipes) asks this one, so they
// agree. Internal: Zydis stays out of the public headers.
#pragma once

#include <Zydis/Zydis.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "gamedata_recipes/binary.hpp"

namespace gamedata_recipes {

class Program;
struct Function;

struct Decoded {
	ZydisDecodedInstruction instruction;
	ZydisDecodedOperand operands[ZYDIS_MAX_OPERAND_COUNT];
};

class Decoder {
public:
	explicit Decoder(bool is_64bit) {
		ZydisDecoderInit(&decoder_, is_64bit ? ZYDIS_MACHINE_MODE_LONG_64 : ZYDIS_MACHINE_MODE_LEGACY_32,
		                 is_64bit ? ZYDIS_STACK_WIDTH_64 : ZYDIS_STACK_WIDTH_32);
	}

	// Whether the bytes start with an instruction, which is then in decoded.
	bool decode(const std::uint8_t *data, std::size_t size, Decoded &decoded) const {
		return ZYAN_SUCCESS(ZydisDecoderDecodeFull(&decoder_, data, size, &decoded.instruction, decoded.operands));
	}

private:
	ZydisDecoder decoder_;
};

// Where control goes after an instruction.
enum class Flow {
	Next,            // the instruction after it
	Call,            // a call: the target, then the instruction after it
	ConditionalJump, // the target or the instruction after it
	Jump,            // the target only
	Stop,            // nowhere this reader follows: ret, int3, ud2, hlt
};

// A field of an instruction that holds an address.
struct AddressField {
	enum class Kind {
		Branch,      // the distance of a call or jump to its target
		RipRelative, // a displacement relative to the instruction (64-bit)
		Absolute,    // an address the loader relocates
	};
	Kind kind;
	unsigned offset; // of the field within the instruction, in bytes
	unsigned size;   // in bytes
	bool is_immediate; // an immediate field, not the displacement
	// Where it leads; none for an imported symbol a relocation names.
	std::optional<std::uint64_t> target;
	// The symbol of the relocation that fills the field, if one does.
	std::string symbol;
	// Whether its bytes differ when the binary is loaded elsewhere or the
	// code around it changes: a relocated address, an operand relative to
	// the instruction, or a four-byte branch distance. A signature leaves
	// them out.
	bool moves;
};

// A decoded instruction and where its bytes are.
struct InstructionAt {
	std::uint64_t address;
	const std::uint8_t *bytes; // as long as the binary lives
	Decoded decoded;

	unsigned length() const { return decoded.instruction.length; }
};

// The code of one binary, which must outlive it.
class Code {
public:
	explicit Code(const Binary &binary) : binary_(binary), decoder_(binary.is_64bit()) {}

	// The instruction at the address, which must end at or before end and in
	// executable bytes; none when there is none.
	std::optional<InstructionAt> decode(std::uint64_t address, std::uint64_t end) const;

	// The fields of the instruction that hold addresses, in ascending order of
	// offset.
	std::vector<AddressField> address_fields(const InstructionAt &instruction) const;

	Flow flow(const InstructionAt &instruction) const;

	// Where a call or jump goes when the instruction names it; none for an
	// indirect one, or one that a relocation fills with an imported symbol.
	std::optional<std::uint64_t> branch_target(const InstructionAt &instruction) const;

	// The instructions of a function of the program, in ascending order of
	// address. Throws DisassemblyError when one cannot be decoded.
	std::vector<InstructionAt> instructions_of(const Program &program, const Function &function) const;

private:
	const Binary &binary_;
	Decoder decoder_;
};

} // namespace gamedata_recipes
