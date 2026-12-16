// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/proposals.hpp"

#include <fstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "gamedata_recipes/check_file.hpp"
#include "elf_fixture.hpp"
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

const std::set<Platform> kWindowsOnly = {Platform::Windows, Platform::Windows64};

const char *const kOffset = "\"Games\" { \"tf\" { \"Offsets\" { \"Base::First\" { \"linux\" \"2\" WINDOWS} } } }\n";

std::string offset_file(const std::string &windows_keys) {
	std::string text = kOffset;
	return text.replace(text.find("WINDOWS"), 7, windows_keys);
}

void a_proposed_vtable_index_is_what_the_check_computes() {
	const Folder folder;
	ServerBinaries binaries(folder.resolver());
	const auto proposals = propose_recipes(GamedataFile::parse(offset_file("")), {}, binaries, kWindowsOnly);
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
	const auto proposals = propose_recipes(GamedataFile::parse(gamedata), {}, binaries, kWindowsOnly);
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
	const auto proposals = propose_recipes(gamedata, {}, binaries, kWindowsOnly);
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
	    propose_recipes(GamedataFile::parse(offset_file("")), parse_recipes(linux_recipe), binaries, kWindowsOnly);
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
	const auto covered = propose_recipes(
	    GamedataFile::parse(offset_file("")),
	    parse_recipes("[\"Base::First\"]\nlibrary = \"server\"\nvtable = \"Base\"\nmethod = \"_ZN4Base5FirstEv\"\n"
	                  "windows = {}\nwindows64 = {}\n"),
	    binaries, kWindowsOnly);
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
	const auto proposals = propose_recipes(gamedata, {}, binaries, kWindowsOnly);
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
	const auto proposals = propose_recipes(GamedataFile::parse(text), {}, binaries, kWindowsOnly);
	CHECK(proposals.size() == 1 && proposals.front().games == std::optional<std::string>("#default"));
	CHECK(proposal_text(proposals.front()).find("[\"Base::First\"]\ngames     = [\"#default\"]\n") != std::string::npos);
}


std::string all_texts(const std::vector<Proposal> &proposals) {
	std::string text;
	for (const Proposal &proposal : proposals) {
		text += proposal_text(proposal);
	}
	return text;
}

void a_linux_vtable_index_is_proposed_when_the_file_has_it() {
	const Folder folder;
	ServerBinaries binaries(folder.resolver());
	const auto proposals =
	    propose_recipes(GamedataFile::parse(offset_file("")), {}, binaries, {Platform::Linux, Platform::Linux64});
	CHECK(proposals.size() == 1 && proposals.front().kind == Proposal::Kind::VtableIndex);
	if (proposals.size() != 1) {
		return;
	}
	// The file has no linux64 value: nothing to propose for it.
	CHECK(proposals.front().provable == std::set<Platform>{Platform::Linux});
	CHECK(proposals.front().unprovable.empty() && proposals.front().linux_tables.empty());
	CHECK_EQ(proposal_text(proposals.front()), std::string("# The index of Base::First() in the vtable of Base.\n"
	                                                       "[\"Base::First\"]\n"
	                                                       "library   = \"server\"\n"
	                                                       "vtable    = \"Base\"\n"
	                                                       "method    = \"_ZN4Base5FirstEv\"\n\n"));
	const auto lines = folder.check(offset_file(""), proposal_text(proposals.front()));
	const CheckLine *linux_line = line_of(lines, "Base::First", Platform::Linux);
	CHECK(linux_line != nullptr && linux_line->status == CheckLine::Status::Ok);
}

