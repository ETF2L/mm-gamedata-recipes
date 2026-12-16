// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/windows_recipes.hpp"

#include "check.hpp"
#include "pe_fixture.hpp"

using namespace gamedata_recipes;
using gdr_test::ClassesFixture;
using gdr_test::CodeFixture;

namespace {

// The DLL of the fixture next to a Linux binary that has nothing to do
// with it: what names a function without a counterpart can be tested.
struct Binaries {
	AnalyzedBinary windows{Binary(PeImage::parse(CodeFixture::make().build()))};
	AnalyzedBinary linux_binary{Binary::read_file(GDR_TEST_BINARY)};
	Counterparts counterparts{linux_binary, windows};
	WindowsPair pair{windows, linux_binary, counterparts};
};

const PlatformRecipe &on_windows(const std::vector<Recipe> &recipes) {
	return recipes.front().platforms.at(Platform::Windows);
}

const MemberStep &windows_member(const std::vector<Recipe> &recipes) {
	return std::get<MemberStep>(on_windows(recipes).readings.front().how);
}

FunctionRef by_text(const std::string &text) {
	return {FunctionRef::Text{text}};
}

void names_a_function_by_its_text() {
	const Binaries binaries;
	CHECK_EQ(windows_function(binaries.pair, by_text("hello world")).address, std::uint64_t{CodeFixture::kA});
	CHECK_THROWS(windows_function(binaries.pair, by_text("hello")), RecipeError, "0 Windows functions refer to the text");
	CHECK_THROWS(windows_function(binaries.pair, FunctionRef{}), RecipeError, "no function is named");
	CHECK_THROWS(windows_function(binaries.pair, {"_ZN7Nothing4hereEv"}), RecipeError, "has no function");
	// The Linux binary has Base::First, the DLL nothing like it.
	CHECK_THROWS(windows_function(binaries.pair, {"_ZN4Base5FirstEv"}), RecipeError, "Windows counterpart");
	// An empty symbol is the entry's own.
	CHECK_THROWS(windows_function(binaries.pair, FunctionRef{}, "_ZN4Base5FirstEv"), RecipeError,
	             "Windows counterpart of _ZN4Base5FirstEv");
}

void lists_landmarks_in_the_text() {
	const Binaries binaries;
	const Function &function = *binaries.windows.program.function_at(CodeFixture::kA);
	const FunctionListing listing = windows_pattern_listing(binaries.pair, function, "A");
	CHECK_EQ(listing.text(), std::string("push ebp\n"
	                                     "mov ebp, esp\n"
	                                     "call sub_10001020\n"
	                                     "push \"hello world\"\n"
	                                     "call [Msg]\n"
	                                     "pop ebp\n"
	                                     "ret\n"));
	CHECK_EQ(listing.size(), std::uint64_t{0x15});
}

void reads_a_member_in_a_function_named_by_its_call() {
	const Binaries binaries;
	const auto recipes = parse_recipes("[\"m\"]\n"
	                                   "library = \"server\"\n"
	                                   "[\"m\".windows]\n"
	                                   "via_text = \"hello world\"\n"
	                                   "via_pattern = '^(call) sub_'\n"
	                                   "pattern = '^mov eax, \\[ecx\\+(0x[0-9a-f]+)\\]\\nret$'\n");
	const WindowsMemberValue found =
	    windows_member_value(binaries.pair, windows_member(recipes));
	CHECK_EQ(found.value, 0xc0L);
	CHECK_EQ(found.function->address, std::uint64_t{CodeFixture::kB});
	// The instruction the pattern marks must call a function.
	const auto no_call = parse_recipes("[\"m\"]\n"
	                                   "library = \"server\"\n"
	                                   "windows = { via_text = \"hello world\", via_pattern = '^(pop) ', pattern = '(x)' }\n");
	CHECK_THROWS(windows_member_value(binaries.pair, windows_member(no_call)), RecipeError,
	             "calls no function directly");
}

void finds_the_place_of_an_instruction() {
	const Binaries binaries;
	const auto recipes = parse_recipes("[\"p\"]\n"
	                                   "library = \"server\"\n"
	                                   "[\"p\".windows]\n"
	                                   "text = \"hello world\"\n"
	                                   "value = \"position\"\n"
	                                   "pattern = 'push \"hello world\"\\n(call) \\[Msg\\]$'\n");
	const WindowsMemberValue found =
	    windows_member_value(binaries.pair, windows_member(recipes));
	CHECK_EQ(found.value, 0xdL);
	CHECK_EQ(found.function->address, std::uint64_t{CodeFixture::kA});
}

void makes_the_signature_of_a_named_function() {
	const Binaries binaries;
	const auto recipes = parse_recipes("[\"s\"]\n"
	                                   "library = \"server\"\n"
	                                   "windows = { text = \"hello world\" }\n");
	const WindowsSignature made = windows_signature(binaries.pair, on_windows(recipes).signature->function, "");
	CHECK_EQ(made.function->address, std::uint64_t{CodeFixture::kA});
	CHECK_EQ(find_signature(binaries.windows.binary, made.signature, 2).size(), std::size_t{1});
	// B's code is in the DLL twice.
	const auto twice = parse_recipes("[\"s\"]\n"
	                                 "library = \"server\"\n"
	                                 "windows = { via_text = \"hello world\", via_pattern = '^(call) sub_' }\n");
	CHECK_THROWS(windows_signature(binaries.pair, on_windows(twice).signature->function, ""), RecipeError,
	             "no unique signature");
}

} // namespace

