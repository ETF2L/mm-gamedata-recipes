// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/pe.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>

namespace gamedata_recipes {

namespace {

constexpr std::uint16_t kMachineI386 = 0x14c;
constexpr std::uint16_t kMachineAmd64 = 0x8664;
constexpr std::uint16_t kMagicPe32 = 0x10b;
constexpr std::uint16_t kMagicPe32Plus = 0x20b;
constexpr std::uint32_t kSectionExecutable = 0x20000000;
constexpr std::uint32_t kSectionWritable = 0x80000000;

// The data directories this reader uses, by index.
constexpr unsigned kDirectoryExport = 0;
constexpr unsigned kDirectoryImport = 1;
constexpr unsigned kDirectoryException = 3;
constexpr unsigned kDirectoryRelocation = 5;

constexpr unsigned kRelocationHighLow = 3;
constexpr unsigned kRelocationDir64 = 10;
constexpr std::uint8_t kUnwindChainInfo = 4;

struct Directory {
	std::uint32_t rva = 0;
	std::uint32_t size = 0;
};

} // namespace

// Reads an image's tables into it. Everything is read through checked
// accessors: a table that leaves the file fails the load.
class PeLoader {
public:
	explicit PeLoader(PeImage &image) : image_(image), bytes_(image.bytes_) {}

	void load() {
		if (u16(0) != 0x5a4d) {
			throw PeError("not a PE file");
		}
		const std::uint64_t nt = u32(0x3c);
		if (u32(nt) != 0x00004550) {
			throw PeError("not a PE file");
		}
		const std::uint16_t machine = u16(nt + 4);
		const unsigned section_count = u16(nt + 6);
		const std::uint64_t optional = nt + 24;
		const std::uint16_t magic = u16(optional);
		const bool is_pe32 = machine == kMachineI386 && magic == kMagicPe32;
		const bool is_pe32_plus = machine == kMachineAmd64 && magic == kMagicPe32Plus;
		if (!is_pe32 && !is_pe32_plus) {
			throw PeError("not an x86 or x86-64 PE image");
		}
		image_.is_64bit_ = is_pe32_plus;
		image_.image_base_ = is_pe32_plus ? u64(optional + 24) : u32(optional + 28);
		const std::uint64_t directory_count_at = optional + (is_pe32_plus ? 108 : 92);
		const unsigned directory_count = u32(directory_count_at);
		for (unsigned i = 0; i < directory_count && i < 16; ++i) {
			directories_[i] = {u32(directory_count_at + 4 + i * 8), u32(directory_count_at + 8 + i * 8)};
		}
		load_sections(optional + u16(nt + 20), section_count);
		load_exports();
		load_imports();
		load_relocations();
		if (is_pe32_plus) {
			load_runtime_functions();
		}
	}

private:
	PeImage &image_;
	const std::vector<std::uint8_t> &bytes_;
	Directory directories_[16];

	template <typename T> T read(std::uint64_t offset) const {
		if (offset > bytes_.size() || bytes_.size() - offset < sizeof(T)) {
			throw PeError("truncated PE file: a value at offset " + std::to_string(offset) + " ends past the file");
		}
		T value;
		std::memcpy(&value, bytes_.data() + offset, sizeof(T));
		return value;
	}
	std::uint16_t u16(std::uint64_t offset) const { return read<std::uint16_t>(offset); }
	std::uint32_t u32(std::uint64_t offset) const { return read<std::uint32_t>(offset); }
	std::uint64_t u64(std::uint64_t offset) const { return read<std::uint64_t>(offset); }

	void load_sections(std::uint64_t table, unsigned count) {
		for (unsigned i = 0; i < count; ++i) {
			const std::uint64_t at = table + std::uint64_t{i} * 40;
			char name[9] = {};
			for (unsigned c = 0; c < 8; ++c) {
				name[c] = static_cast<char>(read<std::uint8_t>(at + c));
			}
			const std::uint32_t virtual_size = u32(at + 8);
			const std::uint32_t raw_size = u32(at + 16);
			const std::uint32_t raw_offset = u32(at + 20);
			const std::uint32_t characteristics = u32(at + 36);
			const std::uint64_t size = virtual_size != 0 ? virtual_size : raw_size;
			const std::uint64_t file_size = std::min<std::uint64_t>(raw_size, size);
			if (raw_offset > bytes_.size() || file_size > bytes_.size() - raw_offset) {
				throw PeError("truncated PE file: section " + std::string(name) + " ends past the file");
			}
			image_.sections_.push_back({name, image_.image_base_ + u32(at + 12), size, raw_offset, file_size,
			                            (characteristics & kSectionExecutable) != 0,
			                            (characteristics & kSectionWritable) != 0});
		}
	}

