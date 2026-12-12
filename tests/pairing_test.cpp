// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/pairing.hpp"

#include "check.hpp"
#include "pe_fixture.hpp"

using namespace gamedata_recipes;
using gdr_test::ClassesFixture;

namespace {

// The Linux classes of classes_test_binary and a DLL with their Windows
// vtables.
struct BothSystems {
	explicit BothSystems(gdr_test::PeFixture windows_fixture)
	    : windows(PeImage::parse(windows_fixture.build())), windows_classes(Classes::read(windows)) {}

	Binary linux_binary = Binary::read_file(GDR_TEST_BINARY);
	Classes linux_classes = Classes::read(linux_binary);
	VtableTranslator translator{linux_classes};
	Binary windows;
	Classes windows_classes;

	std::vector<VtablePair> pairs(const std::string &class_name) {
		return pair_class_vtables(class_name, translator, linux_classes, windows_classes);
	}
};

} // namespace

static void reads_what_symbols_declare() {
	CHECK_EQ(method_signature("_ZN11CBaseEntity8TeleportEPK6VectorPK6QAngleS2_"),
	         std::string("Teleport(Vector const*, QAngle const*, Vector const*)"));
	CHECK_EQ(method_name("_ZN11CBaseEntity8TeleportEPK6VectorPK6QAngleS2_"), std::string("Teleport"));
	CHECK_EQ(method_signature("_ZNK11CBaseClient9GetUserIDEv"), std::string("GetUserID() const"));
	CHECK_EQ(method_signature("_ZN11CBaseEntityD0Ev"), std::string("~"));
	CHECK_EQ(method_signature("_ZN11CBaseEntityD1Ev"), std::string("~"));
	CHECK_EQ(thunk_target("_ZThn4_N11CBaseClient9ReconnectEv"), std::string("_ZN11CBaseClient9ReconnectEv"));
	CHECK_EQ(thunk_target("_ZN11CBaseClient9ReconnectEv"), std::string("_ZN11CBaseClient9ReconnectEv"));
	CHECK_EQ(method_name("_ZThn4_N11CBaseClient9ReconnectEv"), std::string("Reconnect"));
}

// Linux: ~Base, ~Base, First, Over(int), Middle, Over(float), Last.
// Windows: ~Base, First, Over(float), Over(int), Middle, Last.
static void orders_slots_like_msvc() {
	const Binary binary = Binary::read_file(GDR_TEST_BINARY);
	const Classes classes = Classes::read(binary);
	VtableTranslator translator(classes);
	const std::vector<std::size_t> base = translator.windows_order(*classes.primary_of("Base"));
	CHECK(base == (std::vector<std::size_t>{1, 2, 5, 3, 4, 6}));
	// Derived adds Second, which overrides a function of its second base
	// and so has no slot in the first vtable on Windows, and Extra.
	const std::vector<std::size_t> derived = translator.windows_order(*classes.primary_of("Derived"));
	CHECK(derived == (std::vector<std::size_t>{1, 2, 5, 3, 4, 6, 8}));
	// The vtable of the second base: Second, then one destructor.
	const std::vector<std::size_t> second = translator.windows_order(*classes.of_class("Derived")[1]);
	CHECK(second == (std::vector<std::size_t>{0, 2}));
}

static void names_slots() {
	const Binary binary = Binary::read_file(GDR_TEST_BINARY);
	const Classes classes = Classes::read(binary);
	VtableTranslator translator(classes);
	const std::vector<std::string> symbols = translator.slot_symbols(*classes.primary_of("Derived"));
	CHECK_EQ(symbols.size(), std::size_t{9});
	CHECK_EQ(method_signature(symbols[0]), std::string("~"));
	CHECK_EQ(symbols[2], std::string("_ZN7Derived5FirstEv"));
	CHECK_EQ(symbols[3], std::string("_ZN4Base4OverEi"));
	CHECK_EQ(symbols[7], std::string("_ZN7Derived6SecondEv"));
}

// Each Linux vtable pairs with the Windows vtable of its rank; the
// translation tells where a Linux slot is on Windows.
static void pairs_vtables_rank_by_rank() {
	BothSystems systems(ClassesFixture::make());
	const auto base = systems.pairs("Base");
	CHECK_EQ(base.size(), std::size_t{1});
	CHECK(base[0].windows_vtable != nullptr);
	CHECK(base[0].accounts_for_every_slot());
	CHECK(!base[0].windows_index_of(0)); // the complete destructor
	CHECK(base[0].windows_index_of(1) == std::optional<std::size_t>(0));
	CHECK(base[0].windows_index_of(2) == std::optional<std::size_t>(1));
	CHECK(base[0].windows_index_of(5) == std::optional<std::size_t>(2));
	CHECK(base[0].windows_index_of(3) == std::optional<std::size_t>(3));

	const auto derived = systems.pairs("Derived");
	CHECK_EQ(derived.size(), std::size_t{2});
	CHECK_EQ(derived[0].linux_vtable.offset, std::uint64_t{0});
	CHECK(derived[0].windows_vtable != nullptr && derived[0].windows_vtable->offset == 0);
	CHECK(derived[0].accounts_for_every_slot());
	CHECK(!derived[0].windows_index_of(7)); // Second, in the second base's vtable only
	CHECK(derived[0].windows_index_of(8) == std::optional<std::size_t>(6));
	CHECK(derived[1].linux_vtable.offset != 0);
	CHECK(derived[1].windows_vtable != nullptr && derived[1].windows_vtable->offset == 8);
	CHECK(derived[1].accounts_for_every_slot());
	CHECK(derived[1].windows_index_of(0) == std::optional<std::size_t>(0));

	// A class Windows has no vtable of, and one neither has.
	const auto other = systems.pairs("Other");
	CHECK_EQ(other.size(), std::size_t{1});
	CHECK(other[0].windows_vtable == nullptr);
	CHECK(!other[0].accounts_for_every_slot());
	CHECK(systems.pairs("Nothing").empty());
}

// Indices count only when the translation gives the Windows vtable as many
// slots as it has, and a primary vtable pairs only with one at offset 0.
static void tells_when_a_pair_is_reliable() {
	BothSystems short_base(ClassesFixture::make(true, true, 5));
	const auto base = short_base.pairs("Base");
	CHECK(base[0].windows_vtable != nullptr);
	CHECK(!base[0].accounts_for_every_slot());

	BothSystems without_primary(ClassesFixture::make(true, false));
	const auto derived = without_primary.pairs("Derived");
	CHECK_EQ(derived.size(), std::size_t{2});
	// The Windows vtable at +8 is no primary, and the second rank has none.
	CHECK(derived[0].windows_vtable == nullptr);
	CHECK(derived[1].windows_vtable == nullptr);
}

int main() {
	RUN_TEST(reads_what_symbols_declare);
	RUN_TEST(orders_slots_like_msvc);
	RUN_TEST(names_slots);
	RUN_TEST(pairs_vtables_rank_by_rank);
	RUN_TEST(tells_when_a_pair_is_reliable);
	return gdr_test::exit_code();
}