// GameClient is laid out like CGameClient: Client::Slot is at 3 in the
// vtable of its Interface part, and in no primary vtable there.
void a_linux_vtable_index_in_a_part_is_proposed() {
	const Folder folder;
	ServerBinaries binaries(folder.resolver());
	const std::string gamedata = "\"Games\" { \"tf\" { \"Offsets\" { \"GameClient::Slot\" { \"linux\" \"3\" } } } }\n";
	const auto proposals = propose_recipes(GamedataFile::parse(gamedata), {}, binaries, {Platform::Linux});
	CHECK(proposals.size() == 1 && proposals.front().provable == std::set<Platform>{Platform::Linux});
	if (proposals.size() != 1) {
		return;
	}
	const std::string text = proposal_text(proposals.front());
	CHECK_EQ(text, std::string("# The index of Client::Slot() in the vtable of GameClient's Interface part.\n"
	                           "[\"GameClient::Slot\"]\n"
	                           "library   = \"server\"\n"
	                           "vtable    = \"GameClient\"\n"
	                           "part      = \"Interface\"\n"
	                           "method    = \"_ZN6Client4SlotEv\"\n\n"));
	const auto lines = folder.check(gamedata, text);
	const CheckLine *linux_line = line_of(lines, "GameClient::Slot", Platform::Linux);
	CHECK(linux_line != nullptr && linux_line->status == CheckLine::Status::Ok);
}

// Derived::Second has a Windows slot only in the vtable of Derived's Other
// part: the proposal counts there.
void a_windows_vtable_index_in_a_part_is_proposed() {
	const Folder folder;
	ServerBinaries binaries(folder.resolver());
	const std::string gamedata = "\"Games\" { \"tf\" { \"Offsets\" { \"Derived::Second\" { \"linux\" \"0\" } } } }\n";
	const auto proposals = propose_recipes(GamedataFile::parse(gamedata), {}, binaries, {Platform::Windows});
	CHECK(proposals.size() == 1 && proposals.front().provable == std::set<Platform>{Platform::Windows});
	if (proposals.size() != 1) {
		return;
	}
	const std::string text = proposal_text(proposals.front());
	CHECK(text.find("vtable    = \"Derived\"\npart      = \"Other\"\nmethod    = \"_ZN7Derived6SecondEv\"\n"
	                "windows   = {}\n") != std::string::npos);
	const auto lines = folder.check(gamedata, text);
	const CheckLine *windows = line_of(lines, "Derived::Second", Platform::Windows);
	CHECK(windows != nullptr && windows->status == CheckLine::Status::Missing && windows->detail == "0");
}

// Mirror::Slot is at 3 in Mirror's primary vtable and in its Interface part
// alike. On Windows only the part has it (at 2): that is the index proposed.
void a_part_with_the_primary_index_gives_the_windows_index() {
	const Folder folder;
	ServerBinaries binaries(folder.resolver());
	const std::string gamedata = "\"Games\" { \"tf\" { \"Offsets\" { \"Mirror::Slot\" { \"linux\" \"3\" } } } }\n";
	const auto proposals = propose_recipes(GamedataFile::parse(gamedata), {}, binaries, {Platform::Windows});
	CHECK(proposals.size() == 1 && proposals.front().provable == std::set<Platform>{Platform::Windows});
	const std::string text = all_texts(proposals);
	CHECK(text.find("vtable    = \"Mirror\"\npart      = \"Interface\"\nmethod    = \"_ZN6Mirror4SlotEv\"\n"
	                "windows   = {}\n") != std::string::npos);
	const auto lines = folder.check(gamedata, text);
	const CheckLine *windows = line_of(lines, "Mirror::Slot", Platform::Windows);
	CHECK(windows != nullptr && windows->status == CheckLine::Status::Missing && windows->detail == "2");
	const CheckLine *linux_line = line_of(lines, "Mirror::Slot", Platform::Linux);
	CHECK(linux_line != nullptr && linux_line->status == CheckLine::Status::Ok);
}

void one_table_serves_linux_and_windows() {
	const Folder folder;
	ServerBinaries binaries(folder.resolver());
	const auto proposals =
	    propose_recipes(GamedataFile::parse(offset_file("")), {}, binaries, {Platform::Linux, Platform::Windows});
	CHECK(proposals.size() == 1 &&
	      proposals.front().provable == (std::set<Platform>{Platform::Linux, Platform::Windows}));
	CHECK(all_texts(proposals).find("method    = \"_ZN4Base5FirstEv\"\nwindows   = {}\n\n") != std::string::npos);
}

