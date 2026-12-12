// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/signature.hpp"

#include <algorithm>
#include <cctype>
#include <cinttypes>
#include <cstdio>
#include <cstring>

#include "instruction.hpp"

namespace gamedata_recipes {

namespace {

int hex_digit(char c) {
	if (c >= '0' && c <= '9') {
		return c - '0';
	}
	if (c >= 'a' && c <= 'f') {
		return c - 'a' + 10;
	}
	if (c >= 'A' && c <= 'F') {
		return c - 'A' + 10;
	}
	return -1;
}

bool matches_at(const std::uint8_t *data, const Signature &signature) {
	for (std::size_t i = 0; i < signature.bytes.size(); ++i) {
		if (signature.bytes[i] != kSignatureWildcard && signature.bytes[i] != data[i]) {
			return false;
		}
	}
	return true;
}

// The bytes of one instruction as a signature has them: every field that
// moves is a wildcard.
std::vector<std::uint8_t> signature_bytes(const Code &code, const InstructionAt &instruction) {
	std::vector<std::uint8_t> bytes(instruction.bytes, instruction.bytes + instruction.length());
	for (const AddressField &field : code.address_fields(instruction)) {
		if (field.moves) {
			std::fill(bytes.begin() + field.offset, bytes.begin() + field.offset + field.size, kSignatureWildcard);
		}
	}
	return bytes;
}

} // namespace

std::string Signature::text() const {
	std::string result;
	char escaped[8];
	for (const std::uint8_t byte : bytes) {
		std::snprintf(escaped, sizeof(escaped), "\\x%02X", byte);
		result += escaped;
	}
	return result;
}

std::size_t Signature::fixed_count() const {
	return static_cast<std::size_t>(
	    std::count_if(bytes.begin(), bytes.end(), [](std::uint8_t byte) { return byte != kSignatureWildcard; }));
}

Signature parse_signature(const std::string &text) {
	if (text.empty()) {
		throw SignatureError("the signature is empty");
	}
	if (text[0] == '@') {
		throw SignatureError("\"" + text + "\" names a symbol, not bytes");
	}
	Signature signature;
	for (std::size_t i = 0; i < text.size(); ++i) {
		const bool is_escape = text[i] == '\\' && i + 3 < text.size() && text[i + 1] == 'x' &&
		                       hex_digit(text[i + 2]) >= 0 && hex_digit(text[i + 3]) >= 0;
		if (is_escape) {
			signature.bytes.push_back(static_cast<std::uint8_t>(hex_digit(text[i + 2]) * 16 + hex_digit(text[i + 3])));
			i += 3;
		} else {
			signature.bytes.push_back(static_cast<std::uint8_t>(text[i]));
		}
	}
	return signature;
}

std::vector<std::uint64_t> find_signature(const Binary &binary, const Signature &signature, std::size_t limit) {
	std::vector<std::uint64_t> found;
	const std::size_t length = signature.bytes.size();
	// The search steps from one occurrence of the first fixed byte to the
	// next.
	const auto anchor = std::find_if(signature.bytes.begin(), signature.bytes.end(),
	                                 [](std::uint8_t byte) { return byte != kSignatureWildcard; });
	if (length == 0 || anchor == signature.bytes.end()) {
		return found;
	}
	const std::size_t anchor_offset = static_cast<std::size_t>(anchor - signature.bytes.begin());
	for (const auto &range : binary.ranges()) {
		if (range.size < length) {
			continue;
		}
		const std::uint8_t *end = range.data + (range.size - length) + anchor_offset + 1;
		for (const std::uint8_t *at = range.data + anchor_offset; at < end; ++at) {
			at = static_cast<const std::uint8_t *>(std::memchr(at, *anchor, static_cast<std::size_t>(end - at)));
			if (at == nullptr) {
				break;
			}
			if (matches_at(at - anchor_offset, signature)) {
				found.push_back(range.address + static_cast<std::uint64_t>(at - anchor_offset - range.data));
				if (found.size() == limit) {
					return found;
				}
			}
		}
	}
	return found;
}

bool covers_relocation(const Binary &binary, const Signature &signature, std::uint64_t address) {
	// A relocated pointer starts up to a pointer's size before the byte.
	const unsigned pointer_size = binary.pointer_size();
	for (std::size_t i = 0; i < signature.bytes.size(); ++i) {
		if (signature.bytes[i] == kSignatureWildcard) {
			continue;
		}
		for (unsigned back = 0; back < pointer_size; ++back) {
			if (binary.is_relocated(address + i - back)) {
				return true;
			}
		}
	}
	return false;
}

MadeSignature make_signature(const Program &program, std::uint64_t address) {
	const Binary &binary = program.binary();
	const Function *function = program.function_containing(address);
	char where[32];
	std::snprintf(where, sizeof(where), "%" PRIx64, address);
	if (function == nullptr) {
		throw SignatureError(std::string("no function holds the address ") + where);
	}
	const std::vector<std::uint64_t> instructions = program.instructions_of(*function);
	auto next = std::lower_bound(instructions.begin(), instructions.end(), address);
	if (next == instructions.end() || *next != address) {
		throw SignatureError(std::string(where) + " is not the start of an instruction of " +
		                     program.label_of(*function));
	}
	const Code code(binary);
	Signature signature;
	std::size_t match_count = 0;
	// Instructions are added while they follow each other without a gap.
	for (std::uint64_t at = address; next != instructions.end() && *next == at; ++next) {
		const auto instruction = code.decode(at, function->end);
		if (!instruction) {
			break;
		}
		const auto bytes = signature_bytes(code, *instruction);
		if (signature.bytes.size() + bytes.size() > kMaxSignatureLength) {
			break;
		}
		signature.bytes.insert(signature.bytes.end(), bytes.begin(), bytes.end());
		at += instruction->length();
		if (signature.fixed_count() == 0) {
			continue;
		}
		match_count = find_signature(binary, signature, 2).size();
		if (match_count == 1 && signature.fixed_count() >= kMinFixedBytes) {
			break;
		}
	}
	if (signature.fixed_count() == 0) {
		throw SignatureError(std::string("the code at ") + where + " has no bytes a signature can hold");
	}
	while (signature.bytes.back() == kSignatureWildcard) {
		signature.bytes.pop_back();
	}
	match_count = find_signature(binary, signature, 16).size();
	return {std::move(signature), match_count};
}

} // namespace gamedata_recipes
