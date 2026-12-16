// Copyright 2026 ETF2L Contributors, davenonymous
//
// Small Windows DLLs made of bytes, for the tests of the modules that read
// one: a .text, .rdata, .data and .reloc section of one page each (a test
// may make .data several pages long; .reloc follows it), base
// relocations and two imports from tier0.dll (Msg by name and ordinal 7),
// as a 32-bit (PE32) or a 64-bit (PE32+) image. A 64-bit image can carry a
// function table (.pdata) with unwind information, chained or not.
#pragma once

#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace gdr_test {

struct PeFixture {
	static constexpr std::uint32_t kImageBase = 0x10000000;
	static constexpr std::uint64_t kImageBase64 = 0x180000000;
	static constexpr std::uint32_t kText = 0x1000;
	static constexpr std::uint32_t kRdata = 0x2000;
	static constexpr std::uint32_t kData = 0x3000;
	static constexpr std::uint32_t kPage = 0x1000;
	// The function table and its unwind information take .rdata from 0x600
	// to 0x800, the import table its second half.
	static constexpr std::uint32_t kRuntimeFunctions = kRdata + 0x600;
	static constexpr std::uint32_t kUnwindInfo = kRdata + 0x700;
	static constexpr std::uint32_t kImports = kRdata + 0x800;
	// The RVAs of the import address table's slots, which the loader fills
	// with the address of Msg and of ordinal 7.
	static constexpr std::uint32_t kMsgSlotRva = kImports + 0x80;
	// The address of Msg's slot in a 32-bit image.
	static constexpr std::uint32_t kMsgSlot = kImageBase + kMsgSlotRva;

	// An entry of the 64-bit function table, by RVA.
	struct RuntimeFunctionEntry {
		std::uint32_t begin;
		std::uint32_t end;
		std::optional<std::uint32_t> chained_to; // the begin of the entry it continues
	};

	explicit PeFixture(unsigned pointer_size = 4) : pointer_size(pointer_size) {}

	unsigned pointer_size;
	std::vector<std::uint8_t> text = std::vector<std::uint8_t>(kPage, 0xcc);
	std::vector<std::uint8_t> rdata = std::vector<std::uint8_t>(kPage, 0);
	std::vector<std::uint8_t> data = std::vector<std::uint8_t>(kPage, 0); // whole pages
	std::vector<std::uint32_t> relocations; // RVAs of pointer-sized absolute addresses
	std::vector<RuntimeFunctionEntry> runtime_functions;

	bool is_64bit() const { return pointer_size == 8; }
	std::uint64_t image_base() const { return is_64bit() ? kImageBase64 : kImageBase; }
	// The address of the slot the loader stores the address of Msg at, and
	// of ordinal 7 at.
	std::uint64_t msg_slot() const { return image_base() + kMsgSlotRva; }
	std::uint64_t ordinal_slot() const { return msg_slot() + pointer_size; }

	static void put16(std::vector<std::uint8_t> &bytes, std::size_t at, std::uint16_t value) {
		std::memcpy(bytes.data() + at, &value, sizeof(value));
	}
	static void put32(std::vector<std::uint8_t> &bytes, std::size_t at, std::uint32_t value) {
		std::memcpy(bytes.data() + at, &value, sizeof(value));
	}
	static void put64(std::vector<std::uint8_t> &bytes, std::size_t at, std::uint64_t value) {
		std::memcpy(bytes.data() + at, &value, sizeof(value));
	}
	static void put(std::vector<std::uint8_t> &bytes, std::size_t at, const std::vector<std::uint8_t> &values) {
		std::memcpy(bytes.data() + at, values.data(), values.size());
	}
	static void put(std::vector<std::uint8_t> &bytes, std::size_t at, const std::string &text) {
		std::memcpy(bytes.data() + at, text.c_str(), text.size() + 1);
	}

	std::vector<std::uint8_t> &section_at(std::uint32_t rva) {
		return rva >= kData ? data : rva >= kRdata ? rdata : text;
	}

