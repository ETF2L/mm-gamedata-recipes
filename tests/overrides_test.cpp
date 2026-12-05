// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/overrides.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include "check.hpp"
#include "temporary_directory.hpp"

namespace fs = std::filesystem;
using namespace gamedata_recipes;
using gdr_test::TemporaryDirectory;

namespace {

// The platform of the test binary (see overrides_test_binary.cpp), which is
// built for the host.
constexpr Platform kPlatform = sizeof(void *) == 8 ? Platform::Linux64 : Platform::Linux;

const std::string kGamedata = R"("Games"
{
	"tf"
	{
		"Offsets"
		{
			"Exhibited::second" { "linux" "9"  "linux64" "9" }
		}
	}
}
)";

const std::string kRecipes = R"(
["Exhibited::second"]
library = "server"
vtable = "Exhibited"
method = "_ZN9Exhibited6secondEv"
)";

const std::string kOurOverride = "// " + std::string(kOverrideMark) + " from x.recipes.toml\n\"Games\" {}\n";
const std::string kHandWritten = "// by hand\n\"Games\" {}\n";

void write_text(const fs::path &path, const std::string &text) {
	std::ofstream(path, std::ios::binary) << text;
}

std::string read_text(const fs::path &path) {
	std::ifstream in(path, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(in), {});
}

bool contains(const std::string &text, const std::string &part) {
	return text.find(part) != std::string::npos;
}

// A gamedata directory with x.txt, x.recipes.toml and custom/.
class GamedataDirectory {
public:
	GamedataDirectory() {
		write_text(gamedata_path(), kGamedata);
		write_text(recipes_path(), kRecipes);
		fs::create_directory(custom_dir());
	}

	const fs::path &path() const { return directory_.path(); }
	fs::path gamedata_path() const { return path() / "x.txt"; }
	fs::path recipes_path() const { return path() / "x.recipes.toml"; }
	fs::path custom_dir() const { return path() / "custom"; }
	fs::path override_path() const { return custom_dir() / "x.txt"; }

	// Syncs with the test binary as the server library, or with no binary at
	// all; returns the log.
	std::string sync(bool with_binary) const {
		Binaries binaries([with_binary](Library library, Platform) -> std::optional<fs::path> {
			if (!with_binary || library != Library::Server) {
				return std::nullopt;
			}
			return fs::path(GDR_TEST_BINARY);
		});
		std::string log;
		sync_overrides(path(), kPlatform, binaries, [&](const std::string &message) { log += message + "\n"; });
		return log;
	}

private:
	TemporaryDirectory directory_;
};

void writes_the_computed_values_over_its_own_override() {
	const GamedataDirectory directory;
	write_text(directory.override_path(), kOurOverride);
	const std::string log = directory.sync(true);
	const std::string written = read_text(directory.override_path());
	CHECK(written.rfind("// " + std::string(kOverrideMark) + " from x.recipes.toml for " + platform_key(kPlatform) +
	                        ".\n// It is written anew at every server start; changes to it are lost.\n",
	                    0) == 0);
	CHECK(contains(written, "\"" + std::string(platform_key(kPlatform)) + "\"\t\"1\"\n"));
	CHECK(contains(log, "x.txt: 1 of 1 offsets computed, written to " + directory.override_path().string()));
}

void leaves_hand_written_overrides_alone() {
	const GamedataDirectory directory;
	write_text(directory.override_path(), kHandWritten);
	write_text(directory.custom_dir() / "y.txt", kHandWritten);
	const std::string log = directory.sync(true);
	CHECK_EQ(read_text(directory.override_path()), kHandWritten);
	CHECK_EQ(read_text(directory.custom_dir() / "y.txt"), kHandWritten);
	CHECK(contains(log, directory.override_path().string() + " was not written by this plugin, left alone"));
}

void removes_its_override_whose_recipes_are_gone() {
	const GamedataDirectory directory;
	const fs::path orphan = directory.custom_dir() / "y.txt";
	write_text(orphan, kOurOverride);
	const std::string log = directory.sync(true);
	CHECK(!fs::exists(orphan));
	CHECK(fs::exists(directory.override_path()));
	CHECK(contains(log, "removed " + orphan.string() + ": its recipes are gone"));
}

void removes_its_override_when_a_file_fails() {
	const GamedataDirectory directory;
	write_text(directory.override_path(), kOurOverride);
	write_text(directory.recipes_path(), "[\"Exhibited::second\"]\nlibrary = \"elsewhere\"\n");
	std::string log = directory.sync(true);
	CHECK(!fs::exists(directory.override_path()));
	CHECK(contains(log, "removed " + directory.override_path().string() + ": it was not written anew"));

	write_text(directory.recipes_path(), kRecipes);
	write_text(directory.override_path(), kOurOverride);
	write_text(directory.gamedata_path(), "\"Games\"\n{\n");
	log = directory.sync(true);
	CHECK(!fs::exists(directory.override_path()));
	CHECK(contains(log, "x.txt: " + directory.gamedata_path().string() + ": line 1:"));

	write_text(directory.override_path(), kOurOverride);
	fs::remove(directory.gamedata_path());
	log = directory.sync(true);
	CHECK(!fs::exists(directory.override_path()));
	CHECK(contains(log, "x.txt: cannot read " + directory.gamedata_path().string()));
}

void removes_its_override_when_nothing_is_computed() {
	const GamedataDirectory directory;
	write_text(directory.override_path(), kOurOverride);
	const std::string log = directory.sync(false);
	CHECK(!fs::exists(directory.override_path()));
	CHECK(contains(log, "x.txt: Exhibited::second not computed, its value stays: no server binary for "));
	CHECK(contains(log, "x.txt: no offset computed, no override"));
	CHECK(contains(log, "removed " + directory.override_path().string() + ": no offset computed"));
}

} // namespace

int main() {
	RUN_TEST(writes_the_computed_values_over_its_own_override);
	RUN_TEST(leaves_hand_written_overrides_alone);
	RUN_TEST(removes_its_override_whose_recipes_are_gone);
	RUN_TEST(removes_its_override_when_a_file_fails);
	RUN_TEST(removes_its_override_when_nothing_is_computed);
	return gdr_test::exit_code();
}
