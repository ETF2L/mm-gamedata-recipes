// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/disassembly.hpp"

#include <Zydis/Zydis.h>

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <utility>

namespace gamedata_recipes {

namespace {

std::vector<EncodedNumber> encoded_numbers(const ZydisDecodedInstruction &instruction) {
	std::vector<EncodedNumber> numbers;
	if (instruction.raw.disp.size != 0) {
		numbers.push_back({instruction.raw.disp.offset, instruction.raw.disp.value});
	}
	for (const auto &imm : instruction.raw.imm) {
		if (imm.size == 0 || imm.is_relative) {
			continue;
		}
		numbers.push_back(
		    {imm.offset, imm.is_signed ? imm.value.s : static_cast<std::int64_t>(imm.value.u)});
	}
	return numbers;
}

// What the formatter's address hook needs, handed to it as user data.
struct FormatterData {
	const ElfImage &image;
	ZydisFormatterFunc print_address_absolute_default; // the hook it replaced
};

ZyanStatus append_symbol(ZydisFormatterBuffer *buffer, const std::string &name) {
	ZYAN_CHECK(ZydisFormatterBufferAppend(buffer, ZYDIS_TOKEN_SYMBOL));
	ZyanString *string = nullptr;
	ZYAN_CHECK(ZydisFormatterBufferGetString(buffer, &string));
	ZyanStringView view;
	ZYAN_CHECK(ZyanStringViewInsideBuffer(&view, name.c_str()));
	return ZyanStringAppend(string, &view);
}

// Prints an absolute address (call and jump targets, rip-relative operands)
// as the names of the symbols there, when there are any. A branch whose
// displacement the loader fills (code built without -fPIC) shows the symbol
// of that relocation.
ZyanStatus print_address_as_symbol(const ZydisFormatter *formatter, ZydisFormatterBuffer *buffer,
                                   ZydisFormatterContext *context) {
	const auto &data = *static_cast<const FormatterData *>(context->user_data);
	const ElfImage &image = data.image;
	const ZydisDecodedOperand &operand = *context->operand;
	if (operand.type == ZYDIS_OPERAND_TYPE_IMMEDIATE && operand.imm.is_relative) {
		const auto displacement = context->runtime_address + context->instruction->raw.imm[0].offset;
		if (const std::string *target = image.branch_target_at(displacement)) {
			return append_symbol(buffer, *target);
		}
	}
	ZyanU64 address = 0;
	ZYAN_CHECK(ZydisCalcAbsoluteAddress(context->instruction, context->operand, context->runtime_address, &address));
	auto names = image.names_at(address);
	if (names.empty()) {
		return data.print_address_absolute_default(formatter, buffer, context);
	}
	std::sort(names.begin(), names.end());
	std::string joined;
	for (const auto &name : names) {
		joined += (joined.empty() ? "" : "|") + name;
	}
	return append_symbol(buffer, joined);
}

// The instruction in Intel syntax, in a buffer that grows until the text
// fits (an address with many aliases makes a long operand). None when Zydis
// cannot format it.
std::optional<std::string> format_instruction(const ZydisFormatter &formatter,
                                              const ZydisDecodedInstruction &instruction,
                                              const ZydisDecodedOperand *operands, std::uint64_t address,
                                              FormatterData &data) {
	constexpr std::size_t kMaxTextSize = 1 << 20;
	std::vector<char> text(256);
	while (text.size() <= kMaxTextSize) {
		const ZyanStatus status =
		    ZydisFormatterFormatInstruction(&formatter, &instruction, operands, instruction.operand_count_visible,
		                                    text.data(), text.size(), address, &data);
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

} // namespace

FunctionListing FunctionListing::disassemble(const ElfImage &image, const std::string &function) {
	const Symbol &symbol = image.symbol(function);
	if (!symbol.is_function || symbol.size == 0) {
		throw DisassemblyError(function + " is not a function with a size");
	}
	const auto code = image.bytes_at(symbol.address, symbol.size);

	ZydisDecoder decoder;
	ZydisDecoderInit(&decoder, image.is_64bit() ? ZYDIS_MACHINE_MODE_LONG_64 : ZYDIS_MACHINE_MODE_LEGACY_32,
	                 image.is_64bit() ? ZYDIS_STACK_WIDTH_64 : ZYDIS_STACK_WIDTH_32);
	ZydisFormatter formatter;
	ZydisFormatterInit(&formatter, ZYDIS_FORMATTER_STYLE_INTEL);
	ZydisFormatterSetProperty(&formatter, ZYDIS_FORMATTER_PROP_HEX_UPPERCASE, ZYAN_FALSE);
	ZydisFormatterSetProperty(&formatter, ZYDIS_FORMATTER_PROP_DISP_PADDING, ZYDIS_PADDING_DISABLED);
	ZydisFormatterSetProperty(&formatter, ZYDIS_FORMATTER_PROP_IMM_PADDING, ZYDIS_PADDING_DISABLED);
	// Zydis swaps the hook in and hands back the default it replaced.
	ZydisFormatterFunc hook = &print_address_as_symbol;
	const void *hook_slot = nullptr;
	std::memcpy(&hook_slot, &hook, sizeof(hook));
	ZydisFormatterSetHook(&formatter, ZYDIS_FORMATTER_FUNC_PRINT_ADDRESS_ABS, &hook_slot);
	FormatterData data{image, nullptr};
	std::memcpy(&data.print_address_absolute_default, &hook_slot, sizeof(hook));

	std::vector<Instruction> instructions;
	std::size_t offset = 0;
	while (offset < code.size()) {
		ZydisDecodedInstruction instruction;
		ZydisDecodedOperand operands[ZYDIS_MAX_OPERAND_COUNT];
		if (!ZYAN_SUCCESS(ZydisDecoderDecodeFull(&decoder, code.data() + offset, code.size() - offset, &instruction,
		                                         operands))) {
			throw DisassemblyError("cannot decode " + function + " at offset " + std::to_string(offset));
		}
		auto text = format_instruction(formatter, instruction, operands, symbol.address + offset, data);
		if (!text) {
			throw DisassemblyError("cannot format " + function + " at offset " + std::to_string(offset));
		}
		instructions.push_back({offset, instruction.length, std::move(*text), encoded_numbers(instruction)});
		offset += instruction.length;
	}
	return FunctionListing(function, symbol.address, std::move(instructions));
}

FunctionListing::FunctionListing(std::string function, std::uint64_t address, std::vector<Instruction> instructions)
    : function_(std::move(function)), address_(address), instructions_(std::move(instructions)) {
	for (const auto &instruction : instructions_) {
		if (instruction.position != size_) {
			throw std::invalid_argument("the instruction at " + std::to_string(instruction.position) + " of " +
			                            function_ + " does not follow the one before, which ends at " +
			                            std::to_string(size_));
		}
		size_ += instruction.length;
		line_starts_.push_back(text_.size());
		text_ += instruction.text + "\n";
	}
}

const Instruction &FunctionListing::instruction_at(std::size_t text_offset) const {
	if (text_offset >= text_.size()) {
		throw std::out_of_range("offset " + std::to_string(text_offset) + " is outside the listing of " + function_);
	}
	const auto line = std::upper_bound(line_starts_.begin(), line_starts_.end(), text_offset) - line_starts_.begin() - 1;
	return instructions_[static_cast<std::size_t>(line)];
}

bool FunctionListing::is_instruction_boundary(std::uint64_t position) const {
	if (position == size_) {
		return true;
	}
	const auto starting_there = std::lower_bound(
	    instructions_.begin(), instructions_.end(), position,
	    [](const Instruction &instruction, std::uint64_t at) { return instruction.position < at; });
	return starting_there != instructions_.end() && starting_there->position == position;
}

std::vector<std::string> FunctionListing::printable_lines() const {
	std::vector<std::string> lines;
	for (const auto &instruction : instructions_) {
		char prefix[32];
		std::snprintf(prefix, sizeof(prefix), "%" PRIx64 "  ", address_ + instruction.position);
		lines.push_back(prefix + instruction.text);
	}
	return lines;
}

} // namespace gamedata_recipes
