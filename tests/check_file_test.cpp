// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/check_file.hpp"

#include <fstream>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "check.hpp"
#include "gamedata_recipes/files.hpp"
#include "pe_fixture.hpp"
#include "temporary_directory.hpp"

using namespace gamedata_recipes;
using gdr_test::CodeFixture;

namespace {

// Base::First is in slot 2 of Base's vtable in the test library; the DLL of
// the fixture refers to "hello world" in one function, whose call of Msg
// is 13 bytes into it.
const char *const kGamedata = "\"Games\"\n{\n\t\"tf\"\n\t{\n"
                              "\t\t\"Offsets\"\n\t\t{\n"
                              "\t\t\t\"Base::First\"\n\t\t\t{\n\t\t\t\t\"linux\"\t\"3\"\n\t\t\t\t\"linux64\"\t\"2\"\n\t\t\t}\n\t\t}\n"
                              "\t\t\"Signatures\"\n\t\t{\n"
                              "\t\t\t\"F\"\n\t\t\t{\n\t\t\t\t\"library\"\t\"server\"\n\t\t\t}\n\t\t}\n"
                              "\t\t\"MemPatches\"\n\t\t{\n"
                              "\t\t\t\"P\"\n\t\t\t{\n\t\t\t\t\"signature\"\t\"F\"\n"
                              "\t\t\t\t\"windows\"\n\t\t\t\t{\n"
                              "\t\t\t\t\t\"offset\"\t\"1h\"\n"
                              "\t\t\t\t\t\"verify\"\t\"\\xFF\\x15\"\n"
                              "\t\t\t\t\t\"patch\"\t\"\\x90\\x90\\x90\\x90\\x90\\x90\"\n"
                              "\t\t\t\t}\n\t\t\t}\n\t\t}\n\t}\n}\n";

const char *const kRecipes = "[\"Base::First\"]\n"
                             "library = \"server\"\n"
                             "vtable = \"Base\"\n"
                             "method = \"_ZN4Base5FirstEv\"\n"
                             "[\"F\"]\n"
                             "library = \"server\"\n"
                             "windows = { text = \"hello world\" }\n"
                             "[\"P\"]\n"
                             "library = \"server\"\n"
                             "[\"P\".windows]\n"
                             "text = \"hello world\"\n"
                             "value = \"position\"\n"
                             "pattern = 'push \"hello world\"\\n(call) \\[Msg\\]$'\n";

void write_file(const std::filesystem::path &path, const std::string &text) {
	std::ofstream(path, std::ios::binary) << text;
}

// A folder with x.txt and its recipes, the test library as the Linux server
// binary of both word sizes and the DLL of the fixture as the 32-bit Windows
// one. It counts how often each binary is asked for.
struct Folder {
	gdr_test::TemporaryDirectory directory;
	std::filesystem::path gamedata = directory.path() / "x.txt";
	std::filesystem::path dll = directory.path() / "server.dll";
	std::map<Platform, int> lookups;

