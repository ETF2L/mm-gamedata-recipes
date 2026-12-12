// Copyright 2026 ETF2L Contributors, davenonymous

#include "instruction.hpp"

#include "check.hpp"
#include "elf_fixture.hpp"
#include "pe_fixture.hpp"

using namespace gamedata_recipes;
using gdr_test::CodeFixture;
using gdr_test::CodeFixture64;
using gdr_test::ElfCodeFixture;
using gdr_test::PeFixture;

namespace {

std::vector<AddressField> fields_at(const Code &code, std::uint64_t address) {
	const auto instruction = code.decode(address, address + 16);
	CHECK(instruction.has_value());
	return instruction ? code.address_fields(*instruction) : std::vector<AddressField>();
}

// 32-bit Windows: absolute addresses are relocated, branches relative.
void finds_the_addresses_of_32bit_windows_code() {
	const Binary binary(PeImage::parse(CodeFixture::make().build()));
	const Code code(binary);
	// call B
	const auto call = fields_at(code, CodeFixture::kA + 3);
	CHECK_EQ(call.size(), std::size_t{1});
	CHECK(call[0].kind == AddressField::Kind::Branch);
	CHECK_EQ(call[0].offset, 1u);
	CHECK_EQ(call[0].size, 4u);
	CHECK(call[0].target == std::optional<std::uint64_t>(CodeFixture::kB));
	CHECK(call[0].moves);
	// push "hello world"
	const auto push = fields_at(code, CodeFixture::kA + 8);
	CHECK_EQ(push.size(), std::size_t{1});
	CHECK(push[0].kind == AddressField::Kind::Absolute);
	CHECK(push[0].is_immediate);
	CHECK(push[0].target == std::optional<std::uint64_t>(CodeFixture::kText));
	CHECK(push[0].moves);
	// call [Msg]: the slot of the import.
	const auto import = fields_at(code, CodeFixture::kA + 0x0d);
	CHECK_EQ(import.size(), std::size_t{1});
	CHECK(import[0].kind == AddressField::Kind::Absolute);
	CHECK(!import[0].is_immediate);
	CHECK_EQ(import[0].offset, 2u);
	CHECK(import[0].target == std::optional<std::uint64_t>(PeFixture::kMsgSlot));
	// mov eax, [ecx+0xc0]: a member, no address.
	CHECK(fields_at(code, CodeFixture::kB).empty());
	// mov eax, 1: a number, no address.
	CHECK(fields_at(code, CodeFixture::kD).empty());
}

void follows_branches() {
	const Binary binary(PeImage::parse(CodeFixture::make().build()));
	const Code code(binary);
	const auto call = code.decode(CodeFixture::kA + 3, CodeFixture::kA + 0x20);
	CHECK(call.has_value() && code.flow(*call) == Flow::Call);
	CHECK(call.has_value() && code.branch_target(*call) == std::optional<std::uint64_t>(CodeFixture::kB));
	const auto ret = code.decode(CodeFixture::kA + 0x14, CodeFixture::kA + 0x20);
	CHECK(ret.has_value() && code.flow(*ret) == Flow::Stop);
	CHECK(ret.has_value() && !code.branch_target(*ret));
	// The end limits the instruction; data is no code.
	CHECK(!code.decode(CodeFixture::kA + 3, CodeFixture::kA + 5));
	CHECK(!code.decode(CodeFixture::kText, CodeFixture::kText + 16));
}

// 64-bit Windows: data is reached relative to the instruction.
void finds_the_addresses_of_64bit_windows_code() {
	const Binary binary(PeImage::parse(CodeFixture64::make().build()));
	const Code code(binary);
	const auto lea = fields_at(code, CodeFixture64::kA + 4);
	CHECK_EQ(lea.size(), std::size_t{1});
	CHECK(lea[0].kind == AddressField::Kind::RipRelative);
	CHECK_EQ(lea[0].offset, 3u);
	CHECK_EQ(lea[0].size, 4u);
	CHECK(lea[0].target == std::optional<std::uint64_t>(CodeFixture64::kText));
	CHECK(lea[0].moves);
	const auto import = fields_at(code, CodeFixture64::kA + 0x0b);
	CHECK_EQ(import.size(), std::size_t{1});
	CHECK(import[0].kind == AddressField::Kind::RipRelative);
	CHECK(import[0].target == std::optional<std::uint64_t>(CodeFixture64::kMsgSlot));
	// je Cold: a four-byte distance moves, a one-byte one does not.
	const auto jump = fields_at(code, CodeFixture64::kC + 2);
	CHECK_EQ(jump.size(), std::size_t{1});
	CHECK(jump[0].kind == AddressField::Kind::Branch);
	CHECK(jump[0].target == std::optional<std::uint64_t>(CodeFixture64::kCold));
	CHECK(jump[0].moves);
}

// 32-bit Linux code built without -fPIC: the loader fills the distance of
// a call, and the relocation names what it calls.
void reads_relocated_calls() {
	const Binary binary(ElfImage::parse(ElfCodeFixture::make().build()));
	const Code code(binary);
	const auto call = fields_at(code, ElfCodeFixture::kCallTarget);
	CHECK_EQ(call.size(), std::size_t{1});
	CHECK(call[0].kind == AddressField::Kind::Branch);
	CHECK_EQ(call[0].symbol, std::string("target"));
	CHECK(call[0].target == std::optional<std::uint64_t>(ElfCodeFixture::kTarget));
	CHECK(call[0].moves);
	const auto import = fields_at(code, ElfCodeFixture::kCallPuts);
	CHECK_EQ(import.size(), std::size_t{1});
	CHECK_EQ(import[0].symbol, std::string("puts"));
	CHECK(!import[0].target);
	const auto instruction = code.decode(ElfCodeFixture::kCallPuts, ElfCodeFixture::kEntryEnd);
	CHECK(instruction.has_value() && !code.branch_target(*instruction));
	// A distance without relocation.
	const auto thunk = fields_at(code, ElfCodeFixture::kEntry + 7);
	CHECK_EQ(thunk.size(), std::size_t{1});
	CHECK(thunk[0].symbol.empty());
	CHECK(thunk[0].target == std::optional<std::uint64_t>(ElfCodeFixture::kThunk));
	// Data relative to the GOT is no address field: the GOT's address is
	// in a register.
	CHECK(fields_at(code, ElfCodeFixture::kLea).empty());
}

} // namespace

int main() {
	RUN_TEST(finds_the_addresses_of_32bit_windows_code);
	RUN_TEST(follows_branches);
	RUN_TEST(finds_the_addresses_of_64bit_windows_code);
	RUN_TEST(reads_relocated_calls);
	return gdr_test::exit_code();
}