void a_vtable_recipe_applies_only_to_the_linux_values_it_computes() {
	const Folder folder;
	ServerBinaries binaries(folder.resolver());
	// The same binary for both: index 2 is right for linux, 5 is wrong for
	// linux64.
	const std::string gamedata = offset_file("\"linux64\" \"5\" ");
	const auto proposals =
	    propose_recipes(GamedataFile::parse(gamedata), {}, binaries, {Platform::Linux, Platform::Linux64});
	CHECK(proposals.size() == 1);
	if (proposals.size() != 1) {
		return;
	}
	const Proposal &proposal = proposals.front();
	CHECK(proposal.provable == std::set<Platform>{Platform::Linux});
	CHECK(proposal.linux_tables == std::set<Platform>{Platform::Linux});
	CHECK(proposal.unprovable.count(Platform::Linux64) == 1);
	const std::string text = proposal_text(proposal);
	CHECK(text.find("linux     = {}\n# Base::First, linux64: no vtable index the tool can prove.\n") !=
	      std::string::npos);
	const auto lines = folder.check(gamedata, text);
	const CheckLine *linux_line = line_of(lines, "Base::First", Platform::Linux);
	CHECK(linux_line != nullptr && linux_line->status == CheckLine::Status::Ok);
	CHECK(line_of(lines, "Base::First", Platform::Linux64) == nullptr);
}

// A 32-bit library with a getter, Base::GetCount, that returns the member
// at 0xc4, a setter, Base::SetOther(int), that stores its argument at 0xc8,
// and a getter and a setter of the member at 0xcc, Base::GetLimit and
// Base::SetLimit(int), all of the shape GCC gives them. It serves the
// library as linux, and as linux64 as well when serves_linux64 is set.
struct AccessorFolder {
	gdr_test::TemporaryDirectory directory;
	bool serves_linux64 = false;
	std::filesystem::path gamedata = directory.path() / "x.txt";
	std::filesystem::path library = directory.path() / "server_srv.so";

	AccessorFolder() {
		using gdr_test::ElfFixture;
		ElfFixture elf;
		const std::vector<std::uint8_t> getter{0x55, 0x89, 0xe5, 0x8b, 0x45, 0x08, 0x5d,
		                                       0x8b, 0x80, 0xc4, 0x00, 0x00, 0x00, 0xc3};
		const std::vector<std::uint8_t> setter{0x55, 0x89, 0xe5, 0x8b, 0x45, 0x08, 0x8b, 0x55, 0x0c,
		                                       0x89, 0x90, 0xc8, 0x00, 0x00, 0x00, 0x5d, 0xc3};
		std::vector<std::uint8_t> limit_getter = getter;
		limit_getter[9] = 0xcc;
		std::vector<std::uint8_t> limit_setter = setter;
		limit_setter[11] = 0xcc;
		ElfFixture::put(elf.text, 0, getter);
		ElfFixture::put(elf.text, 0x20, setter);
		ElfFixture::put(elf.text, 0x40, limit_getter);
		ElfFixture::put(elf.text, 0x60, limit_setter);
		elf.add_symbol("_ZN4Base8GetCountEv", ElfFixture::kText, static_cast<std::uint32_t>(getter.size()), true);
		elf.add_symbol("_ZN4Base8SetOtherEi", ElfFixture::kText + 0x20, static_cast<std::uint32_t>(setter.size()),
		               true);
		elf.add_symbol("_ZN4Base8GetLimitEv", ElfFixture::kText + 0x40,
		               static_cast<std::uint32_t>(limit_getter.size()), true);
		elf.add_symbol("_ZN4Base8SetLimitEi", ElfFixture::kText + 0x60,
		               static_cast<std::uint32_t>(limit_setter.size()), true);
		const std::vector<std::uint8_t> bytes = elf.build();
		std::ofstream(library, std::ios::binary)
		    .write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	}

	BinaryResolver resolver() const {
		return [this](Library which, Platform platform) -> std::optional<std::filesystem::path> {
			const bool served = platform == Platform::Linux || (serves_linux64 && platform == Platform::Linux64);
			if (which != Library::Server || !served) {
				return std::nullopt;
			}
			return library;
		};
	}

	std::vector<CheckLine> check(const std::string &gamedata_text, const std::string &recipes) const {
		write_file(gamedata, gamedata_text);
		write_file(directory.path() / "x.recipes.toml", recipes);
		ServerBinaries binaries(resolver());
		return check_file(gamedata, binaries, nullptr);
	}
};

