// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/classes.hpp"

#include <algorithm>

#include "check.hpp"
#include "pe_fixture.hpp"

using namespace gamedata_recipes;
using gdr_test::CodeFixture;
using gdr_test::CodeFixture64;
using gdr_test::PeFixture;

static void names_classes() {
	CHECK_EQ(class_of_symbol("_ZTV11CBaseEntity"), std::string("CBaseEntity"));
	CHECK_EQ(class_of_symbol("_ZTIN5GCSDK4CJobE"), std::string("GCSDK::CJob"));
	CHECK_EQ(class_of_symbol("_ZN11CBaseEntity5SpawnEv"), std::string());
	CHECK_EQ(class_of_type_descriptor(".?AVCBaseEntity@@"), std::string("CBaseEntity"));
	CHECK_EQ(class_of_type_descriptor(".?AVCJob@GCSDK@@"), std::string("GCSDK::CJob"));
	CHECK_EQ(class_of_type_descriptor(".?AV?$CUtlVector@H@@"), std::string(".?AV?$CUtlVector@H@@"));
	CHECK_EQ(demangled("_ZN11CBaseEntity5SpawnEv"), std::string("CBaseEntity::Spawn()"));
	CHECK_EQ(demangled("Msg"), std::string("Msg"));
}

static void reads_linux_vtables() {
	const Binary binary = Binary::read_file(GDR_TEST_BINARY);
	const Classes classes = Classes::read(binary);
	const Vtable *base = classes.primary_of("Base");
	CHECK(base != nullptr);
	// Two destructors and five functions.
	CHECK_EQ(base->slots.size(), std::size_t{7});
	CHECK_EQ(base->slots[2].names.front(), std::string("_ZN4Base5FirstEv"));
	const auto derived = classes.of_class("Derived");
	CHECK_EQ(derived.size(), std::size_t{2});
	CHECK_EQ(derived[0]->offset, std::uint64_t{0});
	// Base's seven, then Second and Extra.
	CHECK_EQ(derived[0]->slots.size(), std::size_t{9});
	CHECK_EQ(derived[0]->slots[2].names.front(), std::string("_ZN7Derived5FirstEv"));
	CHECK(derived[1]->offset != 0);
	CHECK_EQ(derived[1]->slots.size(), std::size_t{3});
	CHECK(classes.vtable_at(base->address) == base);
	CHECK(classes.of_class("Nothing").empty());
}

static void reads_linux_base_classes() {
	const Binary binary = Binary::read_file(GDR_TEST_BINARY);
	const Classes classes = Classes::read(binary);
	CHECK_EQ(classes.primary_base_of("Derived"), std::string("Base"));
	CHECK_EQ(classes.primary_base_of("Base"), std::string());
	const auto ancestors = classes.ancestors_of("Derived");
	CHECK_EQ(ancestors.size(), std::size_t{2});
	CHECK(std::find(ancestors.begin(), ancestors.end(), "Other") != ancestors.end());
	const auto derived = classes.derived_of("Base");
	CHECK_EQ(derived.size(), std::size_t{1});
	CHECK_EQ(derived.front(), std::string("Derived"));
}

// A Windows binary names the class of a vtable through the locator in
// front of it, which points to the class's type descriptor.
static void reads_windows_vtables() {
	PeFixture pe = CodeFixture::make();
	const std::uint32_t descriptor = PeFixture::kImageBase + PeFixture::kData + 0x10;
	const std::uint32_t locator = PeFixture::kImageBase + PeFixture::kRdata + 0x100;
	PeFixture::put(pe.data, 0x18, std::string(".?AVCFoo@@"));
	PeFixture::put32(pe.rdata, 0x104, 8); // the offset of the vtable's subobject
	pe.put_address(PeFixture::kRdata + 0x10c, descriptor);
	pe.put_address(PeFixture::kRdata + 0x110, PeFixture::kImageBase + PeFixture::kRdata + 0x180);
	pe.put_address(PeFixture::kRdata + 0x120, locator);
	pe.put_address(PeFixture::kRdata + 0x124, CodeFixture::kB);
	pe.put_address(PeFixture::kRdata + 0x128, CodeFixture::kD);
	const Binary binary(PeImage::parse(pe.build()));
	const Classes classes = Classes::read(binary);
	CHECK_EQ(classes.vtables().size(), std::size_t{1});
	const Vtable &vtable = classes.vtables().front();
	CHECK_EQ(vtable.class_name, std::string("CFoo"));
	CHECK_EQ(vtable.offset, std::uint64_t{8});
	CHECK_EQ(vtable.address, std::uint64_t{PeFixture::kImageBase + PeFixture::kRdata + 0x124});
	CHECK_EQ(vtable.slots.size(), std::size_t{2});
	CHECK_EQ(vtable.slots[1].function, std::uint64_t{CodeFixture::kD});
	CHECK(classes.primary_of("CFoo") == nullptr);
}

// A 64-bit locator names its type descriptor by an address relative to the
// image base, which the loader does not relocate, and holds its own.
static void reads_64bit_windows_vtables() {
	PeFixture pe = CodeFixture64::make();
	const std::uint32_t descriptor = PeFixture::kData + 0x08;
	const std::uint32_t locator = PeFixture::kRdata + 0x100;
	PeFixture::put(pe.data, 0x18, std::string(".?AVCFoo@Outer@@"));
	PeFixture::put32(pe.rdata, 0x100, 1);  // the signature of a 64-bit locator
	PeFixture::put32(pe.rdata, 0x104, 16); // the offset of the vtable's subobject
	PeFixture::put32(pe.rdata, 0x10c, descriptor);
	PeFixture::put32(pe.rdata, 0x110, PeFixture::kRdata + 0x180);
	PeFixture::put32(pe.rdata, 0x114, locator);
	pe.put_address(PeFixture::kRdata + 0x120, PeFixture::kImageBase64 + locator);
	pe.put_address(PeFixture::kRdata + 0x128, CodeFixture64::kB);
	pe.put_address(PeFixture::kRdata + 0x130, CodeFixture64::kD);
	// A locator whose own address is wrong is none.
	PeFixture::put32(pe.rdata, 0x140, 1);
	PeFixture::put32(pe.rdata, 0x14c, descriptor);
	PeFixture::put32(pe.rdata, 0x154, locator);
	pe.put_address(PeFixture::kRdata + 0x160, PeFixture::kImageBase64 + PeFixture::kRdata + 0x140);
	pe.put_address(PeFixture::kRdata + 0x168, CodeFixture64::kB);
	const Binary binary(PeImage::parse(pe.build()));
	const Classes classes = Classes::read(binary);
	CHECK_EQ(classes.vtables().size(), std::size_t{1});
	const Vtable &vtable = classes.vtables().front();
	CHECK_EQ(vtable.class_name, std::string("Outer::CFoo"));
	CHECK_EQ(vtable.offset, std::uint64_t{16});
	CHECK_EQ(vtable.address, PeFixture::kImageBase64 + PeFixture::kRdata + 0x128);
	CHECK_EQ(vtable.slots.size(), std::size_t{2});
	CHECK_EQ(vtable.slots[0].function, CodeFixture64::kB);
	CHECK_EQ(vtable.slots[1].function, CodeFixture64::kD);
}

int main() {
	RUN_TEST(names_classes);
	RUN_TEST(reads_linux_vtables);
	RUN_TEST(reads_linux_base_classes);
	RUN_TEST(reads_windows_vtables);
	RUN_TEST(reads_64bit_windows_vtables);
	return gdr_test::exit_code();
}
