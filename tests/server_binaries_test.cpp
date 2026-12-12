// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/server_binaries.hpp"

#include <fstream>
#include <map>

#include "check.hpp"
#include "pe_fixture.hpp"
#include "temporary_directory.hpp"

using namespace gamedata_recipes;
using gdr_test::CodeFixture;

namespace {

// The test library as the Linux server binary of both word sizes, a DLL as
// the 32-bit Windows one; counts how often each platform is asked for.
struct Folder {
	gdr_test::TemporaryDirectory directory;
	std::filesystem::path dll = directory.path() / "server.dll";
	std::map<Platform, int> lookups;

	Folder() {
		const std::vector<std::uint8_t> bytes = CodeFixture::make().build();
		std::ofstream(dll, std::ios::binary)
		    .write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	}

	BinaryResolver resolver() {
		return [this](Library library, Platform platform) -> std::optional<std::filesystem::path> {
			++lookups[platform];
			if (library != Library::Server || platform == Platform::Windows64) {
				return std::nullopt;
			}
			return platform == Platform::Windows ? dll : std::filesystem::path(GDR_TEST_BINARY);
		};
	}
};

void lays_out_a_server_folder() {
	const BinaryResolver resolve = server_folder("/srv");
	CHECK_EQ(resolve(Library::Engine, Platform::Linux)->string(), std::string("/srv/bin/engine_srv.so"));
	CHECK_EQ(resolve(Library::Server, Platform::Windows64)->string(), std::string("/srv/tf/bin/x64/server.dll"));
}

void shares_one_binary_between_the_checks() {
	Folder folder;
	ServerBinaries binaries(folder.resolver());
	const Binary *linux_binary = binaries.find(Library::Server, Platform::Linux);
	CHECK(linux_binary != nullptr && !linux_binary->is_windows());
	CHECK(binaries.elf(Library::Server, Platform::Linux) == linux_binary->elf());
	const AnalyzedBinary *analyzed = binaries.analyzed(Library::Server, Platform::Linux);
	CHECK(analyzed != nullptr && &analyzed->binary == linux_binary);
	CHECK(binaries.analyzed(Library::Server, Platform::Linux) == analyzed);
	CHECK_EQ(folder.lookups[Platform::Linux], 1);
}

void a_missing_binary_is_none() {
	Folder folder;
	ServerBinaries binaries(folder.resolver());
	CHECK(binaries.find(Library::Engine, Platform::Linux) == nullptr);
	CHECK(binaries.elf(Library::Server, Platform::Windows64) == nullptr);
	CHECK(binaries.analyzed(Library::Server, Platform::Windows64) == nullptr);
	// The 32-bit pair has both; the 64-bit one lacks its DLL.
	CHECK(binaries.pair(Library::Server, Platform::Windows).has_value());
	CHECK(!binaries.pair(Library::Server, Platform::Windows64).has_value());
}

void a_binary_that_fails_fails_again_without_being_read_again() {
	Folder folder;
	std::ofstream(folder.dll, std::ios::binary) << "MZ but nothing else";
	ServerBinaries binaries(folder.resolver());
	CHECK_THROWS(binaries.find(Library::Server, Platform::Windows), BinaryError, folder.dll.string());
	CHECK_THROWS(binaries.pair(Library::Server, Platform::Windows), BinaryError, folder.dll.string());
	CHECK_EQ(folder.lookups[Platform::Windows], 1);
}

void a_binary_of_the_other_system_fails() {
	Folder folder;
	ServerBinaries binaries([&](Library, Platform platform) -> std::optional<std::filesystem::path> {
		return is_windows(platform) ? std::filesystem::path(GDR_TEST_BINARY) : folder.dll;
	});
	CHECK_THROWS(binaries.find(Library::Server, Platform::Windows), BinaryError,
	             "is a Linux binary, not one for windows");
	CHECK_THROWS(binaries.elf(Library::Server, Platform::Linux64), BinaryError,
	             "is a Windows binary, not one for linux64");
}

} // namespace

int main() {
	RUN_TEST(lays_out_a_server_folder);
	RUN_TEST(shares_one_binary_between_the_checks);
	RUN_TEST(a_missing_binary_is_none);
	RUN_TEST(a_binary_that_fails_fails_again_without_being_read_again);
	RUN_TEST(a_binary_of_the_other_system_fails);
	return gdr_test::exit_code();
}