	// The offset of an RVA in the section that holds it.
	static std::size_t offset_of(std::uint32_t rva) {
		return rva - (rva >= kData ? kData : rva >= kRdata ? kRdata : kText);
	}

	// Stores a pointer-sized number at an RVA.
	void put_pointer(std::uint32_t rva, std::uint64_t value) {
		if (is_64bit()) {
			put64(section_at(rva), offset_of(rva), value);
		} else {
			put32(section_at(rva), offset_of(rva), static_cast<std::uint32_t>(value));
		}
	}

	// Stores an absolute address at an RVA and has the loader relocate it.
	void put_address(std::uint32_t rva, std::uint64_t address) {
		put_pointer(rva, address);
		relocations.push_back(rva);
	}

	// Stores the distance from the end of an instruction to an address, as a
	// call, a jump or an operand relative to the instruction names it.
	void put_relative(std::uint32_t rva, std::uint32_t instruction_end_rva, std::uint32_t target_rva) {
		put32(section_at(rva), offset_of(rva), target_rva - instruction_end_rva);
	}

	// Adds an entry to the 64-bit function table; chained_to names the begin
	// of the entry whose function this part continues.
	void add_runtime_function(std::uint32_t begin, std::uint32_t end,
	                          std::optional<std::uint32_t> chained_to = std::nullopt) {
		runtime_functions.push_back({begin, end, chained_to});
	}

	std::vector<std::uint8_t> build() const {
		std::vector<std::uint8_t> rdata_out = rdata;
		const std::size_t at = kImports - kRdata;
		put32(rdata_out, at + 0, kImports + 0x40);  // the lookup table
		put32(rdata_out, at + 12, kImports + 0x60); // the DLL's name
		put32(rdata_out, at + 16, kImports + 0x80); // the address table
		const std::uint64_t ordinal_flag = std::uint64_t{1} << (pointer_size * 8 - 1);
		for (const std::size_t table : {at + 0x40, at + 0x80}) {
			put_thunk(rdata_out, table, kImports + 0xa0);
			put_thunk(rdata_out, table + pointer_size, ordinal_flag | 7);
		}
		put(rdata_out, at + 0x60, std::string("tier0.dll"));
		put(rdata_out, at + 0xa2, std::string("Msg"));
		const std::uint32_t runtime_functions_size = write_runtime_functions(rdata_out);

		std::vector<std::uint8_t> reloc(kPage, 0);
		const std::uint16_t relocation_type = is_64bit() ? 0xa000 : 0x3000; // DIR64, HIGHLOW
		std::map<std::uint32_t, std::vector<std::uint16_t>> by_page;
		for (const std::uint32_t rva : relocations) {
			by_page[rva / kPage * kPage].push_back(static_cast<std::uint16_t>(relocation_type | (rva % kPage)));
		}
		std::size_t reloc_size = 0;
		for (const auto &[page, entries] : by_page) {
			put32(reloc, reloc_size, page);
			put32(reloc, reloc_size + 4, static_cast<std::uint32_t>(8 + entries.size() * 2));
			for (std::size_t i = 0; i < entries.size(); ++i) {
				put16(reloc, reloc_size + 8 + i * 2, entries[i]);
			}
			reloc_size += 8 + entries.size() * 2;
		}

		const auto reloc_rva = static_cast<std::uint32_t>(kData + data.size());
		constexpr std::size_t kHeaders = 0x400;
		constexpr std::size_t kNt = 0x40;
		constexpr std::size_t kOptional = kNt + 24;
		const std::size_t optional_size = is_64bit() ? 0xf0 : 0xe0;
		// PE32+ has an eight-byte image base and no base of data before it.
		const std::size_t directories = kOptional + (is_64bit() ? 112 : 96);
		std::vector<std::uint8_t> file(kHeaders + 3 * kPage + data.size(), 0);
		put16(file, 0, 0x5a4d);
		put32(file, 0x3c, kNt);
		put32(file, kNt, 0x00004550);
		put16(file, kNt + 4, is_64bit() ? 0x8664 : 0x14c);
		put16(file, kNt + 6, 4);
		put16(file, kNt + 20, static_cast<std::uint16_t>(optional_size));
		put16(file, kOptional, is_64bit() ? 0x20b : 0x10b);
		if (is_64bit()) {
			put64(file, kOptional + 24, kImageBase64);
		} else {
			put32(file, kOptional + 28, kImageBase);
		}
		put32(file, directories - 4, 16);
		const auto directory = [&](unsigned index, std::uint32_t rva, std::uint32_t size) {
			put32(file, directories + index * 8, rva);
			put32(file, directories + 4 + index * 8, size);
		};
		directory(1, kImports, 40);
		if (runtime_functions_size != 0) {
			directory(3, kRuntimeFunctions, runtime_functions_size);
		}
		directory(5, reloc_rva, static_cast<std::uint32_t>(reloc_size));
		const struct {
			const char *name;
			std::uint32_t rva;
			std::uint32_t characteristics;
			const std::vector<std::uint8_t> *bytes;
		} sections[] = {{".text", kText, 0x60000020, &text},
		                {".rdata", kRdata, 0x40000040, &rdata_out},
		                {".data", kData, 0xc0000040, &data},
		                {".reloc", reloc_rva, 0x42000040, &reloc}};
		std::size_t file_offset = kHeaders;
		for (unsigned i = 0; i < 4; ++i) {
			const auto size = static_cast<std::uint32_t>(sections[i].bytes->size());
			const std::size_t header = kOptional + optional_size + i * 40;
			std::memcpy(file.data() + header, sections[i].name, std::strlen(sections[i].name));
			put32(file, header + 8, size);
			put32(file, header + 12, sections[i].rva);
			put32(file, header + 16, size);
			put32(file, header + 20, static_cast<std::uint32_t>(file_offset));
			put32(file, header + 36, sections[i].characteristics);
			std::memcpy(file.data() + file_offset, sections[i].bytes->data(), size);
			file_offset += size;
		}
		return file;
	}

private:
	void put_thunk(std::vector<std::uint8_t> &bytes, std::size_t at, std::uint64_t value) const {
		if (is_64bit()) {
			put64(bytes, at, value);
		} else {
			put32(bytes, at, static_cast<std::uint32_t>(value));
		}
	}

