// Copyright 2026 ETF2L Contributors, davenonymous
//
// Byte signatures, which SourceMod finds Windows functions with: the bytes
// a function starts with, where a 0x2A byte ("*") stands for any byte.
// Reading them as SourceMod does, counting where one matches in a binary,
// and making one for an address.
//
// SourceMod searches the whole loaded image, and Windows loads a DLL at a
// random address: the bytes of absolute addresses differ from the file's.
// A signature must leave those out, as it must the distances to other
// functions, which change whenever anything between them does.
#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "gamedata_recipes/program.hpp"

namespace gamedata_recipes {

class SignatureError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

inline constexpr std::uint8_t kSignatureWildcard = 0x2a;

struct Signature {
	std::vector<std::uint8_t> bytes; // 0x2A matches any byte

	// "\x55\x8B\xEC\x2A", the way gamedata files write it.
	std::string text() const;

	// How many bytes are not wildcards.
	std::size_t fixed_count() const;
};

// Reads the value of a gamedata signature the way SourceMod does: "\xHH" is
// a byte, any other character stands for itself. Throws SignatureError when
// it is empty or names a symbol ("@...").
Signature parse_signature(const std::string &text);

// Every address where the signature matches in the binary's mapped bytes,
// in ascending order, at most limit of them.
std::vector<std::uint64_t> find_signature(const Binary &binary, const Signature &signature, std::size_t limit);

// Whether the signature, matched at the address, has a byte other than a
// wildcard on a place the loader relocates: it then only matches a DLL
// loaded at the address it was linked for.
bool covers_relocation(const Binary &binary, const Signature &signature, std::uint64_t address);

struct MadeSignature {
	Signature signature;
	// How often it matches: 1 when it is unique; more when the code from the
	// address to the end of its function is found elsewhere as well.
	std::size_t match_count;
};

// The shortest signature of whole instructions from the address on that
// matches nowhere else, with at least kMinFixedBytes bytes that are not
// wildcards when the function has that many. Relocated addresses, relative
// call and jump targets of four bytes and displacements relative to the
// instruction (64-bit) become wildcards. Throws SignatureError when the
// address is not the start of an instruction of a function.
MadeSignature make_signature(const Program &program, std::uint64_t address);

inline constexpr std::size_t kMinFixedBytes = 8;
inline constexpr std::size_t kMaxSignatureLength = 192;

} // namespace gamedata_recipes
