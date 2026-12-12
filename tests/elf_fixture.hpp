// Copyright 2026 ETF2L Contributors, davenonymous
//
// A small 32-bit Linux shared object made of bytes, for the tests of the
// modules that read code built with -fPIC: a .text, a .rodata and a
// writable page with .got.plt and .data, each loaded by a segment of its
// own at the address of its file offset, and the symbols and relocations
// (.dynsym, .strtab, .rel.dyn) a test adds.
#pragma once

#include <elf.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace gdr_test {

struct ElfFixture {
	static constexpr std::uint32_t kText = 0x1000;
	static constexpr std::uint32_t kRodata = 0x2000;
	static constexpr std::uint32_t kGot = 0x3000; // .got.plt, where _GLOBAL_OFFSET_TABLE_ points
	static constexpr std::uint32_t kGotSize = 0x0c;
	static constexpr std::uint32_t kData = 0x3010;
	static constexpr std::uint32_t kPage = 0x1000;

	std::vector<std::uint8_t> text = std::vector<std::uint8_t>(kPage, 0xcc);
	std::vector<std::uint8_t> rodata = std::vector<std::uint8_t>(kPage, 0);
	std::vector<std::uint8_t> data = std::vector<std::uint8_t>(kPage, 0); // .got.plt and .data

	static void put32(std::vector<std::uint8_t> &bytes, std::size_t at, std::uint32_t value) {
		std::memcpy(bytes.data() + at, &value, sizeof(value));
	}
	static void put(std::vector<std::uint8_t> &bytes, std::size_t at, const std::vector<std::uint8_t> &values) {
		std::memcpy(bytes.data() + at, values.data(), values.size());
	}
	static void put(std::vector<std::uint8_t> &bytes, std::size_t at, const std::string &text) {
		std::memcpy(bytes.data() + at, text.c_str(), text.size() + 1);
	}

	std::vector<std::uint8_t> &bytes_at(std::uint32_t address) {
		return address >= kGot ? data : address >= kRodata ? rodata : text;
	}

	// A symbol defined at an address; an empty one when undefined (imported).
	void add_symbol(const std::string &name, std::uint32_t address, std::uint32_t size, bool is_function,
	                bool is_local = false) {
		symbols_.push_back({name, address, size, is_function, is_local, true});
	}
	void add_import(const std::string &name) { symbols_.push_back({name, 0, 0, true, false, false}); }

	// A relocation of the place at the address, by the symbol of that name
	// (none for R_386_RELATIVE). Its addend stays at the place, as REL has it.
	void add_relocation(std::uint32_t address, std::uint32_t type, const std::string &symbol = {}) {
		relocations_.push_back({address, type, symbol});
	}