void a_member_with_a_getter_or_setter_is_proposed() {
	const AccessorFolder folder;
	ServerBinaries binaries(folder.resolver());
	// m_bCount's file value is not the one GetCount returns.
	const std::string gamedata = "\"Games\" { \"tf\" { \"Offsets\" {\n"
	                             "\"Base::m_iCount\" { \"linux\" \"196\" }\n"
	                             "\"Base::m_nOther\" { \"linux\" \"200\" }\n"
	                             "\"Base::m_bCount\" { \"linux\" \"5\" } } } }\n";
	const auto proposals = propose_recipes(GamedataFile::parse(gamedata), {}, binaries, platforms_with_binaries(binaries));
	CHECK_EQ(proposals.size(), std::size_t{3});
	if (proposals.size() != 3) {
		return;
	}
	CHECK(proposals[0].kind == Proposal::Kind::Member && proposals[0].provable == std::set<Platform>{Platform::Linux});
	CHECK_EQ(proposal_text(proposals[0]),
	         std::string("# Base::GetCount() returns it.\n"
	                     "[\"Base::m_iCount\"]\n"
	                     "library   = \"server\"\n"
	                     "function  = \"_ZN4Base8GetCountEv\"\n"
	                     "pattern   = '^mov [er]ax, \\[(?!e[bs]p)\\w+\\+(0x[0-9a-f]+)\\]\\n(?:pop ebp\\n)?ret$'\n\n"));
	CHECK(proposals[1].kind == Proposal::Kind::Member && proposals[1].members.size() == 1 &&
	      proposals[1].members.front().is_setter);
	CHECK(proposal_text(proposals[1]).find("# Base::SetOther(int) stores its argument into it.\n") == 0);
	CHECK(proposals[2].provable.empty());
	CHECK_EQ(proposals[2].unprovable.at(Platform::Linux),
	         std::string("No vtable index and no getter or setter the tool can prove: write a member recipe "
	                     "(function, pattern)."));
	const auto lines = folder.check(gamedata, all_texts(proposals));
	for (const char *name : {"Base::m_iCount", "Base::m_nOther"}) {
		const CheckLine *line = line_of(lines, name, Platform::Linux);
		CHECK(line != nullptr && line->status == CheckLine::Status::Ok);
	}
}

// A gamedata file with one member offset, of the value given on linux.
std::string member_file(const std::string &name, const std::string &value) {
	return "\"Games\" { \"tf\" { \"Offsets\" { \"" + name + "\" { \"linux\" \"" + value + "\" } } } }\n";
}

// A recipe table of the name that reads the getter given with the 32-bit
// getter pattern.
std::string getter_recipe(const std::string &name, const std::string &symbol) {
	return "[[\"" + name + "\"]]\nlibrary = \"server\"\nfunction = \"" + symbol + "\"\n" +
	       "pattern = '^mov [er]ax, \\[\\w+\\+(0x[0-9a-f]+)\\]\\n(?:pop ebp\\n)?ret$'\n";
}

void a_member_with_a_getter_and_a_setter_gets_two_tables() {
	const AccessorFolder folder;
	ServerBinaries binaries(folder.resolver());
	const std::string gamedata = member_file("Base::m_iLimit", "204");
	const std::set<Platform> platforms = platforms_with_binaries(binaries);
	const auto proposals = propose_recipes(GamedataFile::parse(gamedata), {}, binaries, platforms);
	CHECK_EQ(proposals.size(), std::size_t{1});
	if (proposals.size() != 1) {
		return;
	}
	CHECK(proposals.front().members.size() == 2 && table_count(proposals.front()) == 2);
	const std::string text = proposal_text(proposals.front());
	CHECK(text.find("# Base::GetLimit() returns it.\n[[\"Base::m_iLimit\"]]\n") == 0);
	CHECK(text.find("\n# Base::SetLimit(int) stores its argument into it.\n[[\"Base::m_iLimit\"]]\n") !=
	      std::string::npos);
	const auto parsed = parse_recipes(text);
	CHECK(parsed.size() == 1 && parsed.front().platforms.at(Platform::Linux).readings.size() == 2);
	const auto lines = folder.check(gamedata, text);
	const CheckLine *line = line_of(lines, "Base::m_iLimit", Platform::Linux);
	CHECK(line != nullptr && line->status == CheckLine::Status::Ok);
}