	// Writes the function table and one 16-byte UNWIND_INFO per entry: no
	// unwind codes, and for a chained entry the chain flag and the entry it
	// continues. Returns the table's size in bytes.
	std::uint32_t write_runtime_functions(std::vector<std::uint8_t> &rdata_out) const {
		constexpr std::uint8_t kVersion1 = 1;
		constexpr std::uint8_t kChainInfo = 4 << 3;
		const auto unwind_of = [](std::size_t index) {
			return static_cast<std::uint32_t>(kUnwindInfo + index * 16);
		};
		const auto index_of = [&](std::uint32_t begin) {
			for (std::size_t i = 0; i < runtime_functions.size(); ++i) {
				if (runtime_functions[i].begin == begin) {
					return i;
				}
			}
			return runtime_functions.size();
		};
		for (std::size_t i = 0; i < runtime_functions.size(); ++i) {
			const RuntimeFunctionEntry &entry = runtime_functions[i];
			const std::size_t table = kRuntimeFunctions - kRdata + i * 12;
			put32(rdata_out, table, entry.begin);
			put32(rdata_out, table + 4, entry.end);
			put32(rdata_out, table + 8, unwind_of(i));
			const std::size_t unwind = unwind_of(i) - kRdata;
			rdata_out[unwind] = entry.chained_to ? kVersion1 | kChainInfo : kVersion1;
			if (!entry.chained_to) {
				continue;
			}
			const std::size_t parent = index_of(*entry.chained_to);
			const RuntimeFunctionEntry &head = runtime_functions.at(parent);
			put32(rdata_out, unwind + 4, head.begin);
			put32(rdata_out, unwind + 8, head.end);
			put32(rdata_out, unwind + 12, unwind_of(parent));
		}
		return static_cast<std::uint32_t>(runtime_functions.size() * 12);
	}
};

