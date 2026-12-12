// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/signature.hpp"

#include "check.hpp"
#include "pe_fixture.hpp"

using namespace gamedata_recipes;
using gdr_test::CodeFixture;
using gdr_test::CodeFixture64;
using gdr_test::PeFixture;

static void parses_like_sourcemod() {
	const Signature signature = parse_signature("\\x55\\x8B\\xec*A\\x2A");
	CHECK_EQ(signature.bytes.size(), std::size_t{6});
	CHECK_EQ(int{signature.bytes[2]}, 0xec);
	CHECK_EQ(int{signature.bytes[3]}, 0x2a);
	CHECK_EQ(int{signature.bytes[4]}, int{'A'});
	CHECK_EQ(signature.fixed_count(), std::size_t{4});
	CHECK_EQ(signature.text(), std::string("\\x55\\x8B\\xEC\\x2A\\x41\\x2A"));
	CHECK_THROWS(parse_signature(""), SignatureError, "empty");
	CHECK_THROWS(parse_signature("@_ZN3FooC1Ev"), SignatureError, "names a symbol");
}

static void finds_matches_with_wildcards() {
	const Binary binary(PeImage::parse(CodeFixture::make().build()));
	const auto getters = find_signature(binary, parse_signature("\\x8B\\x81\\x2A\\x00\\x00\\x00\\xC3"), 16);
	CHECK_EQ(getters.size(), std::size_t{2});
	CHECK_EQ(getters.front(), std::uint64_t{CodeFixture::kB});
	CHECK_EQ(find_signature(binary, parse_signature("\\x8B\\x81\\x2A\\x00\\x00\\x00\\xC3"), 1).size(), std::size_t{1});
	CHECK(find_signature(binary, parse_signature("\\x8B\\x81\\xC1"), 16).empty());
	// Wildcards alone match nothing.
	CHECK(find_signature(binary, parse_signature("\\x2A\\x2A"), 16).empty());
}

static void sees_relocated_bytes() {
	const Binary binary(PeImage::parse(CodeFixture::make().build()));
	// push "hello world" with its address spelled out, and with wildcards.
	CHECK(covers_relocation(binary, parse_signature("\\x55\\x8B\\xEC\\xE8\\x2A\\x2A\\x2A\\x2A\\x68\\x10\\x20\\x00\\x10"),
	                        CodeFixture::kA));
	CHECK(!covers_relocation(binary, parse_signature("\\x55\\x8B\\xEC\\xE8\\x2A\\x2A\\x2A\\x2A\\x68\\x2A\\x2A\\x2A\\x2A"),
	                         CodeFixture::kA));
}

static void makes_a_unique_signature() {
	const Binary binary(PeImage::parse(CodeFixture::make().build()));
	const Program program = Program::analyze(binary);
	const MadeSignature made = make_signature(program, CodeFixture::kA);
	// Whole instructions until eight bytes are fixed; the call's distance,
	// the text's address and the import's slot are wildcards.
	CHECK_EQ(made.signature.text(),
	         std::string("\\x55\\x8B\\xEC\\xE8\\x2A\\x2A\\x2A\\x2A\\x68\\x2A\\x2A\\x2A\\x2A\\xFF\\x15\\x2A\\x2A\\x2A\\x2A\\x5D"));
	CHECK_EQ(made.match_count, std::size_t{1});
	// A short function gives all it has.
	const MadeSignature small = make_signature(program, CodeFixture::kD);
	CHECK_EQ(small.signature.text(), std::string("\\xB8\\x01\\x00\\x00\\x00\\xC3"));
	CHECK_EQ(small.match_count, std::size_t{1});
}

// On 64-bit, displacements relative to the instruction become wildcards
// as well.
static void makes_a_64bit_signature() {
	const Binary binary(PeImage::parse(CodeFixture64::make().build()));
	const Program program = Program::analyze(binary);
	const MadeSignature made = make_signature(program, CodeFixture64::kA);
	CHECK_EQ(made.signature.text(),
	         std::string("\\x48\\x83\\xEC\\x28\\x48\\x8D\\x0D\\x2A\\x2A\\x2A\\x2A\\xFF\\x15"));
	CHECK_EQ(made.match_count, std::size_t{1});
	const MadeSignature getter = make_signature(program, CodeFixture64::kB);
	CHECK_EQ(getter.signature.text(), std::string("\\x48\\x8B\\x81\\xC0\\x00\\x00\\x00\\xC3"));
}

static void reports_code_that_is_there_twice() {
	const Binary binary(PeImage::parse(CodeFixture::make().build()));
	const Program program = Program::analyze(binary);
	const MadeSignature made = make_signature(program, CodeFixture::kB);
	CHECK_EQ(made.match_count, std::size_t{2});
	CHECK_THROWS(make_signature(program, CodeFixture::kB + 1), SignatureError, "not the start of an instruction");
	CHECK_THROWS(make_signature(program, CodeFixture::kA + 0x18), SignatureError, "no function holds");
}

int main() {
	RUN_TEST(parses_like_sourcemod);
	RUN_TEST(finds_matches_with_wildcards);
	RUN_TEST(sees_relocated_bytes);
	RUN_TEST(makes_a_unique_signature);
	RUN_TEST(makes_a_64bit_signature);
	RUN_TEST(reports_code_that_is_there_twice);
	return gdr_test::exit_code();
}