	std::vector<std::uint8_t> build() const {
		enum Section : unsigned { Null, Text, Rodata, GotPlt, DataSection, Dynsym, Strtab, RelDyn, Shstrtab, Count };
		const char *const names[Count] = {"", ".text", ".rodata", ".got.plt", ".data",
		                                   ".dynsym", ".strtab", ".rel.dyn", ".shstrtab"};
		std::string section_names(1, '\0');
		std::uint32_t name_offsets[Count] = {};
		for (unsigned i = 1; i < Count; ++i) {
			name_offsets[i] = static_cast<std::uint32_t>(section_names.size());
			section_names += names[i];
			section_names += '\0';
		}

		// Local symbols come first, as ELF wants them.
		std::vector<SymbolEntry> ordered = symbols_;
		std::stable_sort(ordered.begin(), ordered.end(),
		                 [](const SymbolEntry &a, const SymbolEntry &b) { return a.is_local && !b.is_local; });
		std::string strings(1, '\0');
		std::vector<Elf32_Sym> symbol_table(1, Elf32_Sym{});
		std::uint32_t first_global = static_cast<std::uint32_t>(ordered.size() + 1);
		for (const SymbolEntry &entry : ordered) {
			Elf32_Sym symbol{};
			symbol.st_name = static_cast<std::uint32_t>(strings.size());
			strings += entry.name;
			strings += '\0';
			symbol.st_value = entry.address;
			symbol.st_size = entry.size;
			symbol.st_info = ELF32_ST_INFO(entry.is_local ? STB_LOCAL : STB_GLOBAL,
			                               entry.is_function ? STT_FUNC : STT_OBJECT);
			symbol.st_shndx = static_cast<std::uint16_t>(entry.is_defined ? section_of(entry.address) : SHN_UNDEF);
			if (!entry.is_local && first_global > symbol_table.size()) {
				first_global = static_cast<std::uint32_t>(symbol_table.size());
			}
			symbol_table.push_back(symbol);
		}
		std::vector<Elf32_Rel> relocation_table;
		for (const RelocationEntry &entry : relocations_) {
			std::uint32_t index = 0;
			for (std::uint32_t i = 0; i < ordered.size() && !entry.symbol.empty(); ++i) {
				if (ordered[i].name == entry.symbol) {
					index = i + 1;
					break;
				}
			}
			relocation_table.push_back({entry.address, ELF32_R_INFO(index, entry.type)});
		}

		// The tables follow the loaded pages, then the section headers.
		constexpr std::uint32_t kTables = 0x4000;
		const std::uint32_t symbols_at = kTables;
		const std::uint32_t symbols_size = static_cast<std::uint32_t>(symbol_table.size() * sizeof(Elf32_Sym));
		const std::uint32_t strings_at = symbols_at + symbols_size;
		const std::uint32_t relocations_at = align4(strings_at + static_cast<std::uint32_t>(strings.size()));
		const std::uint32_t relocations_size =
		    static_cast<std::uint32_t>(relocation_table.size() * sizeof(Elf32_Rel));
		const std::uint32_t names_at = relocations_at + relocations_size;
		const std::uint32_t headers_at = align4(names_at + static_cast<std::uint32_t>(section_names.size()));
		std::vector<std::uint8_t> file(headers_at + Count * sizeof(Elf32_Shdr), 0);
		std::memcpy(file.data() + kText, text.data(), kPage);
		std::memcpy(file.data() + kRodata, rodata.data(), kPage);
		std::memcpy(file.data() + kGot, data.data(), kPage);
		std::memcpy(file.data() + symbols_at, symbol_table.data(), symbols_size);
		std::memcpy(file.data() + strings_at, strings.data(), strings.size());
		std::memcpy(file.data() + relocations_at, relocation_table.data(), relocations_size);
		std::memcpy(file.data() + names_at, section_names.data(), section_names.size());

		Elf32_Ehdr header{};
		std::memcpy(header.e_ident, ELFMAG, SELFMAG);
		header.e_ident[EI_CLASS] = ELFCLASS32;
		header.e_ident[EI_DATA] = ELFDATA2LSB;
		header.e_ident[EI_VERSION] = EV_CURRENT;
		header.e_type = ET_DYN;
		header.e_machine = EM_386;
		header.e_version = EV_CURRENT;
		header.e_phoff = sizeof(Elf32_Ehdr);
		header.e_shoff = headers_at;
		header.e_ehsize = sizeof(Elf32_Ehdr);
		header.e_phentsize = sizeof(Elf32_Phdr);
		header.e_phnum = 3;
		header.e_shentsize = sizeof(Elf32_Shdr);
		header.e_shnum = Count;
		header.e_shstrndx = Shstrtab;
		std::memcpy(file.data(), &header, sizeof(header));
		const struct {
			std::uint32_t address;
			std::uint32_t flags;
		} segments[] = {{kText, PF_R | PF_X}, {kRodata, PF_R}, {kGot, PF_R | PF_W}};
		for (unsigned i = 0; i < 3; ++i) {
			Elf32_Phdr segment{};
			segment.p_type = PT_LOAD;
			segment.p_offset = segments[i].address;
			segment.p_vaddr = segments[i].address;
			segment.p_paddr = segments[i].address;
			segment.p_filesz = kPage;
			segment.p_memsz = kPage;
			segment.p_flags = segments[i].flags;
			segment.p_align = kPage;
			std::memcpy(file.data() + sizeof(Elf32_Ehdr) + i * sizeof(Elf32_Phdr), &segment, sizeof(segment));
		}
		Elf32_Shdr sections[Count] = {};
		const auto loaded = [&](unsigned index, std::uint32_t address, std::uint32_t size, std::uint32_t flags) {
			sections[index].sh_type = SHT_PROGBITS;
			sections[index].sh_flags = flags;
			sections[index].sh_addr = address;
			sections[index].sh_offset = address;
			sections[index].sh_size = size;
		};
		loaded(Text, kText, kPage, SHF_ALLOC | SHF_EXECINSTR);
		loaded(Rodata, kRodata, kPage, SHF_ALLOC);
		loaded(GotPlt, kGot, kGotSize, SHF_ALLOC | SHF_WRITE);
		loaded(DataSection, kData, kGot + kPage - kData, SHF_ALLOC | SHF_WRITE);
		sections[Dynsym] = {0, SHT_DYNSYM, SHF_ALLOC, 0, symbols_at, symbols_size, Strtab, first_global, 4,
		                    sizeof(Elf32_Sym)};
		sections[Strtab] = {0, SHT_STRTAB, 0, 0, strings_at, static_cast<std::uint32_t>(strings.size()), 0, 0, 1, 0};
		sections[RelDyn] = {0, SHT_REL, SHF_ALLOC, 0, relocations_at, relocations_size, Dynsym, 0, 4,
		                    sizeof(Elf32_Rel)};
		sections[Shstrtab] = {0, SHT_STRTAB, 0, 0, names_at, static_cast<std::uint32_t>(section_names.size()), 0,
		                      0, 1, 0};
		for (unsigned i = 0; i < Count; ++i) {
			sections[i].sh_name = name_offsets[i];
			std::memcpy(file.data() + headers_at + i * sizeof(Elf32_Shdr), &sections[i], sizeof(Elf32_Shdr));
		}
		return file;
	}

private:
	struct SymbolEntry {
		std::string name;
		std::uint32_t address;
		std::uint32_t size;
		bool is_function;
		bool is_local;
		bool is_defined;
	};
	struct RelocationEntry {
		std::uint32_t address;
		std::uint32_t type;
		std::string symbol;
	};