// A 32-bit DLL with five functions, 16 bytes apart from 0x10001000 on:
//
//   A  push ebp / mov ebp, esp / call B / push "hello world" / call [Msg] / pop ebp / ret
//   B  mov eax, [ecx+0xc0] / ret
//   C  xor eax, eax / ret           (nothing refers to it)
//   D  mov eax, 1 / ret
//   E  the bytes of B again
//
// with a table of pointers to A, D and E at 0x10002040 and the text at
// 0x10002010.
struct CodeFixture {
	static constexpr std::uint32_t kA = PeFixture::kImageBase + PeFixture::kText;
	static constexpr std::uint32_t kB = kA + 0x20;
	static constexpr std::uint32_t kC = kA + 0x30;
	static constexpr std::uint32_t kD = kA + 0x40;
	static constexpr std::uint32_t kE = kA + 0x50;
	static constexpr std::uint32_t kText = PeFixture::kImageBase + PeFixture::kRdata + 0x10;
	static constexpr std::uint32_t kTable = PeFixture::kImageBase + PeFixture::kRdata + 0x40;

	static PeFixture make() {
		PeFixture pe;
		// call B: the distance from the end of the call at A+8 to B.
		PeFixture::put(pe.text, 0x00, std::vector<std::uint8_t>{0x55, 0x8b, 0xec, 0xe8, 0x18, 0x00, 0x00, 0x00, 0x68});
		pe.put_address(PeFixture::kText + 0x09, kText);
		PeFixture::put(pe.text, 0x0d, std::vector<std::uint8_t>{0xff, 0x15});
		pe.put_address(PeFixture::kText + 0x0f, PeFixture::kMsgSlot);
		PeFixture::put(pe.text, 0x13, std::vector<std::uint8_t>{0x5d, 0xc3});
		const std::vector<std::uint8_t> getter{0x8b, 0x81, 0xc0, 0x00, 0x00, 0x00, 0xc3};
		PeFixture::put(pe.text, 0x20, getter);
		PeFixture::put(pe.text, 0x30, std::vector<std::uint8_t>{0x33, 0xc0, 0xc3});
		PeFixture::put(pe.text, 0x40, std::vector<std::uint8_t>{0xb8, 0x01, 0x00, 0x00, 0x00, 0xc3});
		PeFixture::put(pe.text, 0x50, getter);
		PeFixture::put(pe.rdata, 0x10, std::string("hello world"));
		pe.put_address(PeFixture::kRdata + 0x40, kA);
		pe.put_address(PeFixture::kRdata + 0x44, kD);
		pe.put_address(PeFixture::kRdata + 0x48, kE);
		return pe;
	}
};

// A 64-bit DLL from 0x180001000 on:
//
//   A     sub rsp, 0x28 / lea rcx, ["hello world"] / call [rip+Msg] / call B / add rsp, 0x28 / ret
//   B     mov rax, [rcx+0xc0] / ret                     (reached by A's call)
//   C     test ecx, ecx / je Cold / xor eax, eax / ret, then mov eax, 3 / ret
//         that no jump reaches (as the targets of a jump table)
//   D     mov eax, 2 / ret, right after C without padding: only the function
//         table leads to it
//   Cold  mov eax, 1 / ret, C's part that its unwind information chains to C
//
// with the text at 0x180002010 and a pointer to A at 0x180002040. The
// function table has A, C, D and Cold.
struct CodeFixture64 {
	static constexpr std::uint64_t kBase = PeFixture::kImageBase64;
	static constexpr std::uint64_t kA = kBase + PeFixture::kText;
	static constexpr std::uint64_t kAEnd = kA + 0x1b;
	static constexpr std::uint64_t kB = kA + 0x20;
	static constexpr std::uint64_t kC = kA + 0x30;
	static constexpr std::uint64_t kCUnreached = kA + 0x3b;
	static constexpr std::uint64_t kCEnd = kA + 0x41;
	static constexpr std::uint64_t kD = kA + 0x41;
	static constexpr std::uint64_t kCold = kA + 0x60;
	static constexpr std::uint64_t kText = kBase + PeFixture::kRdata + 0x10;
	static constexpr std::uint64_t kTable = kBase + PeFixture::kRdata + 0x40;
	static constexpr std::uint64_t kMsgSlot = kBase + PeFixture::kMsgSlotRva;

