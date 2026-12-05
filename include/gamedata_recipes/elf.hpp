// Copyright 2026 ETF2L Contributors, davenonymous
//
// A read-only view of a 32-bit or 64-bit x86 ELF shared object: its symbols
// (.symtab and .dynsym, and the PLT stubs of imported functions), its bytes
// by virtual address, the pointer-sized relocations of its data and the
// relocations of call displacements in code built without -fPIC, which is all
// a vtable or a function body needs.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace gamedata_recipes {

class ElfError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

struct Symbol {
	std::string name;
	std::uint64_t address = 0;
	std::uint64_t size = 0;
	bool is_function = false;
};

// What a pointer-sized relocation stores at its place once the object is
// loaded: either an address inside the object or an undefined symbol.
struct RelocationTarget {
	std::optional<std::uint64_t> address;
	std::string undefined_symbol;
};

template <typename Traits> class ElfLoader;

class ElfImage {
public:
	// Throws ElfError when the bytes are not an x86 or x86-64 ELF object, or
	// when a table it needs lies outside the file or is malformed; otherwise
	// only std::bad_alloc, when its tables do not fit in memory.
	static ElfImage parse(std::vector<std::uint8_t> bytes);

	// Reads the file straight into the image's bytes and parses them. Throws
	// ElfError, naming the file, when it cannot be read or parse fails with
	// one; std::bad_alloc when the file does not fit in memory.
	static ElfImage read_file(const std::filesystem::path &path);

	bool is_64bit() const { return is_64bit_; }
	unsigned pointer_size() const { return is_64bit_ ? 8 : 4; }

	// The defined symbol of that name; thread-local and absolute symbols,
	// whose values are no addresses in the object, do not count. Throws
	// ElfError when there is none, or when several symbols of that name sit at
	// different addresses.
	const Symbol &symbol(const std::string &name) const;

	// The names of every defined symbol at that address (aliases included),
	// and the function's name for the PLT stub of an imported function.
	std::vector<std::string> names_at(std::uint64_t address) const;

	// The bytes of [address, address + size). Throws ElfError when the range
	// is not backed by file contents of a loaded segment.
	std::vector<std::uint8_t> bytes_at(std::uint64_t address, std::uint64_t size) const;

	// The symbol a pc-relative relocation at that address names: the target
	// of a call whose displacement starts there, in code built without -fPIC.
	const std::string *branch_target_at(std::uint64_t address) const;

	// The relocation that fills the pointer at that address, if there is one.
	const RelocationTarget *relocation_at(std::uint64_t address) const;

private:
	// A loaded segment's file contents, which lie within bytes_.
	struct Segment {
		std::uint64_t address;
		std::uint64_t file_offset;
		std::uint64_t file_size;
	};

	bool is_64bit_ = false;
	std::vector<std::uint8_t> bytes_;
	std::vector<Segment> segments_;
	std::multimap<std::string, Symbol> symbols_by_name_;
	std::multimap<std::uint64_t, std::string> names_by_address_;
	std::map<std::uint64_t, RelocationTarget> relocations_;
	std::map<std::uint64_t, std::string> branch_targets_;

	// Fills an image from its bytes (elf.cpp), checking every table it reads.
	template <typename Traits> friend class ElfLoader;

	std::uint64_t read_pointer(std::uint64_t address) const;
};

} // namespace gamedata_recipes
