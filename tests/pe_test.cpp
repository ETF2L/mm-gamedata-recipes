// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/pe.hpp"

#include "check.hpp"
#include "pe_fixture.hpp"

using namespace gamedata_recipes;
using gdr_test::CodeFixture;
using gdr_test::CodeFixture64;
using gdr_test::PeFixture;

static void reads_sections_by_address() {
	const PeImage image = PeImage::parse(CodeFixture::make().build());
	CHECK(!image.is_64bit());
	CHECK_EQ(image.pointer_size(), 4u);
	CHECK_EQ(image.image_base(), std::uint64_t{PeFixture::kImageBase});
	CHECK_EQ(image.sections().size(), std::size_t{4});
	CHECK_EQ(image.sections()[0].name, std::string(".text"));
	CHECK(image.sections()[0].executable);
	CHECK(!image.sections()[1].executable);
	CHECK(image.sections()[2].writable);
	const std::uint8_t *code = image.data_at(CodeFixture::kA, 3);
	CHECK(code != nullptr && code[0] == 0x55 && code[1] == 0x8b && code[2] == 0xec);
	CHECK(image.data_at(PeFixture::kImageBase + 0x9000, 1) == nullptr);
	// A range that leaves its section is not there.
	CHECK(image.data_at(PeFixture::kImageBase + PeFixture::kText + PeFixture::kPage - 2, 4) == nullptr);
}

static void names_imports_by_their_slot() {
	const PeImage image = PeImage::parse(CodeFixture::make().build());
	const std::vector<std::string> names = image.names_at(PeFixture::kMsgSlot);
	CHECK_EQ(names.size(), std::size_t{1});
	CHECK_EQ(names.front(), std::string("Msg"));
	CHECK(image.names_at(CodeFixture::kA).empty());
	// An import by ordinal (bit 31 of a 32-bit thunk) is named by its DLL.
	const std::vector<std::string> ordinal = image.names_at(PeFixture::kMsgSlot + 4);
	CHECK_EQ(ordinal.size(), std::size_t{1});
	CHECK_EQ(ordinal.front(), std::string("tier0.dll#7"));
}

static void reads_a_64bit_image() {
	const PeFixture fixture = CodeFixture64::make();
	const PeImage image = PeImage::parse(fixture.build());
	CHECK(image.is_64bit());
	CHECK_EQ(image.pointer_size(), 8u);
	CHECK_EQ(image.image_base(), PeFixture::kImageBase64);
	CHECK_EQ(image.sections().size(), std::size_t{4});
	const std::uint8_t *code = image.data_at(CodeFixture64::kA, 4);
	CHECK(code != nullptr && code[0] == 0x48 && code[1] == 0x83 && code[2] == 0xec && code[3] == 0x28);
	// Eight-byte thunks; an import by ordinal has bit 63 set.
	CHECK(image.names_at(fixture.msg_slot()) == std::vector<std::string>{"Msg"});
	CHECK(image.names_at(fixture.ordinal_slot()) == std::vector<std::string>{"tier0.dll#7"});
	// DIR64 relocations.
	CHECK_EQ(image.relocation_sites().size(), std::size_t{1});
	CHECK(image.is_relocated(CodeFixture64::kTable));
	CHECK(!image.is_relocated(CodeFixture64::kTable + 4));
}

static void reads_the_64bit_function_table() {
	const PeImage image = PeImage::parse(CodeFixture64::make().build());
	const auto &entries = image.runtime_functions();
	CHECK_EQ(entries.size(), std::size_t{4});
	CHECK_EQ(entries[0].begin, CodeFixture64::kA);
	CHECK_EQ(entries[0].end, CodeFixture64::kAEnd);
	CHECK_EQ(entries[0].parent, CodeFixture64::kA);
	CHECK_EQ(entries[1].begin, CodeFixture64::kC);
	CHECK_EQ(entries[1].parent, CodeFixture64::kC);
	CHECK_EQ(entries[2].begin, CodeFixture64::kD);
	CHECK_EQ(entries[2].parent, CodeFixture64::kD);
	// The part whose unwind information chains to C belongs to C.
	CHECK_EQ(entries[3].begin, CodeFixture64::kCold);
	CHECK_EQ(entries[3].parent, CodeFixture64::kC);
}

static void knows_what_the_loader_relocates() {
	const PeImage image = PeImage::parse(CodeFixture::make().build());
	CHECK(image.is_relocated(CodeFixture::kA + 0x09));
	CHECK(image.is_relocated(CodeFixture::kTable));
	CHECK(!image.is_relocated(CodeFixture::kA + 0x04));
	CHECK_EQ(image.relocation_sites().size(), std::size_t{5});
	CHECK(image.runtime_functions().empty());
}

static void rejects_what_is_no_dll() {
	CHECK_THROWS(PeImage::parse({0x7f, 'E', 'L', 'F'}), PeError, "");
	std::vector<std::uint8_t> truncated = CodeFixture::make().build();
	truncated.resize(0x600);
	CHECK_THROWS(PeImage::parse(truncated), PeError, "ends past the file");
	std::vector<std::uint8_t> other_machine = CodeFixture::make().build();
	PeFixture::put16(other_machine, 0x44, 0x1c0);
	CHECK_THROWS(PeImage::parse(other_machine), PeError, "not an x86 or x86-64 PE image");
}

int main() {
	RUN_TEST(reads_sections_by_address);
	RUN_TEST(names_imports_by_their_slot);
	RUN_TEST(reads_a_64bit_image);
	RUN_TEST(reads_the_64bit_function_table);
	RUN_TEST(knows_what_the_loader_relocates);
	RUN_TEST(rejects_what_is_no_dll);
	return gdr_test::exit_code();
}