	static PeFixture make() {
		PeFixture pe(8);
		constexpr std::uint32_t a = PeFixture::kText;
		PeFixture::put(pe.text, 0x00, std::vector<std::uint8_t>{0x48, 0x83, 0xec, 0x28, 0x48, 0x8d, 0x0d});
		pe.put_relative(a + 0x07, a + 0x0b, PeFixture::kRdata + 0x10);
		PeFixture::put(pe.text, 0x0b, std::vector<std::uint8_t>{0xff, 0x15});
		pe.put_relative(a + 0x0d, a + 0x11, PeFixture::kMsgSlotRva);
		PeFixture::put(pe.text, 0x11, std::vector<std::uint8_t>{0xe8});
		pe.put_relative(a + 0x12, a + 0x16, a + 0x20);
		PeFixture::put(pe.text, 0x16, std::vector<std::uint8_t>{0x48, 0x83, 0xc4, 0x28, 0xc3});
		PeFixture::put(pe.text, 0x20, std::vector<std::uint8_t>{0x48, 0x8b, 0x81, 0xc0, 0x00, 0x00, 0x00, 0xc3});
		PeFixture::put(pe.text, 0x30, std::vector<std::uint8_t>{0x85, 0xc9, 0x0f, 0x84});
		pe.put_relative(a + 0x34, a + 0x38, a + 0x60);
		PeFixture::put(pe.text, 0x38, std::vector<std::uint8_t>{0x31, 0xc0, 0xc3, 0xb8, 0x03, 0x00, 0x00, 0x00, 0xc3});
		PeFixture::put(pe.text, 0x41, std::vector<std::uint8_t>{0xb8, 0x02, 0x00, 0x00, 0x00, 0xc3});
		PeFixture::put(pe.text, 0x60, std::vector<std::uint8_t>{0xb8, 0x01, 0x00, 0x00, 0x00, 0xc3});
		PeFixture::put(pe.rdata, 0x10, std::string("hello world"));
		pe.put_address(PeFixture::kRdata + 0x40, kA);
		pe.add_runtime_function(a + 0x00, a + 0x1b);
		pe.add_runtime_function(a + 0x30, a + 0x41);
		pe.add_runtime_function(a + 0x41, a + 0x47);
		pe.add_runtime_function(a + 0x60, a + 0x66, a + 0x30);
		return pe;
	}
};

// A 32-bit DLL with the classes of classes_test_binary.cpp as MSVC lays
// their vtables out, each class named by its run-time type information:
//
//   Base           ~Base, First, Over(float), Over(int), Middle, Last
//   Derived        ~Derived, Derived::First, Over(float), Over(int), Middle, Last, Extra
//   Derived at +8  a thunk to Derived::Second (sub ecx, 8 / jmp), ~Derived's thunk
//   Mirror         ~Mirror
//   Mirror at +4   ~Mirror's thunk, Mirror::Start, Mirror::Slot
//
// Function i is "mov eax, i / ret" at kFunctions + 16 * i: 0 ~Base, 1
// Base::First, 2 Over(float), 3 Over(int), 4 Middle, 5 Last, 6 ~Derived,
// 7 Derived::First, 8 Extra, 9 Derived::Second, 10 the destructor thunk,
// 11 ~Mirror, 12 Mirror::Start, 13 Mirror::Slot, 14 ~Mirror's thunk.
// A table in .rdata points to Derived::Second as well, as other code
// would.
struct ClassesFixture {
	static constexpr std::uint32_t kFunctions = PeFixture::kImageBase + PeFixture::kText + 0x100;
	static constexpr std::uint32_t kSecondThunk = PeFixture::kImageBase + PeFixture::kText + 0x200;

