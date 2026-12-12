// Copyright 2026 ETF2L Contributors, davenonymous

#include "arguments.hpp"

#include <string>

#include "check.hpp"
#include "pe_fixture.hpp"

using namespace gamedata_recipes;
using namespace gamedata_cli;
using gdr_test::CodeFixture;

namespace {

void parses_libraries_and_platforms() {
	CHECK(parse_library_argument("engine") == Library::Engine);
	CHECK_THROWS(parse_library_argument("client"), UsageError, "unknown library \"client\" (known: engine, server)");
	CHECK(parse_platform_argument("linux64", {Platform::Linux, Platform::Linux64}) == Platform::Linux64);
	CHECK_THROWS(parse_platform_argument("windows", {Platform::Linux, Platform::Linux64}), UsageError,
	             "unknown platform \"windows\" (known: linux, linux64)");
	CHECK_THROWS(parse_platform_argument("linux", {Platform::Windows, Platform::Windows64}, "Windows platform"),
	             UsageError, "unknown Windows platform \"linux\" (known: windows, windows64)");
}

void names_a_windows_function_by_address_or_signature() {
	const AnalyzedBinary dll{Binary(PeImage::parse(CodeFixture::make().build()))};
	CHECK_EQ(parse_function_argument(dll, "sub_10001020").function->address, std::uint64_t{CodeFixture::kB});
	CHECK_EQ(parse_function_argument(dll, "0x10001040").function->address, std::uint64_t{CodeFixture::kD});
	// An address inside a function names it, and is kept.
	const NamedFunction inside = parse_function_argument(dll, "10001003");
	CHECK_EQ(inside.function->address, std::uint64_t{CodeFixture::kA});
	CHECK_EQ(inside.address, std::uint64_t{CodeFixture::kA + 3});
	CHECK_EQ(parse_function_argument(dll, "\\x33\\xC0\\xC3").function->address, std::uint64_t{CodeFixture::kC});
	CHECK_THROWS(parse_function_argument(dll, "\\x8B\\x81\\xC0"), UsageError, "the signature matches more than once");
	CHECK_THROWS(parse_function_argument(dll, "_ZN4Base5FirstEv"), UsageError,
	             "\"_ZN4Base5FirstEv\" is no address (10398640, 0x10398640, sub_10398640) and no signature");
	CHECK_THROWS(parse_function_argument(dll, "20000000"), UsageError, "no function at 0x20000000");
}

void names_a_linux_function_by_symbol() {
	const AnalyzedBinary library{Binary::read_file(GDR_TEST_BINARY)};
	const NamedFunction first = parse_function_argument(library, "_ZN4Base5FirstEv");
	CHECK_EQ(first.function->name, std::string("_ZN4Base5FirstEv"));
	CHECK_THROWS(parse_function_argument(library, "_ZN7Nothing4hereEv"), UsageError, "no symbol \"_ZN7Nothing4hereEv\"");
}

} // namespace

int main() {
	RUN_TEST(parses_libraries_and_platforms);
	RUN_TEST(names_a_windows_function_by_address_or_signature);
	RUN_TEST(names_a_linux_function_by_symbol);
	return gdr_test::exit_code();
}