void a_member_read_once_gets_a_table_of_another_accessor() {
	const AccessorFolder folder;
	ServerBinaries binaries(folder.resolver());
	const std::string gamedata = member_file("Base::m_iLimit", "204");
	const std::string getter = getter_recipe("Base::m_iLimit", "_ZN4Base8GetLimitEv");
	const std::set<Platform> platforms = platforms_with_binaries(binaries);
	const auto proposals = propose_recipes(GamedataFile::parse(gamedata), parse_recipes(getter), binaries, platforms);
	CHECK_EQ(proposals.size(), std::size_t{1});
	if (proposals.size() != 1) {
		return;
	}
	CHECK(proposals.front().members.size() == 1 && proposals.front().members.front().is_setter);
	const std::string text = proposal_text(proposals.front());
	CHECK(text.find("# Base::m_iLimit: its name has a recipe already. Add this as another table of it\n"
	                "# (write every table of the name as [[\"Base::m_iLimit\"]]):\n"
	                "# Base::SetLimit(int) stores its argument into it.\n[[\"Base::m_iLimit\"]]\n") == 0);
	const auto lines = folder.check(gamedata, getter + text);
	const CheckLine *line = line_of(lines, "Base::m_iLimit", Platform::Linux);
	CHECK(line != nullptr && line->status == CheckLine::Status::Ok);
	// Read twice, or once with no other accessor left, it gets nothing.
	CHECK(propose_recipes(GamedataFile::parse(gamedata), parse_recipes(getter + text), binaries, platforms).empty());
	CHECK(propose_recipes(GamedataFile::parse(member_file("Base::m_iCount", "196")),
	                      parse_recipes(getter_recipe("Base::m_iCount", "_ZN4Base8GetCountEv")), binaries, platforms)
	          .empty());
}

// A gamedata file with one member offset, of the value given on linux and
// linux64.
std::string member_file_of_both(const std::string &name, const std::string &value) {
	return "\"Games\" { \"tf\" { \"Offsets\" { \"" + name + "\" { \"linux\" \"" + value + "\" \"linux64\" \"" +
	       value + "\" } } } }\n";
}

// A recipe table of the name that reads the getter given on linux alone.
std::string linux_getter_recipe(const std::string &name, const std::string &symbol) {
	return "[[\"" + name + "\"]]\nlibrary = \"server\"\nfunction = \"" + symbol + "\"\n" +
	       "linux = { pattern = '^mov [er]ax, \\[\\w+\\+(0x[0-9a-f]+)\\]\\n(?:pop ebp\\n)?ret$' }\n";
}

void an_accessor_read_on_one_platform_is_proposed_for_another() {
	AccessorFolder folder;
	folder.serves_linux64 = true;
	ServerBinaries binaries(folder.resolver());
	const std::string gamedata = member_file_of_both("Base::m_iCount", "196");
	const std::string getter = linux_getter_recipe("Base::m_iCount", "_ZN4Base8GetCountEv");
	const std::set<Platform> platforms = platforms_with_binaries(binaries);
	const auto proposals = propose_recipes(GamedataFile::parse(gamedata), parse_recipes(getter), binaries, platforms);
	CHECK_EQ(proposals.size(), std::size_t{1});
	if (proposals.size() != 1) {
		return;
	}
	CHECK(proposals.front().unprovable.empty());
	CHECK(proposals.front().members.size() == 1 &&
	      proposals.front().members.front().function == "_ZN4Base8GetCountEv" &&
	      proposals.front().members.front().patterns.size() == 1 &&
	      proposals.front().members.front().patterns.count(Platform::Linux64) == 1);
	const auto lines = folder.check(gamedata, getter + proposal_text(proposals.front()));
	const CheckLine *line = line_of(lines, "Base::m_iCount", Platform::Linux64);
	CHECK(line != nullptr && line->status == CheckLine::Status::Ok);
}