	// The file offset of an address relative to the image base. Throws
	// PeError when no section's file contents hold it.
	std::uint64_t offset_of(std::uint64_t rva) const {
		const std::uint64_t address = image_.image_base_ + rva;
		for (const auto &section : image_.sections_) {
			if (address >= section.address && address - section.address < section.file_size) {
				return section.file_offset + (address - section.address);
			}
		}
		throw PeError("a table points outside the file contents (RVA " + std::to_string(rva) + ")");
	}

	std::string string_at(std::uint32_t rva) const {
		std::string text;
		for (std::uint64_t at = offset_of(rva); at < bytes_.size() && bytes_[at] != 0; ++at) {
			text += static_cast<char>(bytes_[at]);
		}
		return text;
	}

	void load_exports() {
		const Directory directory = directories_[kDirectoryExport];
		if (directory.rva == 0 || directory.size == 0) {
			return;
		}
		const std::uint64_t at = offset_of(directory.rva);
		const std::uint32_t function_count = u32(at + 20);
		const std::uint32_t name_count = u32(at + 24);
		const std::uint32_t functions = u32(at + 28);
		const std::uint32_t names = u32(at + 32);
		const std::uint32_t ordinals = u32(at + 36);
		// An export whose address lies within the export directory forwards to
		// another DLL: it is no function of this image.
		const auto is_forwarder = [&](std::uint32_t rva) {
			return rva >= directory.rva && rva - directory.rva < directory.size;
		};
		for (std::uint32_t i = 0; i < function_count; ++i) {
			const std::uint32_t rva = u32(offset_of(functions) + std::uint64_t{i} * 4);
			if (rva != 0 && !is_forwarder(rva)) {
				image_.export_addresses_.push_back(image_.image_base_ + rva);
			}
		}
		for (std::uint32_t i = 0; i < name_count; ++i) {
			const std::uint32_t ordinal = u16(offset_of(ordinals) + std::uint64_t{i} * 2);
			if (ordinal >= function_count) {
				throw PeError("an export name has an ordinal past the export table");
			}
			const std::uint32_t rva = u32(offset_of(functions) + std::uint64_t{ordinal} * 4);
			if (rva != 0 && !is_forwarder(rva)) {
				image_.names_by_address_.emplace(image_.image_base_ + rva,
				                                 string_at(u32(offset_of(names) + std::uint64_t{i} * 4)));
			}
		}
	}

	void load_imports() {
		const Directory directory = directories_[kDirectoryImport];
		if (directory.rva == 0 || directory.size == 0) {
			return;
		}
		const unsigned pointer_size = image_.pointer_size();
		const std::uint64_t ordinal_flag = std::uint64_t{1} << (pointer_size * 8 - 1);
		for (std::uint64_t at = offset_of(directory.rva);; at += 20) {
			const std::uint32_t lookup_table = u32(at);
			const std::uint32_t name = u32(at + 12);
			const std::uint32_t address_table = u32(at + 16);
			if (name == 0 && address_table == 0) {
				return;
			}
			const std::string dll = string_at(name);
			// The lookup table names the functions; an image bound without one
			// names them in the address table itself.
			const std::uint32_t names = lookup_table != 0 ? lookup_table : address_table;
			for (std::uint32_t i = 0;; ++i) {
				const std::uint64_t entry_at = offset_of(names) + std::uint64_t{i} * pointer_size;
				const std::uint64_t entry = pointer_size == 8 ? u64(entry_at) : u32(entry_at);
				if (entry == 0) {
					break;
				}
				const std::string function = (entry & ordinal_flag) != 0
				                                 ? dll + "#" + std::to_string(entry & 0xffff)
				                                 : string_at(static_cast<std::uint32_t>(entry) + 2);
				image_.names_by_address_.emplace(image_.image_base_ + address_table + std::uint64_t{i} * pointer_size,
				                                 function);
			}
		}
	}

