// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/windows_proposals.hpp"

#include <fstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "gamedata_recipes/check_file.hpp"
#include "pe_fixture.hpp"
#include "temporary_directory.hpp"

using namespace gamedata_recipes;
using gdr_test::ClassesFixture;

namespace {

void write_file(const std::filesystem::path &path, const std::string &text) {
	std::ofstream(path, std::ios::binary) << text;
}

// The test library as the Linux server binary of both word sizes, a DLL
// that lays out its classes as MSVC does as the 32-bit Windows one. Base's
// First is in Linux slot 2 and Windows slot 1, and its counterpart is
// strong (counterparts_test).
struct Folder {
	gdr_test::TemporaryDirectory directory;
	std::filesystem::path gamedata = directory.path() / "x.txt";
	std::filesystem::path dll = directory.path() / "server.dll";

	Folder() {
		const std::vector<std::uint8_t> bytes = ClassesFixture::make().build();
		std::ofstream(dll, std::ios::binary)
		    .write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	}

	BinaryResolver resolver() const {
		return [this](Library library, Platform platform) -> std::optional<std::filesystem::path> {
			if (library != Library::Server || platform == Platform::Windows64) {
				return std::nullopt;
			}
			return platform == Platform::Windows ? dll : std::filesystem::path(GDR_TEST_BINARY);
		};
	}

