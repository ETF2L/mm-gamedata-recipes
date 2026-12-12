// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/counterparts.hpp"

#include <algorithm>

#include "check.hpp"
#include "pe_fixture.hpp"

using namespace gamedata_recipes;
using gdr_test::ClassesFixture;

namespace {

// The Linux classes of classes_test_binary and a DLL with their Windows
// vtables: the vtables pair the functions.
struct Pair {
	AnalyzedBinary linux_binary{Binary::read_file(GDR_TEST_BINARY)};
	AnalyzedBinary windows{Binary(PeImage::parse(ClassesFixture::make().build()))};
	Counterparts counterparts{linux_binary, windows};

	std::vector<Counterpart> of(const std::string &symbol) const {
		return counterparts.of(linux_binary.program.function_named(symbol));
	}
};

bool mentions(const Counterpart &candidate, const std::string &line) {
	return std::find(candidate.evidence.begin(), candidate.evidence.end(), line) != candidate.evidence.end();
}

void pairs_functions_by_their_vtable_slots() {
	const Pair pair;
	const auto first = pair.of("_ZN4Base5FirstEv");
	CHECK_EQ(first.size(), std::size_t{1});
	CHECK_EQ(first.front().address, std::uint64_t{ClassesFixture::function(1)});
	CHECK(first.front().strength == Counterpart::Strength::Strong);
	CHECK(mentions(first.front(), "vtable of Base: Linux index 2, Windows index 1"));
	// A function both classes have in their vtables.
	const auto over = pair.of("_ZN4Base4OverEi");
	CHECK_EQ(over.front().address, std::uint64_t{ClassesFixture::function(3)});
	CHECK(mentions(over.front(), "vtable of Base: Linux index 3, Windows index 3"));
	CHECK(mentions(over.front(), "vtable of Derived: Linux index 3, Windows index 3"));
	const auto extra = pair.of("_ZN7Derived5ExtraEv");
	CHECK_EQ(extra.front().address, std::uint64_t{ClassesFixture::function(8)});
	CHECK_EQ(pair.counterparts.linux_name_of(ClassesFixture::function(8)), std::string("_ZN7Derived5ExtraEv"));
}

// A slot of a second base's vtable holds a thunk on both systems: Linux
// names the function it adjusts "this" for, the Windows thunk jumps to it.
void follows_thunks_on_both_systems() {
	const Pair pair;
	const auto second = pair.of("_ZN7Derived6SecondEv");
	CHECK_EQ(second.size(), std::size_t{1});
	CHECK_EQ(second.front().address, std::uint64_t{ClassesFixture::function(9)});
	CHECK(second.front().strength == Counterpart::Strength::Strong);
	CHECK(second.front().evidence.size() == 1 && second.front().evidence.front().find("vtable of Derived at +") == 0);
}

// A Linux slot with no Windows slot pairs nothing.
void pairs_nothing_without_a_slot() {
	const Pair pair;
	CHECK(pair.of("_ZN4Base4LastEv").front().address == ClassesFixture::function(5));
	CHECK(pair.of("_Z16gdr_test_classesv").empty());
	CHECK(pair.counterparts.linux_name_of(ClassesFixture::kSecondThunk).empty());
}

} // namespace

int main() {
	RUN_TEST(pairs_functions_by_their_vtable_slots);
	RUN_TEST(follows_thunks_on_both_systems);
	RUN_TEST(pairs_nothing_without_a_slot);
	return gdr_test::exit_code();
}
