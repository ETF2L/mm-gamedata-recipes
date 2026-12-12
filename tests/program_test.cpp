// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/program.hpp"

#include <algorithm>
#include <utility>

#include "check.hpp"
#include "elf_fixture.hpp"
#include "pe_fixture.hpp"

using namespace gamedata_recipes;
using gdr_test::CodeFixture;
using gdr_test::CodeFixture64;
using gdr_test::ElfCodeFixture;
using gdr_test::ElfFixture;
using gdr_test::PeFixture;

static void finds_windows_functions() {
	const Binary binary(PeImage::parse(CodeFixture::make().build()));
	const Program program = Program::analyze(binary);
	// A, D and E by the pointers to them, B by A's call, C by the padding
	// before it.
	CHECK_EQ(program.functions().size(), std::size_t{5});
	const Function *a = program.function_at(CodeFixture::kA);
	CHECK(a != nullptr);
	CHECK_EQ(a->end, std::uint64_t{CodeFixture::kA + 0x15});
	CHECK(program.function_at(CodeFixture::kB) != nullptr);
	CHECK(program.function_at(CodeFixture::kC) != nullptr);
	CHECK(program.function_at(CodeFixture::kB + 2) == nullptr);
	CHECK(program.function_containing(CodeFixture::kB + 2) == program.function_at(CodeFixture::kB));
	// The padding between functions belongs to none.
	CHECK(program.function_containing(CodeFixture::kA + 0x18) == nullptr);
	CHECK_EQ(program.label_of(*program.function_at(CodeFixture::kB)), std::string("sub_10001020"));
	CHECK_EQ(program.instructions_of(*a).size(), std::size_t{7});
}

static void collects_references() {
	const Binary binary(PeImage::parse(CodeFixture::make().build()));
	const Program program = Program::analyze(binary);
	const auto [first, last] = program.references_from(*program.function_at(CodeFixture::kA));
	CHECK_EQ(last - first, std::ptrdiff_t{3});
	CHECK(first[0].kind == Reference::Kind::Call);
	CHECK_EQ(first[0].target, std::uint64_t{CodeFixture::kB});
	CHECK(first[1].kind == Reference::Kind::Data);
	CHECK_EQ(first[1].target, std::uint64_t{CodeFixture::kText});
	CHECK_EQ(first[2].target, std::uint64_t{PeFixture::kMsgSlot});
	const auto callers = program.references_to(CodeFixture::kB);
	CHECK_EQ(callers.size(), std::size_t{1});
	CHECK_EQ(callers.front()->from, std::uint64_t{CodeFixture::kA + 3});
	CHECK(program.references_to(CodeFixture::kC).empty());
}

// The 64-bit function table starts functions that nothing else leads to,
// covers code no jump reaches, and starts nothing at a part that chains to
// another.
static void finds_64bit_functions() {
	const Binary binary(PeImage::parse(CodeFixture64::make().build()));
	const Program program = Program::analyze(binary);
	const Function *a = program.function_at(CodeFixture64::kA);
	CHECK(a != nullptr);
	CHECK_EQ(a->end, CodeFixture64::kAEnd);
	CHECK(program.function_at(CodeFixture64::kB) != nullptr);
	const Function *c = program.function_at(CodeFixture64::kC);
	CHECK(c != nullptr);
	CHECK_EQ(c->end, CodeFixture64::kCEnd);
	const auto instructions = program.instructions_of(*c);
	CHECK(std::find(instructions.begin(), instructions.end(), CodeFixture64::kCUnreached) != instructions.end());
	CHECK(program.function_at(CodeFixture64::kD) != nullptr);
	CHECK(program.function_at(CodeFixture64::kCold) == nullptr);
	CHECK(program.function_containing(CodeFixture64::kCold) != nullptr);
}

static void collects_64bit_references() {
	const Binary binary(PeImage::parse(CodeFixture64::make().build()));
	const Program program = Program::analyze(binary);
	const auto [first, last] = program.references_from(*program.function_at(CodeFixture64::kA));
	CHECK_EQ(last - first, std::ptrdiff_t{3});
	// Operands relative to the instruction name data.
	CHECK(first[0].kind == Reference::Kind::Data);
	CHECK_EQ(first[0].from, CodeFixture64::kA + 4);
	CHECK_EQ(first[0].target, CodeFixture64::kText);
	CHECK(first[1].kind == Reference::Kind::Data);
	CHECK_EQ(first[1].target, CodeFixture64::kMsgSlot);
	CHECK(first[2].kind == Reference::Kind::Call);
	CHECK_EQ(first[2].target, CodeFixture64::kB);
}

// 32-bit code built with -fPIC reaches its data relative to the GOT, whose
// address a register holds after the pc thunk, or a stack slot it was
// spilled to.
static void follows_the_got_in_32bit_code() {
	const Binary binary(ElfImage::parse(ElfCodeFixture::make().build()));
	CHECK(!binary.is_windows());
	CHECK(!binary.is_64bit());
	CHECK(binary.pointer_at(ElfCodeFixture::kPointer) == std::optional<std::uint64_t>(ElfCodeFixture::kEntry));
	CHECK(binary.is_relocated(ElfCodeFixture::kPointer));
	const Program program = Program::analyze(binary);
	const Function *entry = program.function_at(ElfCodeFixture::kEntry);
	CHECK(entry != nullptr);
	CHECK_EQ(entry->name, std::string("_Z5entryv"));
	CHECK_EQ(entry->end, std::uint64_t{ElfCodeFixture::kEntryEnd});
	std::vector<std::pair<std::uint64_t, std::uint64_t>> data;
	const auto [first, last] = program.references_from(*entry);
	for (const Reference *reference = first; reference != last; ++reference) {
		if (reference->kind == Reference::Kind::Data) {
			data.emplace_back(reference->from, reference->target);
		}
	}
	const std::vector<std::pair<std::uint64_t, std::uint64_t>> expected{
	    {ElfCodeFixture::kLea, ElfCodeFixture::kText},
	    {ElfCodeFixture::kReadByEbx, ElfFixture::kData + 0x10},
	    {ElfCodeFixture::kReadByEcx, ElfFixture::kData + 0x14},
	};
	CHECK(data == expected);
	CHECK(first != last && first->kind == Reference::Kind::Call);
	CHECK_EQ(first->target, std::uint64_t{ElfCodeFixture::kThunk});
}

