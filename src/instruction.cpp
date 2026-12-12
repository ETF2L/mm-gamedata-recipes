// Copyright 2026 ETF2L Contributors, davenonymous

#include "instruction.hpp"

#include <algorithm>

#include "gamedata_recipes/disassembly.hpp"
#include "gamedata_recipes/program.hpp"

namespace gamedata_recipes {

namespace {

bool is_rip_relative(const Decoded &decoded) {
	const auto &instruction = decoded.instruction;
	return std::any_of(decoded.operands, decoded.operands + instruction.operand_count_visible,
	                   [](const ZydisDecodedOperand &operand) {
		                   return operand.type == ZYDIS_OPERAND_TYPE_MEMORY && operand.mem.base == ZYDIS_REGISTER_RIP;
	                   });
}

// What a branch's relative immediate leads to, without relocations.
std::optional<std::uint64_t> encoded_branch_target(const InstructionAt &at) {
	const ZydisDecodedOperand &operand = at.decoded.operands[0];
	if (at.decoded.instruction.operand_count_visible == 0 || operand.type != ZYDIS_OPERAND_TYPE_IMMEDIATE ||
	    !operand.imm.is_relative) {
		return std::nullopt;
	}
	ZyanU64 target = 0;
	if (!ZYAN_SUCCESS(ZydisCalcAbsoluteAddress(&at.decoded.instruction, &operand, at.address, &target))) {
		return std::nullopt;
	}
	return target;
}

} // namespace

std::optional<InstructionAt> Code::decode(std::uint64_t address, std::uint64_t end) const {
	const MappedRange *range = binary_.range_at(address);
	if (range == nullptr || !range->executable || end <= address) {
		return std::nullopt;
	}
	const std::uint64_t room = std::min(end, range->address + range->size) - address;
	InstructionAt at{address, range->data + (address - range->address), {}};
	if (!decoder_.decode(at.bytes, static_cast<std::size_t>(room), at.decoded)) {
		return std::nullopt;
	}
	return at;
}

std::vector<AddressField> Code::address_fields(const InstructionAt &at) const {
	const auto &raw = at.decoded.instruction.raw;
	std::vector<AddressField> fields;
	if (raw.disp.size != 0) {
		const std::uint64_t field = at.address + raw.disp.offset;
		const unsigned size = raw.disp.size / 8;
		if (is_rip_relative(at.decoded)) {
			ZyanU64 target = 0;
			for (unsigned i = 0; i < at.decoded.instruction.operand_count_visible; ++i) {
				const ZydisDecodedOperand &operand = at.decoded.operands[i];
				if (operand.type == ZYDIS_OPERAND_TYPE_MEMORY && operand.mem.base == ZYDIS_REGISTER_RIP) {
					ZydisCalcAbsoluteAddress(&at.decoded.instruction, &operand, at.address, &target);
				}
			}
			fields.push_back({AddressField::Kind::RipRelative, raw.disp.offset, size, false, target, {}, true});
		} else if (binary_.is_relocated(field)) {
			fields.push_back({AddressField::Kind::Absolute, raw.disp.offset, size, false, binary_.pointer_at(field),
			                  binary_.imported_symbol_at(field), true});
		}
	}
	for (const auto &imm : raw.imm) {
		if (imm.size == 0) {
			continue;
		}
		const std::uint64_t field = at.address + imm.offset;
		const unsigned size = imm.size / 8;
		if (imm.is_relative) {
			// Code built without -fPIC has the loader fill the distance of a
			// call: the relocation names what it calls.
			if (const BranchRelocation *relocation = binary_.branch_relocation_at(field)) {
				fields.push_back(
				    {AddressField::Kind::Branch, imm.offset, size, true, relocation->address, relocation->symbol, true});
			} else {
				fields.push_back({AddressField::Kind::Branch, imm.offset, size, true, encoded_branch_target(at), {},
				                  imm.size == 32});
			}
		} else if (binary_.is_relocated(field)) {
			fields.push_back({AddressField::Kind::Absolute, imm.offset, size, true, binary_.pointer_at(field),
			                  binary_.imported_symbol_at(field), true});
		}
	}
	std::sort(fields.begin(), fields.end(),
	          [](const AddressField &a, const AddressField &b) { return a.offset < b.offset; });
	return fields;
}

Flow Code::flow(const InstructionAt &at) const {
	const ZydisDecodedInstruction &instruction = at.decoded.instruction;
	switch (instruction.meta.category) {
	case ZYDIS_CATEGORY_CALL:
		return Flow::Call;
	case ZYDIS_CATEGORY_COND_BR:
		return Flow::ConditionalJump;
	case ZYDIS_CATEGORY_UNCOND_BR:
		return Flow::Jump;
	case ZYDIS_CATEGORY_RET:
		return Flow::Stop;
	default:
		break;
	}
	switch (instruction.mnemonic) {
	case ZYDIS_MNEMONIC_INT3:
	case ZYDIS_MNEMONIC_UD2:
	case ZYDIS_MNEMONIC_HLT:
		return Flow::Stop;
	default:
		return Flow::Next;
	}
}

std::optional<std::uint64_t> Code::branch_target(const InstructionAt &at) const {
	for (const AddressField &field : address_fields(at)) {
		if (field.kind == AddressField::Kind::Branch) {
			return field.target;
		}
	}
	return std::nullopt;
}

std::vector<InstructionAt> Code::instructions_of(const Program &program, const Function &function) const {
	std::vector<InstructionAt> instructions;
	for (const std::uint64_t address : program.instructions_of(function)) {
		auto at = decode(address, function.end);
		if (!at) {
			throw DisassemblyError("cannot decode " + program.label_of(function) + " at offset " +
			                   std::to_string(address - function.address));
		}
		instructions.push_back(std::move(*at));
	}
	return instructions;
}

} // namespace gamedata_recipes