	void load_relocations() {
		const Directory directory = directories_[kDirectoryRelocation];
		if (directory.rva == 0 || directory.size == 0) {
			return;
		}
		const std::uint64_t start = offset_of(directory.rva);
		std::uint64_t at = start;
		while (at - start + 8 <= directory.size) {
			const std::uint32_t page = u32(at);
			const std::uint32_t block_size = u32(at + 4);
			if (block_size < 8 || block_size > directory.size - (at - start)) {
				break;
			}
			for (std::uint64_t entry_at = at + 8; entry_at + 2 <= at + block_size; entry_at += 2) {
				const std::uint16_t entry = u16(entry_at);
				const unsigned type = entry >> 12;
				if (type == kRelocationHighLow || type == kRelocationDir64) {
					image_.relocation_sites_.push_back(image_.image_base_ + page + (entry & 0xfff));
				}
			}
			at += block_size;
		}
		std::sort(image_.relocation_sites_.begin(), image_.relocation_sites_.end());
	}

	// The begin of the part a chained part belongs to, following the chain
	// to its head.
	std::uint64_t chain_head(std::uint32_t begin, std::uint32_t unwind) const {
		for (unsigned depth = 0; depth < 16; ++depth) {
			const std::uint64_t at = offset_of(unwind);
			const std::uint8_t flags = read<std::uint8_t>(at) >> 3;
			if ((flags & kUnwindChainInfo) == 0) {
				return begin;
			}
			const unsigned code_count = read<std::uint8_t>(at + 2);
			const std::uint64_t chained = at + 4 + std::uint64_t{(code_count + 1u) & ~1u} * 2;
			begin = u32(chained);
			unwind = u32(chained + 8);
		}
		return begin;
	}

	void load_runtime_functions() {
		const Directory directory = directories_[kDirectoryException];
		if (directory.rva == 0 || directory.size == 0) {
			return;
		}
		const std::uint64_t table = offset_of(directory.rva);
		for (std::uint64_t i = 0; i < directory.size / 12; ++i) {
			const std::uint32_t begin = u32(table + i * 12);
			const std::uint32_t end = u32(table + i * 12 + 4);
			const std::uint32_t unwind = u32(table + i * 12 + 8);
			if (begin == 0 || end <= begin) {
				continue;
			}
			image_.runtime_functions_.push_back({image_.image_base_ + begin, image_.image_base_ + end,
			                                     image_.image_base_ + chain_head(begin, unwind)});
		}
		std::sort(image_.runtime_functions_.begin(), image_.runtime_functions_.end(),
		          [](const RuntimeFunction &a, const RuntimeFunction &b) { return a.begin < b.begin; });
	}
};

PeImage PeImage::parse(std::vector<std::uint8_t> bytes) {
	PeImage image;
	image.bytes_ = std::move(bytes);
	PeLoader(image).load();
	return image;
}

PeImage PeImage::read_file(const std::filesystem::path &path) {
	std::error_code error_code;
	if (!std::filesystem::is_regular_file(path, error_code)) {
		throw PeError(path.string() + " is not a file");
	}
	std::ifstream in(path, std::ios::binary | std::ios::ate);
	const std::streamoff size = in ? static_cast<std::streamoff>(in.tellg()) : -1;
	if (size < 0) {
		throw PeError("cannot read " + path.string());
	}
	std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
	in.seekg(0);
	if (!in.read(reinterpret_cast<char *>(bytes.data()), size)) {
		throw PeError("cannot read " + path.string());
	}
	try {
		return parse(std::move(bytes));
	} catch (const PeError &error) {
		throw PeError(path.string() + ": " + error.what());
	}
}

const std::uint8_t *PeImage::data_at(std::uint64_t address, std::uint64_t size) const {
	for (const auto &section : sections_) {
		if (address < section.address) {
			continue;
		}
		const std::uint64_t offset = address - section.address;
		if (offset > section.file_size || size > section.file_size - offset) {
			continue;
		}
		return bytes_.data() + section.file_offset + offset;
	}
	return nullptr;
}

std::vector<std::string> PeImage::names_at(std::uint64_t address) const {
	std::vector<std::string> names;
	const auto [first, last] = names_by_address_.equal_range(address);
	for (auto it = first; it != last; ++it) {
		names.push_back(it->second);
	}
	return names;
}

std::vector<std::uint64_t> PeImage::exports() const {
	return export_addresses_;
}

bool PeImage::is_relocated(std::uint64_t address) const {
	return std::binary_search(relocation_sites_.begin(), relocation_sites_.end(), address);
}

} // namespace gamedata_recipes