	// The lines of the file checked against the recipes.
	std::vector<CheckLine> check(const std::string &gamedata_text, const std::string &recipes) const {
		write_file(gamedata, gamedata_text);
		write_file(directory.path() / "x.recipes.toml", recipes);
		ServerBinaries binaries(resolver());
		return check_file(gamedata, binaries, nullptr);
	}
};

const CheckLine *line_of(const std::vector<CheckLine> &lines, const std::string &name, Platform platform) {
	for (const CheckLine &line : lines) {
		if (line.name == name && line.platform == platform) {
			return &line;
		}
	}
	return nullptr;
}

const char *const kOffset = "\"Games\" { \"tf\" { \"Offsets\" { \"Base::First\" { \"linux\" \"2\" WINDOWS} } } }\n";

std::string offset_file(const std::string &windows_keys) {
	std::string text = kOffset;
	return text.replace(text.find("WINDOWS"), 7, windows_keys);
}

void a_proposed_vtable_index_is_what_the_check_computes() {
	const Folder folder;
	ServerBinaries binaries(folder.resolver());
	const auto proposals = propose_windows_recipes(GamedataFile::parse(offset_file("")), {}, binaries);
	CHECK_EQ(proposals.size(), std::size_t{1});
	if (proposals.size() != 1) {
		return;
	}
	const Proposal &proposal = proposals.front();
	CHECK(proposal.kind == Proposal::Kind::VtableIndex);
	CHECK(proposal.provable == std::set<Platform>{Platform::Windows});
	CHECK_EQ(proposal.unprovable.at(Platform::Windows64),
	         std::string("No vtable index the tool can prove: for a member offset, write a member recipe "
	                     "(function, pattern)."));
	CHECK(proposal.vtable && proposal.vtable->class_name == "Base" && proposal.vtable->method == "_ZN4Base5FirstEv");
	const std::string text = proposal_text(proposal);
	CHECK_EQ(text, std::string("# The index of Base::First() in the vtable of Base.\n"
	                           "[\"Base::First\"]\n"
	                           "library   = \"server\"\n"
	                           "vtable    = \"Base\"\n"
	                           "method    = \"_ZN4Base5FirstEv\"\n"
	                           "windows   = {}\n"
	                           "# Base::First, windows64: no vtable index the tool can prove.\n\n"));
	// The check of the proposed recipe finds the index missing, then right.
	const auto missing = folder.check(offset_file(""), text);
	const CheckLine *windows = line_of(missing, "Base::First", Platform::Windows);
	CHECK(windows != nullptr && windows->status == CheckLine::Status::Missing && windows->detail == "1");
	const CheckLine *linux_line = line_of(missing, "Base::First", Platform::Linux);
	CHECK(linux_line != nullptr && linux_line->status == CheckLine::Status::Ok);
	const auto right = folder.check(offset_file("\"windows\" \"1\" "), text);
	windows = line_of(right, "Base::First", Platform::Windows);
	CHECK(windows != nullptr && windows->status == CheckLine::Status::Ok);
}

void a_proposed_signature_is_what_the_check_computes() {
	const Folder folder;
	const std::string gamedata =
	    "\"Games\" { \"tf\" { \"Signatures\" { \"First\" { \"library\" \"server\" \"linux\" \"@_ZN4Base5FirstEv\" } } } }\n";
	ServerBinaries binaries(folder.resolver());
	const auto proposals = propose_windows_recipes(GamedataFile::parse(gamedata), {}, binaries);
	CHECK_EQ(proposals.size(), std::size_t{1});
	if (proposals.size() != 1) {
		return;
	}
	const Proposal &proposal = proposals.front();
	CHECK(proposal.kind == Proposal::Kind::Signature);
	CHECK(proposal.provable == std::set<Platform>{Platform::Windows});
	CHECK_EQ(proposal.unprovable.at(Platform::Windows64),
	         std::string("no server binaries for windows64 and its Linux partner"));
	const std::string text = proposal_text(proposal);
	CHECK_EQ(text, std::string("# Signatures/First, windows64: no recipe. no server binaries for windows64 and its "
	                           "Linux partner\n"
	                           "# The signature of the entry's Linux symbol's counterpart.\n"
	                           "[\"First\"]\n"
	                           "library   = \"server\"\n"
	                           "windows   = {}\n\n"));
	const auto lines = folder.check(gamedata, text);
	const CheckLine *windows = line_of(lines, "Signatures/First", Platform::Windows);
	CHECK(windows != nullptr && windows->status == CheckLine::Status::Missing);
}

void says_why_a_value_is_unprovable() {
	const Folder folder;
	ServerBinaries binaries(folder.resolver());
	// No Linux symbol for the signature; an index the Linux vtable does not
	// have; a patch, whose place needs a pattern.
	const GamedataFile gamedata = GamedataFile::parse(
	    "\"Games\" { \"tf\" { \"Signatures\" { \"S\" { \"linux\" \"\\x55\" } }\n"
	    "\"Offsets\" { \"Base::First\" { \"linux\" \"40\" } }\n"
	    "\"MemPatches\" { \"P\" { \"signature\" \"S\" \"linux\" { \"offset\" \"1\" } } } } }\n");
	const auto proposals = propose_windows_recipes(gamedata, {}, binaries);
	CHECK_EQ(proposals.size(), std::size_t{3});
	if (proposals.size() != 3) {
		return;
	}
	CHECK_EQ(proposals[0].unprovable.at(Platform::Windows),
	         std::string("the entry has no Linux symbol to start from: name the function by \"text\" or \"via\""));
	CHECK(proposals[1].provable.empty() && !proposals[1].vtable);
	CHECK_EQ(proposal_text(proposals[1]),
	         std::string("# Base::First, windows and windows64: no recipe. No vtable index the tool can prove: for a "
	                     "member offset, write a member recipe (function, pattern).\n\n"));
	CHECK_EQ(proposals[2].title, std::string("MemPatches/P"));
	CHECK(proposals[2].unprovable.at(Platform::Windows).find("value = \"position\"") != std::string::npos);
}

void a_name_with_a_recipe_gets_another_table() {
	const Folder folder;
	// A recipe of the name for linux64 alone: the proposal is another table
	// of it, whose Linux readings agree with the file.
	const std::string linux_recipe = "[[\"Base::First\"]]\nlibrary = \"server\"\nvtable = \"Base\"\n"
	                                 "method = \"_ZN4Base5FirstEv\"\nlinux64 = {}\n";
	ServerBinaries binaries(folder.resolver());
	const auto proposals =
	    propose_windows_recipes(GamedataFile::parse(offset_file("")), parse_recipes(linux_recipe), binaries);
	CHECK_EQ(proposals.size(), std::size_t{1});
	if (proposals.size() != 1) {
		return;
	}
	CHECK(proposals.front().name_has_recipe);
	CHECK(!proposals.front().games);
	const std::string text = proposal_text(proposals.front());
	CHECK(text.find("# Base::First: its name has a recipe already. Add this as another table of it\n"
	                "# (write every table of the name as [[\"Base::First\"]]):\n[[\"Base::First\"]]\n") == 0);
	const auto lines = folder.check(offset_file(""), linux_recipe + text);
	const CheckLine *windows = line_of(lines, "Base::First", Platform::Windows);
	CHECK(windows != nullptr && windows->status == CheckLine::Status::Missing && windows->detail == "1");
	// A value whose recipes cover both Windows platforms gets no proposal.
	const auto covered = propose_windows_recipes(
	    GamedataFile::parse(offset_file("")),
	    parse_recipes("[\"Base::First\"]\nlibrary = \"server\"\nvtable = \"Base\"\nmethod = \"_ZN4Base5FirstEv\"\n"
	                  "windows = {}\nwindows64 = {}\n"),
	    binaries);
	CHECK(covered.empty());
}

void a_signature_is_proposed_in_the_library_sourcemod_reads_it_from() {
	const Folder folder;
	ServerBinaries binaries(folder.resolver());
	// The Linux symbol is read in the engine, a Windows value would be
	// written into the entry of "tf" and read in the server.
	const GamedataFile gamedata = GamedataFile::parse(
	    "\"Games\" { \"#default\" { \"Signatures\" { \"First\" { \"library\" \"engine\" \"linux\" \"@_ZN4Base5FirstEv\" } } }\n"
	    "\"tf\" { \"Signatures\" { \"First\" { \"library\" \"server\" } } } }\n");
	const auto proposals = propose_windows_recipes(gamedata, {}, binaries);
	CHECK(proposals.size() == 1 && proposals.front().provable.empty());
	CHECK_EQ(proposals.front().unprovable.at(Platform::Windows),
	         std::string("its linux signature is in engine, its windows one in server: name the function by \"text\" "
	                     "or \"via\""));
	// A platform read in another library than the recipe's names its own.
	Proposal both{Proposal::Kind::Signature, "F", "tf", "Signatures/F"};
	both.provable = {Platform::Windows, Platform::Windows64};
	both.library = "server";
	both.libraries = {{Platform::Windows, "server"}, {Platform::Windows64, "engine"}};
	CHECK_EQ(proposal_text(both), std::string("# The signature of the entry's Linux symbol's counterpart.\n"
	                                          "[\"F\"]\n"
	                                          "library   = \"server\"\n"
	                                          "windows   = {}\n"
	                                          "windows64 = { library = \"engine\" }\n\n"));
	const auto parsed = parse_recipes(proposal_text(both));
	CHECK(parsed.front().platforms.at(Platform::Windows64).signature->library == Library::Engine);
}

void a_section_other_than_tf_gets_its_games() {
	const Folder folder;
	ServerBinaries binaries(folder.resolver());
	std::string text = offset_file("");
	text.replace(text.find("\"tf\""), 4, "\"#default\"");
	const auto proposals = propose_windows_recipes(GamedataFile::parse(text), {}, binaries);
	CHECK(proposals.size() == 1 && proposals.front().games == std::optional<std::string>("#default"));
	CHECK(proposal_text(proposals.front()).find("[\"Base::First\"]\ngames     = [\"#default\"]\n") != std::string::npos);
}

} // namespace

int main() {
	RUN_TEST(a_proposed_vtable_index_is_what_the_check_computes);
	RUN_TEST(a_proposed_signature_is_what_the_check_computes);
	RUN_TEST(says_why_a_value_is_unprovable);
	RUN_TEST(a_name_with_a_recipe_gets_another_table);
	RUN_TEST(a_signature_is_proposed_in_the_library_sourcemod_reads_it_from);
	RUN_TEST(a_section_other_than_tf_gets_its_games);
	return gdr_test::exit_code();
}
