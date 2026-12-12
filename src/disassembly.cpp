// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/disassembly.hpp"

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <stdexcept>
#include <utility>

#include "formatter.hpp"

namespace gamedata_recipes {

FunctionListing FunctionListing::disassemble(const ElfImage &image, const std::string &function) {
	const Symbol &symbol = image.symbol(function);
	if (!symbol.is_function || symbol.size == 0) {
		throw DisassemblyError(function + " is not a function with a size");
	}
	const auto code = image.bytes_at(symbol.address, symbol.size);
	const Decoder decoder(image.is_64bit());
	// An address shows the names of the symbols there. A branch whose
	// displacement the loader fills (code built without -fPIC) shows the
	// symbol of that relocation.
	const InstructionFormatter formatter([&image](const AddressInText &field) -> std::string {
		if (field.is_immediate) {
			return {};
		}
		if (const BranchRelocation *relocation = image.branch_target_at(field.field_address)) {
			return relocation->symbol;
		}
		return joined_names(image.names_at(field.address));
	});

	std::vector<Instruction> instructions;
	std::size_t offset = 0;
	while (offset < code.size()) {
		Decoded decoded;
		if (!decoder.decode(code.data() + offset, code.size() - offset, decoded)) {
			throw DisassemblyError("cannot decode " + function + " at offset " + std::to_string(offset));
		}
		const std::uint64_t address = symbol.address + offset;
		auto text = formatter.format(decoded, address);
		if (!text) {
			throw DisassemblyError("cannot format " + function + " at offset " + std::to_string(offset));
		}
		instructions.push_back(
		    {offset, decoded.instruction.length, std::move(*text), encoded_numbers(decoded, address)});
		offset += decoded.instruction.length;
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