static void finds_functions_by_symbol() {
	const Binary binary(ElfImage::parse(ElfCodeFixture::make().build()));
	const Program program = Program::analyze(binary);
	CHECK_EQ(program.function_named("_Z5entryv").address, std::uint64_t{ElfCodeFixture::kEntry});
	CHECK_EQ(program.functions_named("target").size(), std::size_t{1});
	CHECK(program.functions_named("nothing").empty());
	CHECK_THROWS(program.function_named("nothing"), ProgramError, "the Linux binary has no function nothing");
	// A variable is no function.
	CHECK_THROWS(program.function_named("_GLOBAL_OFFSET_TABLE_"), ProgramError, "no function");
	// Two local functions of one name, in two source files.
	const auto helpers = program.functions_named("helper");
	CHECK_EQ(helpers.size(), std::size_t{2});
	CHECK_EQ(helpers[0]->address, std::uint64_t{ElfCodeFixture::kHelper1});
	CHECK_EQ(helpers[1]->address, std::uint64_t{ElfCodeFixture::kHelper2});
	CHECK_THROWS(program.function_named("helper"), ProgramError, "symbol helper is defined at several addresses");
	CHECK_EQ(binary.symbols_named("helper").size(), std::size_t{2});
}

static void names_no_windows_function() {
	const Binary binary(PeImage::parse(CodeFixture::make().build()));
	const Program program = Program::analyze(binary);
	CHECK(binary.symbols_named("Msg").empty());
	CHECK(program.functions_named("Msg").empty());
	CHECK_THROWS(program.function_named("Msg"), ProgramError, "the Windows binary has no function Msg");
}

static void knows_its_own_functions_and_references() {
	const Binary binary(PeImage::parse(CodeFixture::make().build()));
	const Program program = Program::analyze(binary);
	const Program other = Program::analyze(binary);
	const Function &a = *program.function_at(CodeFixture::kA);
	CHECK_EQ(program.index_of(a), 0u);
	CHECK_THROWS(other.index_of(a), ProgramError, "is not of this program");
	CHECK_THROWS(other.references_from(a), ProgramError, "is not of this program");
	const Function copy = a;
	CHECK_THROWS(program.index_of(copy), ProgramError, "is not of this program");
	const auto [first, last] = program.references_from(a);
	CHECK(first != last);
	CHECK(&program.function_of(*first) == &a);
	CHECK_THROWS(other.function_of(*first), ProgramError, "is not of this program");
}

// A function symbol whose size runs past the code ends with the code.
static void cuts_linux_functions_at_the_end_of_the_code() {
	gdr_test::ElfFixture elf = ElfCodeFixture::make();
	elf.add_symbol("_Z4longv", ElfFixture::kText + ElfFixture::kPage - 2, 0x100, true);
	const Binary binary(ElfImage::parse(elf.build()));
	const Program program = Program::analyze(binary);
	const Function &function = program.function_named("_Z4longv");
	CHECK_EQ(function.end, std::uint64_t{ElfFixture::kText + ElfFixture::kPage});
	CHECK_EQ(program.instructions_of(function).size(), std::size_t{2});
}

// A call whose distance the loader fills calls the function its relocation
// names; a call of an imported function leads nowhere in the binary.
static void follows_relocated_calls() {
	const Binary binary(ElfImage::parse(ElfCodeFixture::make().build()));
	const Program program = Program::analyze(binary);
	const auto [first, last] = program.references_from(program.function_named("_Z5entryv"));
	std::vector<std::pair<std::uint64_t, std::uint64_t>> calls;
	for (const Reference *reference = first; reference != last; ++reference) {
		if (reference->kind == Reference::Kind::Call) {
			calls.emplace_back(reference->from, reference->target);
		}
	}
	const std::vector<std::pair<std::uint64_t, std::uint64_t>> expected{
	    {ElfCodeFixture::kEntry + 7, ElfCodeFixture::kThunk},
	    {ElfCodeFixture::kCallTarget, ElfCodeFixture::kTarget},
	};
	CHECK(calls == expected);
	CHECK_EQ(program.references_to(ElfCodeFixture::kTarget).size(), std::size_t{1});
}

int main() {
	RUN_TEST(finds_windows_functions);
	RUN_TEST(collects_references);
	RUN_TEST(finds_64bit_functions);
	RUN_TEST(collects_64bit_references);
	RUN_TEST(follows_the_got_in_32bit_code);
	RUN_TEST(finds_functions_by_symbol);
	RUN_TEST(names_no_windows_function);
	RUN_TEST(knows_its_own_functions_and_references);
	RUN_TEST(cuts_linux_functions_at_the_end_of_the_code);
	RUN_TEST(follows_relocated_calls);
	return gdr_test::exit_code();
}