void two_tables_for_a_name_with_a_recipe_get_one_note() {
	AccessorFolder folder;
	folder.serves_linux64 = true;
	ServerBinaries binaries(folder.resolver());
	const std::string gamedata = member_file_of_both("Base::m_iLimit", "204");
	const std::string getter = linux_getter_recipe("Base::m_iLimit", "_ZN4Base8GetLimitEv");
	const std::set<Platform> platforms = platforms_with_binaries(binaries);
	const auto proposals = propose_recipes(GamedataFile::parse(gamedata), parse_recipes(getter), binaries, platforms);
	CHECK_EQ(proposals.size(), std::size_t{1});
	if (proposals.size() != 1) {
		return;
	}
	CHECK(proposals.front().members.size() == 2);
	const std::string text = proposal_text(proposals.front());
	const std::string note = "# Base::m_iLimit: its name has a recipe already. Add these as more tables of it\n"
	                         "# (write every table of the name as [[\"Base::m_iLimit\"]]):\n";
	CHECK(text.find(note + "# Base::GetLimit() returns it.\n[[\"Base::m_iLimit\"]]\n") == 0);
	CHECK(text.find("its name has a recipe already", note.size()) == std::string::npos);
	CHECK(text.find("\n# Base::SetLimit(int) stores its argument into it.\n[[\"Base::m_iLimit\"]]\n") !=
	      std::string::npos);
	const auto lines = folder.check(gamedata, getter + text);
	for (const Platform platform : {Platform::Linux, Platform::Linux64}) {
		const CheckLine *line = line_of(lines, "Base::m_iLimit", platform);
		CHECK(line != nullptr && line->status == CheckLine::Status::Ok);
	}
}

void knows_which_platforms_have_binaries() {
	const Folder folder;
	ServerBinaries binaries(folder.resolver());
	CHECK(platforms_with_binaries(binaries) ==
	      (std::set<Platform>{Platform::Linux, Platform::Linux64, Platform::Windows}));
}

void a_signature_and_an_offset_of_one_name_are_tables_of_an_array() {
	const Folder folder;
	ServerBinaries binaries(folder.resolver());
	const std::string gamedata =
	    "\"Games\" { \"tf\" { \"Signatures\" { \"Base::First\" { \"library\" \"server\" \"linux\" "
	    "\"@_ZN4Base5FirstEv\" } }\n"
	    "\"Offsets\" { \"Base::First\" { \"linux\" \"2\" } } } }\n";
	const auto proposals = propose_recipes(GamedataFile::parse(gamedata), {}, binaries, kWindowsOnly);
	CHECK(proposals.size() == 2 && proposals[0].shares_name && proposals[1].shares_name);
	const std::string text = all_texts(proposals);
	CHECK(text.find("\n[\"Base::First\"]") == std::string::npos);
	CHECK(text.find("\n[[\"Base::First\"]]\n") != std::string::npos);
	const auto lines = folder.check(gamedata, text);
	const CheckLine *windows = line_of(lines, "Base::First", Platform::Windows);
	CHECK(windows != nullptr && windows->status == CheckLine::Status::Missing);
}

void a_name_read_in_another_section_gets_the_games_of_its_own() {
	const Folder folder;
	ServerBinaries binaries(folder.resolver());
	// "#default" has an older value of the name, which the check reads too.
	const std::string gamedata = "\"Games\" { \"#default\" { \"Offsets\" { \"Base::First\" { \"linux\" \"9\" } } }\n"
	                             "\"tf\" { \"Offsets\" { \"Base::First\" { \"linux\" \"2\" } } } }\n";
	const auto proposals = propose_recipes(GamedataFile::parse(gamedata), {}, binaries, {Platform::Linux});
	CHECK(proposals.size() == 1 && proposals.front().games == std::optional<std::string>("tf"));
	const auto lines = folder.check(gamedata, all_texts(proposals));
	for (const CheckLine &line : lines) {
		CHECK(line.status == CheckLine::Status::Ok);
	}
}


void a_numeric_key_is_proposed_and_a_text_key_is_left_alone() {
	const AccessorFolder folder;
	ServerBinaries binaries(folder.resolver());
	const std::string gamedata = "\"Games\" { \"tf\" { \"Keys\" {\n"
	                             "\"Base::m_iCount\" { \"linux\" \"196\" }\n"
	                             "\"Library\" { \"linux\" \"server_srv.so\" } } } }\n";
	const auto proposals = propose_recipes(GamedataFile::parse(gamedata), {}, binaries, platforms_with_binaries(binaries));
	CHECK(proposals.size() == 1 && proposals.front().name == "Base::m_iCount" &&
	      proposals.front().kind == Proposal::Kind::Member);
	const auto lines = folder.check(gamedata, all_texts(proposals));
	const CheckLine *key = line_of(lines, "Keys/Base::m_iCount", Platform::Linux);
	CHECK(key != nullptr && key->status == CheckLine::Status::Ok);
}