	std::vector<SymbolEntry> symbols_;
	std::vector<RelocationEntry> relocations_;

	static std::uint32_t align4(std::uint32_t value) { return (value + 3) & ~3u; }

	// The index of the section that holds the address (see build()).
	static unsigned section_of(std::uint32_t address) {
		if (address >= kData) {
			return 4;
		}
		return address >= kGot ? 3 : address >= kRodata ? 2 : 1;
	}
};

// Code built with -fPIC, as a 32-bit TF2 binary has it:
//
//   kThunk   __x86.get_pc_thunk.bx: mov ebx, [esp] / ret
//   kEntry   entry():
//              push ebp / mov ebp, esp / push ebx / sub esp, 0x14
//              call __x86.get_pc_thunk.bx / add ebx, GOT - kAddEbx      ebx: the GOT
//              mov [ebp-0xc], ebx                                        spilled
//              lea eax, [ebx + "hello world" - GOT]                      read-only data
//              mov eax, [ebx+0x20]                                       kData + 0x10, by ebx
//              xor ebx, ebx                                              ebx: no longer
//              mov ecx, [ebp-0xc]                                        ecx: the GOT, reloaded
//              mov eax, [ecx+0x24]                                       kData + 0x14, by ecx
//              mov eax, [ebx+0x28]                                       no data: ebx is 0
//              call target            (e8 fc ff ff ff, R_386_PC32 against target)
//              mov eax, [ecx+0x2c]                                       no data: the call took ecx
//              call puts              (e8 fc ff ff ff, R_386_PC32 against the import puts)
//              mov ebx, [ebp-4] / leave / ret
//   kHelper1, kHelper2  two local functions named "helper"
//   kTarget  target(): mov eax, 2 / ret
//
// with "hello world" at kRodata + 0x10 and a pointer to entry() that
// R_386_RELATIVE fills at kPointer.
struct ElfCodeFixture {
	static constexpr std::uint32_t kThunk = ElfFixture::kText;
	static constexpr std::uint32_t kEntry = ElfFixture::kText + 0x10;
	static constexpr std::uint32_t kAddEbx = kEntry + 0x0c;
	static constexpr std::uint32_t kLea = kEntry + 0x15;
	static constexpr std::uint32_t kReadByEbx = kEntry + 0x1b;
	static constexpr std::uint32_t kReadByEcx = kEntry + 0x26;
	static constexpr std::uint32_t kReadByZero = kEntry + 0x2c;
	static constexpr std::uint32_t kCallTarget = kEntry + 0x32;
	static constexpr std::uint32_t kReadAfterCall = kEntry + 0x37;
	static constexpr std::uint32_t kCallPuts = kEntry + 0x3d;
	static constexpr std::uint32_t kEntryEnd = kEntry + 0x47;
	static constexpr std::uint32_t kHelper1 = ElfFixture::kText + 0x60;
	static constexpr std::uint32_t kHelper2 = ElfFixture::kText + 0x70;
	static constexpr std::uint32_t kTarget = ElfFixture::kText + 0x80;
	static constexpr std::uint32_t kText = ElfFixture::kRodata + 0x10;
	static constexpr std::uint32_t kPointer = ElfFixture::kData + 0x30;