	explicit Folder(const std::string &recipes = kRecipes, const std::string &gamedata_text = kGamedata) {
		write_file(gamedata, gamedata_text);
		write_file(directory.path() / "x.recipes.toml", recipes);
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

// The writer's calls, in order.
struct RecordingWriter {
	std::vector<std::string> texts;
	TextWriter writer = [this](const std::filesystem::path &, const std::string &text) { texts.push_back(text); };
};

std::string brief(const CheckLine &line) {
	static const char *const kStatuses[] = {"ok", "differs", "missing", "written", "skipped", "failed"};
	return std::string(kStatuses[static_cast<int>(line.status)]) + " " +
	       (line.platform ? platform_key(*line.platform) : "-") + " " + line.name;
}

std::vector<std::string> briefs(const std::vector<CheckLine> &lines) {
	std::vector<std::string> result;
	for (const CheckLine &line : lines) {
		result.push_back(brief(line));
	}
	return result;
}

void checks_linux_then_windows_values() {
	Folder folder;
	ServerBinaries binaries(folder.resolver());
	const std::vector<CheckLine> lines = check_file(folder.gamedata, binaries, nullptr);
	const std::vector<std::string> expected = {"differs linux Base::First", "ok linux64 Base::First",
	                                           "missing windows Signatures/F", "failed windows MemPatches/P"};
	CHECK(briefs(lines) == expected);
	CHECK_EQ(lines[0].detail, std::string("3 -> 2"));
	CHECK_EQ(lines[0].game, std::string("tf"));
	CHECK(lines[3].detail.find("its signature \"F\" must match once") != std::string::npos);
	CHECK_EQ(read_text_file(folder.gamedata), std::string(kGamedata));
}

void writes_linux_values_then_a_signature_then_the_place_counting_from_it() {
	Folder folder;
	ServerBinaries binaries(folder.resolver());
	RecordingWriter recording;
	const std::vector<CheckLine> lines = check_file(folder.gamedata, binaries, &recording.writer);
	const std::vector<std::string> expected = {"written linux Base::First", "ok linux64 Base::First",
	                                           "written windows Signatures/F", "written windows MemPatches/P"};
	CHECK(briefs(lines) == expected);
	CHECK_EQ(lines[3].detail, std::string("1h -> dh"));
	CHECK_EQ(recording.texts.size(), std::size_t{3});
	if (recording.texts.size() != 3) {
		return;
	}
	CHECK(recording.texts[0].find("\"linux\"\t\"2\"") != std::string::npos);
	CHECK(recording.texts[0].find("\"windows\"\t\"\\x") == std::string::npos);
	// The signature is added to what the Linux step wrote.
	CHECK(recording.texts[1].find("\"linux\"\t\"2\"") != std::string::npos);
	CHECK(recording.texts[1].find("\"windows\"\t\"\\x") != std::string::npos);
	CHECK(recording.texts[2].find("\"offset\"\t\"dh\"") != std::string::npos);
	// The writer writes; check_file never does itself.
	CHECK_EQ(read_text_file(folder.gamedata), std::string(kGamedata));
}

void a_write_that_fails_fails_what_it_would_have_written() {
	Folder folder;
	ServerBinaries binaries(folder.resolver());
	const TextWriter refusing = [](const std::filesystem::path &, const std::string &) {
		throw FileError("cannot write x.txt: Read-only file system");
	};
	const std::vector<CheckLine> lines = check_file(folder.gamedata, binaries, &refusing);
	const std::vector<std::string> expected = {"failed linux Base::First", "ok linux64 Base::First",
	                                           "failed windows Signatures/F", "failed windows MemPatches/P"};
	CHECK(briefs(lines) == expected);
	CHECK_EQ(lines[0].detail, std::string("3 -> 2, not written: cannot write x.txt: Read-only file system"));
	CHECK(lines[2].detail.find(", not written: cannot write x.txt") != std::string::npos);
	// The patch had nothing to write: it fails for its signature.
	CHECK(lines[3].detail.find("its signature \"F\" must match once") != std::string::npos);
}

void reports_recipes_without_an_entry_first() {
	Folder folder(std::string(kRecipes) +
	              "[\"Gone\"]\nlibrary = \"server\"\n[\"Gone\".windows]\ntext = \"hello world\"\npattern = '(push)'\n"
	              "[\"NoSignature\"]\nlibrary = \"server\"\nwindows = {}\n");
	ServerBinaries binaries(folder.resolver());
	const std::vector<CheckLine> lines = check_file(folder.gamedata, binaries, nullptr);
	CHECK(lines.size() >= 2u);
	CHECK_EQ(brief(lines[0]), std::string("failed - Gone"));
	CHECK_EQ(lines[0].detail, std::string("has a recipe but no offset in x.txt"));
	CHECK(lines[0].game.empty());
	CHECK_EQ(brief(lines[1]), std::string("failed - NoSignature"));
	CHECK_EQ(lines[1].detail, std::string("has a recipe but no signature in x.txt"));
}

void reads_a_broken_binary_once() {
	Folder folder;
	write_file(folder.dll, "MZ but nothing else");
	ServerBinaries binaries(folder.resolver());
	const std::vector<CheckLine> lines = check_file(folder.gamedata, binaries, nullptr);
	CHECK_EQ(lines.size(), std::size_t{4});
	if (lines.size() != 4) {
		return;
	}
	CHECK(lines[2].status == CheckLine::Status::Failed && lines[3].status == CheckLine::Status::Failed);
	CHECK_EQ(lines[2].detail, lines[3].detail);
	CHECK(lines[2].detail.find(folder.dll.string()) != std::string::npos);
	CHECK_EQ(folder.lookups[Platform::Windows], 1);
}

void a_file_without_windows_tables_reads_no_windows_binary() {
	Folder folder("[\"Base::First\"]\nlibrary = \"server\"\nvtable = \"Base\"\nmethod = \"_ZN4Base5FirstEv\"\n");
	ServerBinaries binaries(folder.resolver());
	CHECK_EQ(check_file(folder.gamedata, binaries, nullptr).size(), std::size_t{2});
	CHECK_EQ(folder.lookups[Platform::Windows], 0);
	CHECK_EQ(folder.lookups[Platform::Windows64], 0);
}

void names_the_file_of_a_parse_error() {
	Folder folder("[\"a\"]\nlibrary = \"nowhere\"\nvtable = \"A\"\nmethod = \"m\"\n");
	ServerBinaries binaries(folder.resolver());
	CHECK_THROWS(check_file(folder.gamedata, binaries, nullptr), RecipeError, "x.recipes.toml: recipe \"a\"");
	CHECK_THROWS(check_file(folder.directory.path() / "x.cfg", binaries, nullptr), std::invalid_argument,
	             "does not end in .txt");
}

} // namespace

int main() {
	RUN_TEST(checks_linux_then_windows_values);
	RUN_TEST(writes_linux_values_then_a_signature_then_the_place_counting_from_it);
	RUN_TEST(a_write_that_fails_fails_what_it_would_have_written);
	RUN_TEST(reports_recipes_without_an_entry_first);
	RUN_TEST(reads_a_broken_binary_once);
	RUN_TEST(a_file_without_windows_tables_reads_no_windows_binary);
	RUN_TEST(names_the_file_of_a_parse_error);
	return gdr_test::exit_code();
}
