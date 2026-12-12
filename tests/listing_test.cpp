// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/listing.hpp"

#include "check.hpp"
#include "elf_fixture.hpp"
#include "pe_fixture.hpp"

using namespace gamedata_recipes;
using gdr_test::CodeFixture;
using gdr_test::CodeFixture64;

static void names_what_instructions_refer_to() {
	const Binary binary(PeImage::parse(CodeFixture::make().build()));
	const Program program = Program::analyze(binary);
	ListingNames names;
	names.describe = [](std::uint64_t address) {
		return address == CodeFixture::kB ? std::string("the getter") : std::string();
	};
	const auto listing = list_function(program, *program.function_at(CodeFixture::kA), names);
	CHECK_EQ(listing.size(), std::size_t{7});
	CHECK_EQ(listing[0].text, std::string("push ebp"));
	CHECK_EQ(listing[0].bytes.size(), std::size_t{1});
	CHECK_EQ(listing[2].address, std::uint64_t{CodeFixture::kA + 3});
	CHECK_EQ(listing[2].text, std::string("call sub_10001020"));
	CHECK_EQ(listing[2].note, std::string("the getter"));
	// The text of a string stands in the instruction itself.
	CHECK_EQ(listing[3].text, std::string("push \"hello world\""));
	CHECK_EQ(listing[3].note, std::string());
	CHECK_EQ(listing[3].numbers.size(), std::size_t{1});
	CHECK_EQ(listing[3].numbers.front().offset, 1u);
	CHECK_EQ(listing[4].text, std::string("call [Msg]"));
	CHECK_EQ(listing[4].note, std::string());
	CHECK_EQ(listing[6].text, std::string("ret"));
}

// On 64-bit, operands relative to the instruction lead to the text and to
// the import's slot; the number of the operand is the address it leads to.
static void names_what_64bit_instructions_refer_to() {
	const Binary binary(PeImage::parse(CodeFixture64::make().build()));
	const Program program = Program::analyze(binary);
	const auto listing = list_function(program, *program.function_at(CodeFixture64::kA), ListingNames{});
	CHECK_EQ(listing.size(), std::size_t{6});
	CHECK_EQ(listing[0].text, std::string("sub rsp, 0x28"));
	CHECK_EQ(listing[1].text, std::string("lea rcx, [\"hello world\"]"));
	CHECK_EQ(listing[1].numbers.size(), std::size_t{1});
	CHECK_EQ(listing[1].numbers.front().offset, 3u);
	CHECK_EQ(listing[1].numbers.front().value, static_cast<std::int64_t>(CodeFixture64::kText));
	CHECK_EQ(listing[2].text, std::string("call [Msg]"));
	CHECK_EQ(listing[3].text, std::string("call sub_180001020"));
	CHECK_EQ(listing[5].text, std::string("ret"));
}

// A Linux listing has the instruction texts of the listing Linux recipes
// match: both print with one formatter.
static void lists_linux_functions_like_recipes_see_them() {
	const Binary binary = Binary::read_file(GDR_TEST_BINARY);
	const Program program = Program::analyze(binary);
	std::size_t compared = 0;
	for (const Function &function : program.functions()) {
		const FunctionListing expected = FunctionListing::disassemble(*binary.elf(), function.name);
		const auto listing = list_function(program, function, ListingNames{});
		CHECK_EQ(listing.size(), expected.instructions().size());
		for (std::size_t i = 0; i < listing.size() && i < expected.instructions().size(); ++i) {
			CHECK_EQ(listing[i].text, expected.instructions()[i].text);
			CHECK_EQ(listing[i].numbers.size(), expected.instructions()[i].numbers.size());
		}
		++compared;
	}
	CHECK(compared > 10);
}

// A call whose distance the loader fills shows the symbol its relocation
// names, in both listings.
static void names_relocated_calls() {
	const Binary binary(ElfImage::parse(gdr_test::ElfCodeFixture::make().build()));
	const Program program = Program::analyze(binary);
	const Function &entry = program.function_named("_Z5entryv");
	const auto listing = list_function(program, entry, ListingNames{});
	const FunctionListing expected = FunctionListing::disassemble(*binary.elf(), "_Z5entryv");
	CHECK_EQ(listing.size(), expected.instructions().size());
	for (std::size_t i = 0; i < listing.size() && i < expected.instructions().size(); ++i) {
		CHECK_EQ(listing[i].text, expected.instructions()[i].text);
	}
	const auto text_at = [&](std::uint64_t address) {
		for (const auto &instruction : listing) {
			if (instruction.address == address) {
				return instruction.text;
			}
		}
		return std::string();
	};
	CHECK_EQ(text_at(gdr_test::ElfCodeFixture::kCallTarget), std::string("call target"));
	CHECK_EQ(text_at(gdr_test::ElfCodeFixture::kCallPuts), std::string("call puts"));
}

// A name longer than any fixed buffer keeps its instruction in the listing.
static void keeps_instructions_with_long_names() {
	const Binary binary(PeImage::parse(CodeFixture::make().build()));
	const Program program = Program::analyze(binary);
	const std::string long_name(5000, 'x');
	ListingNames names;
	names.name = [&](std::uint64_t address) {
		return address == CodeFixture::kB ? long_name : std::string();
	};
	const auto listing = list_function(program, *program.function_at(CodeFixture::kA), names);
	CHECK_EQ(listing.size(), std::size_t{7});
	CHECK_EQ(listing[2].text, "call " + long_name);
}

static void quotes_text_for_people() {
	CHECK_EQ(quoted_text("a \"b\"\n"), std::string("\"a \\\"b\\\"\\n\""));
	CHECK_EQ(quoted_text("abcdef", 3), std::string("\"abc...\""));
}

int main() {
	RUN_TEST(names_what_instructions_refer_to);
	RUN_TEST(names_what_64bit_instructions_refer_to);
	RUN_TEST(lists_linux_functions_like_recipes_see_them);
	RUN_TEST(names_relocated_calls);
	RUN_TEST(keeps_instructions_with_long_names);
	RUN_TEST(quotes_text_for_people);
	return gdr_test::exit_code();
}