// The test library next to the DLL that lays out its classes Base and
// Derived as MSVC does: Derived's second vtable, of its Other part, starts
// with the thunk to Derived::Second.
struct ClassBinaries {
	AnalyzedBinary windows{Binary(PeImage::parse(ClassesFixture::make().build()))};
	AnalyzedBinary linux_binary{Binary::read_file(GDR_TEST_BINARY)};
	Counterparts counterparts{linux_binary, windows};
	WindowsPair pair{windows, linux_binary, counterparts};
};

void translates_the_index_in_the_vtable_of_a_part() {
	const ClassBinaries binaries;
	CHECK_EQ(windows_vtable_index(binaries.pair, VtableStep{"_ZTV7Derived", "_ZN7Derived5ExtraEv"}), 6L);
	// Base's part is the primary one.
	CHECK_EQ(windows_vtable_index(binaries.pair, VtableStep{"_ZTV7Derived", "_ZN7Derived5ExtraEv", "_ZTI4Base"}), 6L);
	CHECK_EQ(windows_vtable_index(binaries.pair, VtableStep{"_ZTV7Derived", "_ZN7Derived6SecondEv", "_ZTI5Other"}),
	         0L);
	CHECK_THROWS(windows_vtable_index(binaries.pair, VtableStep{"_ZTV7Derived", "_ZN7Derived6SecondEv"}), RecipeError,
	             "_ZN7Derived6SecondEv has no slot in the Windows vtable of Derived: it overrides a function of a "
	             "second base class and is in that base's vtable only; add part = \"Other\" to count in that "
	             "base's vtable");
	CHECK_THROWS(windows_vtable_index(binaries.pair, VtableStep{"_ZTV7Derived", "_ZN7Derived5ExtraEv", "_ZTI5Other"}),
	             RecipeError, "fills 0 slots of the Other part of _ZTV7Derived, not one");
}

int main() {
	RUN_TEST(names_a_function_by_its_text);
	RUN_TEST(lists_landmarks_in_the_text);
	RUN_TEST(reads_a_member_in_a_function_named_by_its_call);
	RUN_TEST(finds_the_place_of_an_instruction);
	RUN_TEST(makes_the_signature_of_a_named_function);
	RUN_TEST(translates_the_index_in_the_vtable_of_a_part);
	return gdr_test::exit_code();
}