	static ElfFixture make() {
		ElfFixture elf;
		constexpr std::uint32_t got = ElfFixture::kGot;
		const auto at = [](std::uint32_t address) { return address - ElfFixture::kText; };
		ElfFixture::put(elf.text, at(kThunk), std::vector<std::uint8_t>{0x8b, 0x1c, 0x24, 0xc3});
		ElfFixture::put(elf.text, at(kEntry),
		                std::vector<std::uint8_t>{0x55, 0x89, 0xe5, 0x53, 0x83, 0xec, 0x14, 0xe8});
		ElfFixture::put32(elf.text, at(kEntry + 0x08), kThunk - (kEntry + 0x0c));
		ElfFixture::put(elf.text, at(kAddEbx), std::vector<std::uint8_t>{0x81, 0xc3});
		ElfFixture::put32(elf.text, at(kAddEbx + 2), got - kAddEbx);
		ElfFixture::put(elf.text, at(kEntry + 0x12), std::vector<std::uint8_t>{0x89, 0x5d, 0xf4});
		ElfFixture::put(elf.text, at(kLea), std::vector<std::uint8_t>{0x8d, 0x83});
		ElfFixture::put32(elf.text, at(kLea + 2), kText - got);
		ElfFixture::put(elf.text, at(kReadByEbx), std::vector<std::uint8_t>{0x8b, 0x83, 0x20, 0x00, 0x00, 0x00});
		ElfFixture::put(elf.text, at(kEntry + 0x21), std::vector<std::uint8_t>{0x31, 0xdb, 0x8b, 0x4d, 0xf4});
		ElfFixture::put(elf.text, at(kReadByEcx), std::vector<std::uint8_t>{0x8b, 0x81, 0x24, 0x00, 0x00, 0x00});
		ElfFixture::put(elf.text, at(kReadByZero), std::vector<std::uint8_t>{0x8b, 0x83, 0x28, 0x00, 0x00, 0x00});
		ElfFixture::put(elf.text, at(kCallTarget), std::vector<std::uint8_t>{0xe8, 0xfc, 0xff, 0xff, 0xff});
		ElfFixture::put(elf.text, at(kReadAfterCall),
		                std::vector<std::uint8_t>{0x8b, 0x81, 0x2c, 0x00, 0x00, 0x00});
		ElfFixture::put(elf.text, at(kCallPuts), std::vector<std::uint8_t>{0xe8, 0xfc, 0xff, 0xff, 0xff});
		ElfFixture::put(elf.text, at(kEntry + 0x42), std::vector<std::uint8_t>{0x8b, 0x5d, 0xfc, 0xc9, 0xc3});
		ElfFixture::put(elf.text, at(kHelper1), std::vector<std::uint8_t>{0x31, 0xc0, 0xc3});
		ElfFixture::put(elf.text, at(kHelper2), std::vector<std::uint8_t>{0xb8, 0x01, 0x00, 0x00, 0x00, 0xc3});
		ElfFixture::put(elf.text, at(kTarget), std::vector<std::uint8_t>{0xb8, 0x02, 0x00, 0x00, 0x00, 0xc3});
		ElfFixture::put(elf.rodata, kText - ElfFixture::kRodata, std::string("hello world"));
		ElfFixture::put32(elf.data, kPointer - got, kEntry);

		elf.add_symbol("_GLOBAL_OFFSET_TABLE_", got, 0, false, true);
		elf.add_symbol("__x86.get_pc_thunk.bx", kThunk, 4, true, true);
		elf.add_symbol("helper", kHelper1, 3, true, true);
		elf.add_symbol("helper", kHelper2, 6, true, true);
		elf.add_symbol("_Z5entryv", kEntry, kEntryEnd - kEntry, true);
		elf.add_symbol("target", kTarget, 6, true);
		elf.add_import("puts");
		elf.add_relocation(kCallTarget + 1, R_386_PC32, "target");
		elf.add_relocation(kCallPuts + 1, R_386_PC32, "puts");
		elf.add_relocation(kPointer, R_386_RELATIVE);
		return elf;
	}
};

} // namespace gdr_test
