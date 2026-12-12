// Copyright 2026 ETF2L Contributors, davenonymous
//
// A read-only view of a 32-bit or 64-bit x86 Windows DLL (PE32, PE32+): its
// sections by virtual address, the names of its imports and exports, the
// places its base relocations fill and, on 64-bit, the function table of
// its exception directory. Windows binaries carry no symbols, so this is
// all there is to find functions with.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace gamedata_recipes {

class PeError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

// A section as it is mapped: file contents for the first file_size bytes of
// its size, zeros after.
struct PeSection {
	std::string name;
	std::uint64_t address;
	std::uint64_t size;
	std::uint64_t file_offset;
	std::uint64_t file_size; // at most size
	bool executable;
	bool writable;
};

// An entry of the 64-bit function table: the code of [begin, end). A
// function whose unwind information is split has one entry per part;
// parent is the begin of the part the others chain to, and begin itself
// for that part.
struct RuntimeFunction {
	std::uint64_t begin;
	std::uint64_t end;
	std::uint64_t parent;
};

class PeImage {
public:
	// Throws PeError when the bytes are not an x86 or x86-64 PE image or a
	// table it reads lies outside the file.
	static PeImage parse(std::vector<std::uint8_t> bytes);

	// Reads and parses the file. Throws PeError, naming the file.
	static PeImage read_file(const std::filesystem::path &path);

	bool is_64bit() const { return is_64bit_; }
	unsigned pointer_size() const { return is_64bit_ ? 8 : 4; }
	std::uint64_t image_base() const { return image_base_; }

	const std::vector<PeSection> &sections() const { return sections_; }

	// The bytes of [address, address + size) where they stand in the image,
	// or nullptr when the range is not within the file contents of one
	// section. The pointer lives as long as the image.
	const std::uint8_t *data_at(std::uint64_t address, std::uint64_t size) const;

	// The names of what is at that address: the imported function whose
	// address the loader stores there (a slot of the import address table),
	// the exports that start there.
	std::vector<std::string> names_at(std::uint64_t address) const;

	// The addresses of every exported function.
	std::vector<std::uint64_t> exports() const;

	// Whether a base relocation fills the pointer at that address: the place
	// holds an absolute address that moves with the image.
	bool is_relocated(std::uint64_t address) const;

	// Every place a base relocation fills, in ascending order.
	const std::vector<std::uint64_t> &relocation_sites() const { return relocation_sites_; }

	// The function table of a 64-bit image, by begin; empty on 32-bit.
	const std::vector<RuntimeFunction> &runtime_functions() const { return runtime_functions_; }

private:
	bool is_64bit_ = false;
	std::uint64_t image_base_ = 0;
	std::vector<std::uint8_t> bytes_;
	std::vector<PeSection> sections_;
	std::multimap<std::uint64_t, std::string> names_by_address_;
	std::vector<std::uint64_t> export_addresses_;
	std::vector<std::uint64_t> relocation_sites_;
	std::vector<RuntimeFunction> runtime_functions_;

	friend class PeLoader;
};

} // namespace gamedata_recipes