void a_member_with_two_patterns_gets_a_table_per_platform() {
	Proposal proposal{Proposal::Kind::Member, "C::m_x", "tf", "C::m_x"};
	proposal.provable = {Platform::Linux, Platform::Linux64};
	proposal.library = "server";
	const std::map<Platform, std::string> patterns{{Platform::Linux, "^a (0x[0-9a-f]+)$"},
	                                               {Platform::Linux64, "^b (0x[0-9a-f]+)$"}};
	proposal.members = {
	    MemberRecipe{Library::Server, "_ZN1C4GetXEv", false, patterns, {Platform::Linux, Platform::Linux64}}};
	const std::string text = proposal_text(proposal);
	CHECK_EQ(text, std::string("# C::GetX() returns it.\n"
	                           "[\"C::m_x\"]\n"
	                           "library   = \"server\"\n"
	                           "function  = \"_ZN1C4GetXEv\"\n"
	                           "linux     = { pattern = '^a (0x[0-9a-f]+)$' }\n"
	                           "linux64   = { pattern = '^b (0x[0-9a-f]+)$' }\n\n"));
	const auto parsed = parse_recipes(text);
	CHECK(parsed.size() == 1 && parsed.front().platforms.size() == 2);
}

void a_bare_method_name_is_found_in_any_class_on_linux() {
	const Folder folder;
	ServerBinaries binaries(folder.resolver());
	const std::string gamedata = "\"Games\" { \"tf\" { \"Offsets\" { \"First\" { \"linux\" \"2\" } } } }\n";
	const auto proposals = propose_recipes(GamedataFile::parse(gamedata), {}, binaries, {Platform::Linux});
	CHECK(proposals.size() == 1 && proposals.front().provable == std::set<Platform>{Platform::Linux});
	const auto lines = folder.check(gamedata, all_texts(proposals));
	const CheckLine *linux_line = line_of(lines, "First", Platform::Linux);
	CHECK(linux_line != nullptr && linux_line->status == CheckLine::Status::Ok);
}

} // namespace

int main() {
	RUN_TEST(a_proposed_vtable_index_is_what_the_check_computes);
	RUN_TEST(a_proposed_signature_is_what_the_check_computes);
	RUN_TEST(says_why_a_value_is_unprovable);
	RUN_TEST(a_name_with_a_recipe_gets_another_table);
	RUN_TEST(a_signature_is_proposed_in_the_library_sourcemod_reads_it_from);
	RUN_TEST(a_section_other_than_tf_gets_its_games);
	RUN_TEST(a_linux_vtable_index_is_proposed_when_the_file_has_it);
	RUN_TEST(a_linux_vtable_index_in_a_part_is_proposed);
	RUN_TEST(a_windows_vtable_index_in_a_part_is_proposed);
	RUN_TEST(a_part_with_the_primary_index_gives_the_windows_index);
	RUN_TEST(one_table_serves_linux_and_windows);
	RUN_TEST(a_vtable_recipe_applies_only_to_the_linux_values_it_computes);
	RUN_TEST(a_member_with_a_getter_or_setter_is_proposed);
	RUN_TEST(a_member_with_a_getter_and_a_setter_gets_two_tables);
	RUN_TEST(a_member_read_once_gets_a_table_of_another_accessor);
	RUN_TEST(an_accessor_read_on_one_platform_is_proposed_for_another);
	RUN_TEST(two_tables_for_a_name_with_a_recipe_get_one_note);
	RUN_TEST(knows_which_platforms_have_binaries);
	RUN_TEST(a_signature_and_an_offset_of_one_name_are_tables_of_an_array);
	RUN_TEST(a_name_read_in_another_section_gets_the_games_of_its_own);
	RUN_TEST(a_numeric_key_is_proposed_and_a_text_key_is_left_alone);
	RUN_TEST(a_member_with_two_patterns_gets_a_table_per_platform);
	RUN_TEST(a_bare_method_name_is_found_in_any_class_on_linux);
	return gdr_test::exit_code();
}
