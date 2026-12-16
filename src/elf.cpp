// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/elf.hpp"

#include <elf.h>

#include <cstring>
#include <fstream>
#include <optional>
#include <set>

namespace gamedata_recipes {

namespace {

struct Elf32Traits {
	using Ehdr = Elf32_Ehdr;
	using Phdr = Elf32_Phdr;
	using Shdr = Elf32_Shdr;
	using Sym = Elf32_Sym;
	using Rel = Elf32_Rel;
	using Rela = Elf32_Rela;
	static constexpr unsigned char elf_class = ELFCLASS32;
	static constexpr std::uint16_t machine = EM_386;
	static constexpr std::uint32_t pointer_relocation = R_386_32;
	static constexpr std::uint32_t relative_relocation = R_386_RELATIVE;
	static constexpr std::uint32_t jump_slot_relocation = R_386_JMP_SLOT;
	static constexpr std::uint32_t got_relocation = R_386_GLOB_DAT;
	static constexpr std::uint32_t pc_relocation = R_386_PC32;
	static constexpr std::uint32_t plt_relocation = R_386_PLT32;
	static std::uint32_t symbol_of(std::uint32_t info) { return ELF32_R_SYM(info); }
	static std::uint32_t type_of(std::uint32_t info) { return ELF32_R_TYPE(info); }
	static unsigned symbol_type(unsigned char info) { return ELF32_ST_TYPE(info); }
};

struct Elf64Traits {
	using Ehdr = Elf64_Ehdr;
	using Phdr = Elf64_Phdr;
	using Shdr = Elf64_Shdr;
	using Sym = Elf64_Sym;
	using Rel = Elf64_Rel;
	using Rela = Elf64_Rela;
	static constexpr unsigned char elf_class = ELFCLASS64;
	static constexpr std::uint16_t machine = EM_X86_64;
	static constexpr std::uint32_t pointer_relocation = R_X86_64_64;
	static constexpr std::uint32_t relative_relocation = R_X86_64_RELATIVE;
	static constexpr std::uint32_t jump_slot_relocation = R_X86_64_JUMP_SLOT;
	static constexpr std::uint32_t got_relocation = R_X86_64_GLOB_DAT;
	static constexpr std::uint32_t pc_relocation = R_X86_64_PC32;
	static constexpr std::uint32_t plt_relocation = R_X86_64_PLT32;
	static std::uint32_t symbol_of(std::uint64_t info) { return ELF64_R_SYM(info); }
	static std::uint32_t type_of(std::uint64_t info) { return ELF64_R_TYPE(info); }
	static unsigned symbol_type(unsigned char info) { return ELF64_ST_TYPE(info); }
};

template <typename T> T read_struct(const std::vector<std::uint8_t> &bytes, std::uint64_t offset) {
	if (offset > bytes.size() || bytes.size() - offset < sizeof(T)) {
		throw ElfError("truncated ELF file: a structure at offset " + std::to_string(offset) + " ends past the file");
	}
	T value;
	std::memcpy(&value, bytes.data() + offset, sizeof(T));
	return value;
}

// [offset, offset + count * entry_size) must lie within the file.
void check_within_file(const std::vector<std::uint8_t> &bytes, std::uint64_t offset, std::uint64_t count,
                       std::uint64_t entry_size, const std::string &what) {
	if (offset > bytes.size() || count > (bytes.size() - offset) / entry_size) {
		throw ElfError("truncated ELF file: " + what + " ends past the file");
	}
}

// A section of entries of one size, which lie within the file.
struct EntryTable {
	std::uint64_t offset;
	std::uint64_t count;
};

// A string table section, which lies within the file.
struct StringTable {
	std::uint64_t offset;
	std::uint64_t size;
};

struct SymbolTable {
	EntryTable symbols;
	StringTable names;
};

} // namespace

// Reads an image's tables into it. Every table is checked against the file
// and its declared entry size once, where it is first read; after that its
// entries are read without further checks.
template <typename Traits> class ElfLoader {
public:
	explicit ElfLoader(ElfImage &image) : image_(image), bytes_(image.bytes_) {}

	void load() {
		const auto header = read_struct<typename Traits::Ehdr>(bytes_, 0);
		if (header.e_ident[EI_DATA] != ELFDATA2LSB || header.e_machine != Traits::machine) {
			throw ElfError("not a little-endian x86 or x86-64 ELF file");
		}
		image_.is_64bit_ = Traits::elf_class == ELFCLASS64;
		load_segments(header);
		read_section_headers(header);
		read_symbol_tables();
		for (const auto &[index, table] : symbol_tables_) {
			load_symbols(table);
		}
		for (std::size_t i = 0; i < sections_.size(); ++i) {
			if (sections_[i].sh_type == SHT_REL || sections_[i].sh_type == SHT_RELA) {
				load_relocations(i);
			}
		}
		name_plt_got_stubs();
	}

private:
	using Shdr = typename Traits::Shdr;
	using Sym = typename Traits::Sym;
	using Rel = typename Traits::Rel;
	using Rela = typename Traits::Rela;

	ElfImage &image_;
	const std::vector<std::uint8_t> &bytes_;
	std::vector<Shdr> sections_;
	std::map<std::size_t, SymbolTable> symbol_tables_; // by section index
	std::set<std::pair<std::string, std::uint64_t>> loaded_symbols_; // by name and address
	std::optional<StringTable> section_names_;
	std::map<std::uint64_t, std::string> got_slot_names_; // the symbols of GLOB_DAT relocations, by slot address

	void load_segments(const typename Traits::Ehdr &header) {
		if (header.e_phnum == 0) {
			return;
		}
		if (header.e_phentsize != sizeof(typename Traits::Phdr)) {
			throw ElfError("program headers of " + std::to_string(header.e_phentsize) + " bytes, not " +
			               std::to_string(sizeof(typename Traits::Phdr)));
		}
		check_within_file(bytes_, header.e_phoff, header.e_phnum, header.e_phentsize, "the program header table");
		for (unsigned i = 0; i < header.e_phnum; ++i) {
			const auto program =
			    read_struct<typename Traits::Phdr>(bytes_, header.e_phoff + std::uint64_t{i} * header.e_phentsize);
			if (program.p_type != PT_LOAD) {
				continue;
			}
			if (program.p_offset > bytes_.size() || program.p_filesz > bytes_.size() - program.p_offset) {
				throw ElfError("truncated ELF file: loaded segment " + std::to_string(i) + " ends past the file");
			}
			if (program.p_filesz > program.p_memsz) {
				throw ElfError("loaded segment " + std::to_string(i) + " has more file contents than memory");
			}
			image_.segments_.push_back({program.p_vaddr, program.p_offset, program.p_filesz,
			                            (program.p_flags & PF_X) != 0, (program.p_flags & PF_W) != 0});
		}
	}

	void read_section_headers(const typename Traits::Ehdr &header) {
		if (header.e_shnum == 0) {
			if (header.e_shoff != 0) {
				throw ElfError("more sections than the ELF header can count, which is not supported");
			}
			return;
		}
		if (header.e_shentsize != sizeof(Shdr)) {
			throw ElfError("section headers of " + std::to_string(header.e_shentsize) + " bytes, not " +
			               std::to_string(sizeof(Shdr)));
		}
		check_within_file(bytes_, header.e_shoff, header.e_shnum, header.e_shentsize, "the section header table");
		for (unsigned i = 0; i < header.e_shnum; ++i) {
			sections_.push_back(read_struct<Shdr>(bytes_, header.e_shoff + std::uint64_t{i} * header.e_shentsize));
		}
		if (header.e_shstrndx == SHN_UNDEF) {
			return;
		}
		if (header.e_shstrndx >= sections_.size() || sections_[header.e_shstrndx].sh_type != SHT_STRTAB) {
			throw ElfError("the section names (section " + std::to_string(header.e_shstrndx) + ") are no string table");
		}
		const Shdr &names = sections_[header.e_shstrndx];
		check_within_file(bytes_, names.sh_offset, names.sh_size, 1, "the section names");
		section_names_ = StringTable{names.sh_offset, names.sh_size};
	}

	// The sections of that name; none when the file has no section names.
	std::vector<const Shdr *> sections_named(const std::string &name) const {
		std::vector<const Shdr *> found;
		if (!section_names_) {
			return found;
		}
		for (const Shdr &section : sections_) {
			if (read_name(*section_names_, section.sh_name, "a section name") == name) {
				found.push_back(&section);
			}
		}
		return found;
	}

	// The entries of a section, which must be entry_size bytes each.
	EntryTable entry_table(std::size_t index, std::uint64_t entry_size, const std::string &what) const {
		const Shdr &section = sections_[index];
		const std::string name = what + " (section " + std::to_string(index) + ")";
		if (section.sh_entsize != entry_size || section.sh_size % entry_size != 0) {
			throw ElfError(name + " does not hold entries of " + std::to_string(entry_size) + " bytes");
		}
		const std::uint64_t count = section.sh_size / entry_size;
		check_within_file(bytes_, section.sh_offset, count, entry_size, name);
		return {section.sh_offset, count};
	}

	void read_symbol_tables() {
		for (std::size_t i = 0; i < sections_.size(); ++i) {
			const Shdr &section = sections_[i];
			if (section.sh_type != SHT_SYMTAB && section.sh_type != SHT_DYNSYM) {
				continue;
			}
			const EntryTable symbols = entry_table(i, sizeof(Sym), "symbol table");
			if (section.sh_link >= sections_.size() || sections_[section.sh_link].sh_type != SHT_STRTAB) {
				throw ElfError("symbol table (section " + std::to_string(i) + ") links no string table");
			}
			const Shdr &names = sections_[section.sh_link];
			check_within_file(bytes_, names.sh_offset, names.sh_size, 1,
			                  "string table (section " + std::to_string(section.sh_link) + ")");
			symbol_tables_[i] = {symbols, {names.sh_offset, names.sh_size}};
		}
	}

	Sym symbol_at(const SymbolTable &table, std::uint64_t index) const {
		if (index >= table.symbols.count) {
			throw ElfError("symbol index " + std::to_string(index) + " lies past its symbol table");
		}
		return read_struct<Sym>(bytes_, table.symbols.offset + index * sizeof(Sym));
	}

	// what: the kind of name, for errors ("a symbol name").
	std::string read_name(const StringTable &table, std::uint64_t index, const std::string &what) const {
		if (index >= table.size) {
			throw ElfError(what + " lies past its string table");
		}
		const auto *start = reinterpret_cast<const char *>(bytes_.data() + table.offset + index);
		const std::uint64_t room = table.size - index;
		const std::size_t length = strnlen(start, room);
		if (length == room) {
			throw ElfError(what + " runs past the end of its string table");
		}
		return std::string(start, length);
	}

	std::string name_of(const SymbolTable &table, const Sym &symbol) const {
		return read_name(table.names, symbol.st_name, "a symbol name");
	}

	void load_symbols(const SymbolTable &table) {
		for (std::uint64_t i = 0; i < table.symbols.count; ++i) {
			const Sym raw = symbol_at(table, i);
			const unsigned type = Traits::symbol_type(raw.st_info);
			// A TLS symbol's value is an offset in the thread's block and an
			// absolute symbol's is no address in the object: neither names
			// the place of that value.
			const bool has_address = raw.st_shndx != SHN_UNDEF && raw.st_shndx != SHN_ABS && type != STT_TLS;
			if (!has_address || raw.st_name == 0 || type == STT_SECTION || type == STT_FILE) {
				continue;
			}
			Symbol symbol{name_of(table, raw), raw.st_value, raw.st_size, type == STT_FUNC};
			if (!loaded_symbols_.insert({symbol.name, symbol.address}).second) {
				continue;
			}
			image_.names_by_address_.emplace(symbol.address, symbol.name);
			image_.symbols_by_name_.emplace(symbol.name, std::move(symbol));
		}
	}

	void load_relocations(std::size_t index) {
		const Shdr &section = sections_[index];
		const bool has_addend = section.sh_type == SHT_RELA;
		const std::uint64_t entry_size = has_addend ? sizeof(Rela) : sizeof(Rel);
		const EntryTable entries = entry_table(index, entry_size, "relocation table");
		const SymbolTable *symbols = nullptr;
		if (section.sh_link != 0) {
			const auto table = symbol_tables_.find(section.sh_link);
			if (table == symbol_tables_.end()) {
				throw ElfError("relocation table (section " + std::to_string(index) + ") links no symbol table");
			}
			symbols = &table->second;
		}
		for (std::uint64_t i = 0; i < entries.count; ++i) {
			const std::uint64_t offset = entries.offset + i * entry_size;
			const auto rel = read_struct<Rel>(bytes_, offset);
			const std::uint64_t addend =
			    has_addend ? static_cast<std::uint64_t>(read_struct<Rela>(bytes_, offset).r_addend) : 0;
			load_relocation(rel, has_addend, addend, symbols);
		}
	}

	// addend: the explicit one of a RELA entry; a REL entry's is stored at
	// its place.
	void load_relocation(const Rel &rel, bool has_addend, std::uint64_t addend, const SymbolTable *symbols) {
		const std::uint32_t type = Traits::type_of(rel.r_info);
		if (type == Traits::jump_slot_relocation && symbols != nullptr) {
			name_plt_stub(rel, *symbols);
			return;
		}
		if (type == Traits::got_relocation && symbols != nullptr) {
			const Sym raw = symbol_at(*symbols, Traits::symbol_of(rel.r_info));
			got_slot_names_[rel.r_offset] = name_of(*symbols, raw);
			// The slot holds the address of the symbol once loaded.
			image_.relocations_[rel.r_offset] = raw.st_shndx == SHN_UNDEF
			                                        ? RelocationTarget{std::nullopt, name_of(*symbols, raw)}
			                                        : RelocationTarget{raw.st_value, {}};
			return;
		}
		if ((type == Traits::pc_relocation || type == Traits::plt_relocation) && symbols != nullptr) {
			// Code built without -fPIC: the loader fills a call's distance
			// with S + A - P, where P is the distance's place. The branch
			// counts from the end of the distance, P + 4, so it reaches S + A + 4.
			const Sym raw = symbol_at(*symbols, Traits::symbol_of(rel.r_info));
			std::optional<std::uint64_t> address;
			if (raw.st_shndx != SHN_UNDEF) {
				const std::int64_t stored_addend =
				    has_addend ? static_cast<std::int64_t>(addend) : read_int32(rel.r_offset);
				address = raw.st_value + static_cast<std::uint64_t>(stored_addend + 4);
			}
			image_.branch_targets_[rel.r_offset] = {name_of(*symbols, raw), address};
			return;
		}
		if (type != Traits::pointer_relocation && type != Traits::relative_relocation) {
			return;
		}
		const std::uint64_t stored_addend = has_addend ? addend : image_.read_pointer(rel.r_offset);
		if (type == Traits::relative_relocation) {
			image_.relocations_[rel.r_offset] = {stored_addend, {}};
			return;
		}
		if (symbols == nullptr) {
			throw ElfError("a symbol relocation without a symbol table");
		}
		const Sym raw = symbol_at(*symbols, Traits::symbol_of(rel.r_info));
		if (raw.st_shndx == SHN_UNDEF) {
			image_.relocations_[rel.r_offset] = {std::nullopt, name_of(*symbols, raw)};
			return;
		}
		image_.relocations_[rel.r_offset] = {raw.st_value + stored_addend, {}};
	}

	// The signed four bytes at an address, where REL keeps the addend of a
	// pc-relative relocation.
	std::int32_t read_int32(std::uint64_t address) const {
		const std::vector<std::uint8_t> bytes = image_.bytes_at(address, 4);
		std::int32_t value = 0;
		std::memcpy(&value, bytes.data(), sizeof(value));
		return value;
	}

	// Before lazy binding, a function's .got.plt slot points just past the
	// "jmp [slot]" (6 bytes) that starts its PLT stub: the stub gets the
	// function's name. Slots that do not look like that stay unnamed.
	void name_plt_stub(const Rel &rel, const SymbolTable &symbols) {
		constexpr std::uint64_t kJumpLength = 6;
		std::uint64_t stub = 0;
		std::vector<std::uint8_t> jump;
		try {
			stub = image_.read_pointer(rel.r_offset) - kJumpLength;
			jump = image_.bytes_at(stub, 2);
		} catch (const ElfError &) {
			return;
		}
		const bool is_indirect_jump = jump[0] == 0xff && (jump[1] == 0x25 || jump[1] == 0xa3);
		if (!is_indirect_jump) {
			return;
		}
		const Sym raw = symbol_at(symbols, Traits::symbol_of(rel.r_info));
		image_.names_by_address_.emplace(stub, name_of(symbols, raw));
	}

	// The GOT slot that the "jmp [slot]" starting a stub jumps through, after
	// an optional endbr32/endbr64 and bnd prefix: rip-relative (64-bit),
	// absolute or relative to the GOT pointer in ebx (32-bit).
	std::optional<std::uint64_t> jump_slot_of(std::uint64_t stub, const std::vector<std::uint8_t> &code,
	                                          std::optional<std::uint64_t> got_pointer) const {
		std::size_t at = 0;
		const bool has_endbr = code.size() >= 4 && code[0] == 0xf3 && code[1] == 0x0f && code[2] == 0x1e &&
		                       (code[3] == 0xfa || code[3] == 0xfb);
		if (has_endbr) {
			at = 4;
		}
		if (at < code.size() && code[at] == 0xf2) {
			++at;
		}
		constexpr std::size_t kJumpLength = 6;
		if (code.size() - at < kJumpLength || code[at] != 0xff) {
			return std::nullopt;
		}
		std::int32_t displacement = 0;
		std::memcpy(&displacement, code.data() + at + 2, sizeof(displacement));
		const auto signed_displacement = static_cast<std::uint64_t>(static_cast<std::int64_t>(displacement));
		if (Traits::elf_class == ELFCLASS64) {
			const bool is_rip_relative = code[at + 1] == 0x25;
			return is_rip_relative ? std::optional(stub + at + kJumpLength + signed_displacement) : std::nullopt;
		}
		if (code[at + 1] == 0x25) {
			return static_cast<std::uint32_t>(displacement);
		}
		if (code[at + 1] == 0xa3 && got_pointer) {
			return static_cast<std::uint32_t>(*got_pointer + signed_displacement);
		}
		return std::nullopt;
	}

	// The stubs in .plt.got jump through GOT slots that GLOB_DAT relocations
	// fill, for imported functions whose address is taken as well: each stub
	// gets the name of its function. Stubs that do not look like that stay
	// unnamed.
	void name_plt_got_stubs() {
		if (got_slot_names_.empty()) {
			return;
		}
		// 32-bit code points ebx at _GLOBAL_OFFSET_TABLE_, the start of .got.plt.
		const auto got_plt = sections_named(".got.plt");
		const auto got_pointer =
		    got_plt.size() == 1 ? std::optional(std::uint64_t{got_plt.front()->sh_addr}) : std::nullopt;
		for (const Shdr *section : sections_named(".plt.got")) {
			const std::uint64_t stub_size = section->sh_entsize;
			if (stub_size == 0) {
				continue;
			}
			for (std::uint64_t offset = 0; section->sh_size - offset >= stub_size; offset += stub_size) {
				const std::uint64_t stub = section->sh_addr + offset;
				std::vector<std::uint8_t> code;
				try {
					code = image_.bytes_at(stub, stub_size);
				} catch (const ElfError &) {
					break;
				}
				const auto slot = jump_slot_of(stub, code, got_pointer);
				const auto name = slot ? got_slot_names_.find(*slot) : got_slot_names_.end();
				if (name != got_slot_names_.end()) {
					image_.names_by_address_.emplace(stub, name->second);
				}
			}
		}
	}
};

ElfImage ElfImage::parse(std::vector<std::uint8_t> bytes) {
	if (bytes.size() < EI_NIDENT || std::memcmp(bytes.data(), ELFMAG, SELFMAG) != 0) {
		throw ElfError("not an ELF file");
	}
	ElfImage image;
	image.bytes_ = std::move(bytes);
	switch (image.bytes_[EI_CLASS]) {
	case ELFCLASS32:
		ElfLoader<Elf32Traits>(image).load();
		break;
	case ELFCLASS64:
		ElfLoader<Elf64Traits>(image).load();
		break;
	default:
		throw ElfError("unknown ELF class");
	}
	return image;
}

ElfImage ElfImage::read_file(const std::filesystem::path &path) {
	std::error_code error_code;
	if (!std::filesystem::is_regular_file(path, error_code)) {
		throw ElfError(path.string() + " is not a file");
	}
	std::ifstream in(path, std::ios::binary | std::ios::ate);
	const std::streamoff size = in ? static_cast<std::streamoff>(in.tellg()) : -1;
	if (size < 0) {
		throw ElfError("cannot read " + path.string());
	}
	std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
	in.seekg(0);
	if (!in.read(reinterpret_cast<char *>(bytes.data()), size)) {
		throw ElfError("cannot read " + path.string());
	}
	try {
		return parse(std::move(bytes));
	} catch (const ElfError &error) {
		throw ElfError(path.string() + ": " + error.what());
	}
}

const Symbol &ElfImage::symbol(const std::string &name) const {
	const auto [first, last] = symbols_by_name_.equal_range(name);
	if (first == last) {
		throw ElfError("no symbol " + name);
	}
	for (auto it = std::next(first); it != last; ++it) {
		if (it->second.address != first->second.address) {
			throw ElfError("symbol " + name + " is defined at several addresses");
		}
	}
	return first->second;
}

std::vector<std::string> ElfImage::names_at(std::uint64_t address) const {
	std::vector<std::string> names;
	const auto [first, last] = names_by_address_.equal_range(address);
	for (auto it = first; it != last; ++it) {
		names.push_back(it->second);
	}
	return names;
}

const std::uint8_t *ElfImage::data_at(std::uint64_t address, std::uint64_t size) const {
	for (const auto &segment : segments_) {
		if (address < segment.address) {
			continue;
		}
		const std::uint64_t offset_in_segment = address - segment.address;
		if (offset_in_segment > segment.file_size || size > segment.file_size - offset_in_segment) {
			continue;
		}
		// load() made sure the segment's file contents lie within the file.
		return bytes_.data() + segment.file_offset + offset_in_segment;
	}
	return nullptr;
}

std::vector<ElfImage::LoadedRange> ElfImage::loaded_ranges() const {
	std::vector<LoadedRange> ranges;
	for (const auto &segment : segments_) {
		ranges.push_back({segment.address, segment.file_size, segment.executable, segment.writable});
	}
	return ranges;
}

std::vector<std::uint8_t> ElfImage::bytes_at(std::uint64_t address, std::uint64_t size) const {
	const std::uint8_t *data = data_at(address, size);
	if (data == nullptr) {
		throw ElfError("no file contents at address " + std::to_string(address));
	}
	return std::vector<std::uint8_t>(data, data + size);
}

const BranchRelocation *ElfImage::branch_target_at(std::uint64_t address) const {
	const auto found = branch_targets_.find(address);
	return found == branch_targets_.end() ? nullptr : &found->second;
}

const RelocationTarget *ElfImage::relocation_at(std::uint64_t address) const {
	const auto found = relocations_.find(address);
	return found == relocations_.end() ? nullptr : &found->second;
}

std::vector<std::string> ElfImage::pointee_names(std::uint64_t address) const {
	const RelocationTarget *target = relocation_at(address);
	if (target == nullptr) {
		return {};
	}
	return target->address ? names_at(*target->address) : std::vector<std::string>{target->undefined_symbol};
}

std::uint64_t ElfImage::read_pointer(std::uint64_t address) const {
	const auto bytes = bytes_at(address, pointer_size());
	std::uint64_t value = 0;
	for (unsigned i = 0; i < bytes.size(); ++i) {
		value |= std::uint64_t{bytes[i]} << (8 * i);
	}
	return value;
}

} // namespace gamedata_recipes
