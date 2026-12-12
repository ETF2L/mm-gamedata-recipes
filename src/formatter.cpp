// Copyright 2026 ETF2L Contributors, davenonymous

#include "formatter.hpp"

#include <algorithm>
#include <cstring>
#include <type_traits>
#include <utility>

namespace gamedata_recipes {

namespace {

constexpr std::size_t kFirstTextSize = 256;
constexpr std::size_t kMaxTextSize = 1 << 20;

ZyanStatus append_name(ZydisFormatterBuffer *buffer, const std::string &name) {
	ZYAN_CHECK(ZydisFormatterBufferAppend(buffer, ZYDIS_TOKEN_SYMBOL));
	ZyanString *string = nullptr;
	ZYAN_CHECK(ZydisFormatterBufferGetString(buffer, &string));
	ZyanStringView view;
	ZYAN_CHECK(ZyanStringViewInsideBuffer(&view, name.c_str()));
	return ZyanStringAppend(string, &view);
}

// Zydis declares the type of an immediate field inline.
using RawImmediate = std::remove_reference_t<decltype(ZydisDecodedInstruction{}.raw.imm[0])>;

// The raw immediate of an immediate operand: the n-th immediate operand is
// encoded in the n-th immediate field (an instruction has at most two).
const RawImmediate &raw_immediate_of(const ZydisFormatterContext &context) {
	unsigned index = 0;
	for (const ZydisDecodedOperand *operand = context.operands; operand != context.operand; ++operand) {
		index += operand->type == ZYDIS_OPERAND_TYPE_IMMEDIATE;
	}
	return context.instruction->raw.imm[std::min(index, 1u)];
}

// Where the bytes that encode the operand's address are.
std::uint64_t field_address_of(const ZydisFormatterContext &context) {
	const unsigned offset = context.operand->type == ZYDIS_OPERAND_TYPE_IMMEDIATE
	                            ? raw_immediate_of(context).offset
	                            : context.instruction->raw.disp.offset;
	return context.runtime_address + offset;
}

// Replaces a hook of the formatter and returns the default it replaced.
ZydisFormatterFunc swap_hook(ZydisFormatter &formatter, ZydisFormatterFunction which, ZydisFormatterFunc hook) {
	const void *slot = nullptr;
	std::memcpy(&slot, &hook, sizeof(hook));
	ZydisFormatterSetHook(&formatter, which, &slot);
	ZydisFormatterFunc replaced = nullptr;
	std::memcpy(&replaced, &slot, sizeof(replaced));
	return replaced;
}

} // namespace

// The hooks Zydis calls for addresses and immediates; they ask the namer.
struct FormatterHooks {
	static ZyanStatus print_address(const ZydisFormatter *formatter, ZydisFormatterBuffer *buffer,
	                                ZydisFormatterContext *context) {
		const auto &self = *static_cast<const InstructionFormatter *>(context->user_data);
		ZyanU64 address = 0;
		ZYAN_CHECK(ZydisCalcAbsoluteAddress(context->instruction, context->operand, context->runtime_address, &address));
		const std::string name = self.namer_({address, field_address_of(*context), false});
		return name.empty() ? self.print_address_default_(formatter, buffer, context) : append_name(buffer, name);
	}

	static ZyanStatus print_immediate(const ZydisFormatter *formatter, ZydisFormatterBuffer *buffer,
	                                  ZydisFormatterContext *context) {
		const auto &self = *static_cast<const InstructionFormatter *>(context->user_data);
		const RawImmediate &raw = raw_immediate_of(*context);
		// An immediate the opcode implies ("shl eax, 1") has no field.
		if (raw.size == 0) {
			return self.print_immediate_default_(formatter, buffer, context);
		}
		const std::string name = self.namer_({raw.value.u, context->runtime_address + raw.offset, true});
		return name.empty() ? self.print_immediate_default_(formatter, buffer, context) : append_name(buffer, name);
	}
};

InstructionFormatter::InstructionFormatter(AddressNamer namer) : namer_(std::move(namer)) {
	ZydisFormatterInit(&formatter_, ZYDIS_FORMATTER_STYLE_INTEL);
	ZydisFormatterSetProperty(&formatter_, ZYDIS_FORMATTER_PROP_HEX_UPPERCASE, ZYAN_FALSE);
	ZydisFormatterSetProperty(&formatter_, ZYDIS_FORMATTER_PROP_DISP_PADDING, ZYDIS_PADDING_DISABLED);
	ZydisFormatterSetProperty(&formatter_, ZYDIS_FORMATTER_PROP_IMM_PADDING, ZYDIS_PADDING_DISABLED);
	print_address_default_ =
	    swap_hook(formatter_, ZYDIS_FORMATTER_FUNC_PRINT_ADDRESS_ABS, &FormatterHooks::print_address);
	print_immediate_default_ = swap_hook(formatter_, ZYDIS_FORMATTER_FUNC_PRINT_IMM, &FormatterHooks::print_immediate);
}

std::optional<std::string> InstructionFormatter::format(const Decoded &decoded, std::uint64_t address) const {
	std::vector<char> text(kFirstTextSize);
	while (text.size() <= kMaxTextSize) {
		const ZyanStatus status = ZydisFormatterFormatInstruction(
		    &formatter_, &decoded.instruction, decoded.operands, decoded.instruction.operand_count_visible, text.data(),
		    text.size(), address, const_cast<InstructionFormatter *>(this));
		if (ZYAN_SUCCESS(status)) {
			return std::string(text.data());
		}
		if (status != ZYAN_STATUS_INSUFFICIENT_BUFFER_SIZE) {
			return std::nullopt;
		}
		text.resize(text.size() * 2);
	}
	return std::nullopt;
}

std::string joined_names(std::vector<std::string> names) {
	std::sort(names.begin(), names.end());
	std::string joined;
	for (const auto &name : names) {
		joined += (joined.empty() ? "" : "|") + name;
	}
	return joined;
}

std::vector<EncodedNumber> encoded_numbers(const Decoded &decoded, std::uint64_t address) {
	const ZydisDecodedInstruction &instruction = decoded.instruction;
	std::vector<EncodedNumber> numbers;
	if (instruction.raw.disp.size != 0) {
		std::int64_t value = instruction.raw.disp.value;
		for (unsigned i = 0; i < instruction.operand_count; ++i) {
			const ZydisDecodedOperand &operand = decoded.operands[i];
			ZyanU64 target = 0;
			if (operand.type == ZYDIS_OPERAND_TYPE_MEMORY && operand.mem.base == ZYDIS_REGISTER_RIP &&
			    ZYAN_SUCCESS(ZydisCalcAbsoluteAddress(&instruction, &operand, address, &target))) {
				value = static_cast<std::int64_t>(target);
			}
		}
		numbers.push_back({instruction.raw.disp.offset, value});
	}
	for (const auto &imm : instruction.raw.imm) {
		if (imm.size != 0 && !imm.is_relative) {
			numbers.push_back({imm.offset, imm.is_signed ? imm.value.s : static_cast<std::int64_t>(imm.value.u)});
		}
	}
	return numbers;
}

} // namespace gamedata_recipes
