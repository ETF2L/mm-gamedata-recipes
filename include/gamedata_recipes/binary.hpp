// Copyright 2026 ETF2L Contributors, davenonymous
//
// One view of a server binary of either system, a Linux shared object (ELF)
// or a Windows DLL (PE), for the code that compares the two: its mapped
// bytes, what its pointers hold once loaded and the names it has for
// addresses.
#pragma once

#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "gamedata_recipes/elf.hpp"
#include "gamedata_recipes/pe.hpp"

namespace gamedata_recipes {

class BinaryError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

// File contents mapped at an address.
struct MappedRange {
	std::uint64_t address;
	std::uint64_t size;
	const std::uint8_t *data;
	bool executable;
	bool writable;

	bool contains(std::uint64_t at) const { return at >= address && at - address < size; }
};

class Binary {
public:
	// Reads an ELF or a PE file. Throws BinaryError, naming the file, when it
	// is neither or cannot be read.
	static Binary read_file(const std::filesystem::path &path);

	explicit Binary(ElfImage image);
	explicit Binary(PeImage image);

	bool is_windows() const { return pe_ != nullptr; }
	bool is_64bit() const { return is_64bit_; }
	unsigned pointer_size() const { return is_64bit_ ? 8 : 4; }

	// The image behind the view; nullptr when it is of the other kind. For
	// the code that reads what only one format has (program.cpp,
	// classes.cpp); everything else asks the view.
	const ElfImage *elf() const { return elf_.get(); }
	const PeImage *pe() const { return pe_.get(); }

	// The defined symbols of that name, one per address, in ascending order
	// of address; empty for a Windows binary, which names no symbols.
	std::vector<Symbol> symbols_named(const std::string &name) const;

	// The mapped file contents, in ascending order of address.
	const std::vector<MappedRange> &ranges() const { return ranges_; }

	// The range that holds the address, or nullptr.
	const MappedRange *range_at(std::uint64_t address) const;

	// The bytes of [address, address + size), or nullptr when one range does
	// not hold them all.
	const std::uint8_t *data_at(std::uint64_t address, std::uint64_t size) const;

	bool is_executable(std::uint64_t address) const;

	// The little-endian number of that many bytes (1 to 8) at the address,
	// none when it is not mapped.
	std::optional<std::uint64_t> read_number(std::uint64_t address, unsigned size) const;

	// The address the pointer at that place holds once the binary is loaded
	// at the base it was linked for; none when the place is not mapped or
	// holds an imported symbol.
	std::optional<std::uint64_t> pointer_at(std::uint64_t address) const;

	// The imported symbol the pointer at that place holds once loaded (ELF);
	// empty when it holds none.
	std::string imported_symbol_at(std::uint64_t address) const;

	// Whether the loader fills the pointer at that place (a relocation).
	bool is_relocated(std::uint64_t address) const;

	// The relocation that fills the distance of a call or jump whose four
	// bytes start at that address (ELF code built without -fPIC); nullptr
	// when none does, and always on Windows.
	const BranchRelocation *branch_relocation_at(std::uint64_t field_address) const;

	// Every name the binary has for the address: symbols (ELF), imports and
	// exports (PE).
	std::vector<std::string> names_at(std::uint64_t address) const;

	// The printable text (ASCII, tabs and line breaks) of at least min_length
	// characters that starts at the address in read-only data and ends in a
	// zero byte; none when there is no such text.
	std::optional<std::string> string_at(std::uint64_t address, std::size_t min_length = 1) const;

	// Visits every text of at least min_length characters (and at least one)
	// that string_at gives, in ascending order of address, but none that
	// starts inside a text it visited; stops when visit returns false. Each
	// byte is read once.
	void for_each_text(std::size_t min_length,
	                   const std::function<bool(std::uint64_t address, const std::string &text)> &visit) const;

private:
	std::unique_ptr<const ElfImage> elf_;
	std::unique_ptr<const PeImage> pe_;
	bool is_64bit_ = false;
	std::vector<MappedRange> ranges_;
};

// "\x55\x8B" style text is for signatures; this is for people: the text in
// double quotes with line breaks, tabs, quotes and backslashes escaped, cut
// after max_length characters with "..." appended.
std::string quoted_text(const std::string &text, std::size_t max_length = 80);

// An address or a size for people: "0x" and lowercase hex digits.
inline std::string hex(std::uint64_t value) {
	char text[32];
	std::snprintf(text, sizeof(text), "0x%" PRIx64, value);
	return text;
}

} // namespace gamedata_recipes