	static constexpr std::uint32_t function(unsigned i) { return kFunctions + 16 * i; }

	struct VtableSpec {
		std::uint32_t locator_rva;
		std::uint32_t descriptor_rva;
		std::uint32_t offset;
		std::uint32_t vtable_rva; // of its first slot
		std::vector<std::uint32_t> slots;
	};

	// Which vtables to lay out: all three by default.
	static PeFixture make(bool with_base = true, bool with_derived_primary = true, std::size_t base_slots = 6) {
		PeFixture pe;
		for (unsigned i = 0; i <= 14; ++i) {
			PeFixture::put(pe.text, 0x100 + 16 * i, std::vector<std::uint8_t>{0xb8, static_cast<std::uint8_t>(i), 0, 0, 0, 0xc3});
		}
		const std::uint32_t thunk = kSecondThunk - PeFixture::kImageBase;
		PeFixture::put(pe.text, thunk - PeFixture::kText, std::vector<std::uint8_t>{0x83, 0xe9, 0x08, 0xe9});
		pe.put_relative(thunk + 4, thunk + 8, function(9) - PeFixture::kImageBase);
		pe.put_address(PeFixture::kRdata + 0x300, function(9));

		const std::uint32_t base_descriptor = PeFixture::kData + 0x10;
		const std::uint32_t derived_descriptor = PeFixture::kData + 0x40;
		PeFixture::put(pe.data, 0x18, std::string(".?AVBase@@"));
		PeFixture::put(pe.data, 0x48, std::string(".?AVDerived@@"));
		const std::uint32_t mirror_descriptor = PeFixture::kData + 0x70;
		PeFixture::put(pe.data, 0x78, std::string(".?AVMirror@@"));
		std::vector<VtableSpec> vtables;
		if (with_base) {
			std::vector<std::uint32_t> slots{function(0), function(1), function(2), function(3), function(4), function(5)};
			slots.resize(base_slots);
			vtables.push_back({PeFixture::kRdata + 0x100, base_descriptor, 0, PeFixture::kRdata + 0x204, slots});
		}
		if (with_derived_primary) {
			vtables.push_back({PeFixture::kRdata + 0x120, derived_descriptor, 0, PeFixture::kRdata + 0x244,
			                   {function(6), function(7), function(2), function(3), function(4), function(5),
			                    function(8)}});
		}
		vtables.push_back(
		    {PeFixture::kRdata + 0x140, derived_descriptor, 8, PeFixture::kRdata + 0x284, {kSecondThunk, function(10)}});
		vtables.push_back({PeFixture::kRdata + 0x160, mirror_descriptor, 0, PeFixture::kRdata + 0x2c4, {function(11)}});
		vtables.push_back({PeFixture::kRdata + 0x180, mirror_descriptor, 4, PeFixture::kRdata + 0x2e4,
		                   {function(14), function(12), function(13)}});
		for (const VtableSpec &vtable : vtables) {
			PeFixture::put32(pe.rdata, vtable.locator_rva - PeFixture::kRdata + 4, vtable.offset);
			pe.put_address(vtable.locator_rva + 12, PeFixture::kImageBase + vtable.descriptor_rva);
			pe.put_address(vtable.locator_rva + 16, PeFixture::kImageBase + PeFixture::kRdata + 0x1c0);
			pe.put_address(vtable.vtable_rva - 4, PeFixture::kImageBase + vtable.locator_rva);
			for (std::size_t i = 0; i < vtable.slots.size(); ++i) {
				pe.put_address(vtable.vtable_rva + static_cast<std::uint32_t>(4 * i), vtable.slots[i]);
			}
		}
		return pe;
	}
};

} // namespace gdr_test
