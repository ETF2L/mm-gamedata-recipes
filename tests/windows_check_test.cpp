// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/windows_check.hpp"

#include <fstream>

#include "check.hpp"
#include "pe_fixture.hpp"
#include "temporary_directory.hpp"

using namespace gamedata_recipes;
using gdr_test::CodeFixture;

namespace {

// A server folder with the DLL of the fixture as the 32-bit Windows server
// binary and a Linux binary that has nothing to do with it as its partner:
// enough for recipes that name their function by a text.
struct ServerFolder {
	gdr_test::TemporaryDirectory directory;
	std::filesystem::path dll = directory.path() / "server.dll";

	ServerFolder() {
		const std::vector<std::uint8_t> bytes = CodeFixture::make().build();
		std::ofstream(dll, std::ios::binary).write(reinterpret_cast<const char *>(bytes.data()),
		                                           static_cast<std::streamsize>(bytes.size()));
	}

	BinaryResolver resolver() const {
		return [this](Library library, Platform platform) -> std::optional<std::filesystem::path> {
			if (library != Library::Server) {
				return std::nullopt;
			}
			if (platform == Platform::Windows) {
				return dll;
			}
			return platform == Platform::Linux ? std::optional<std::filesystem::path>(GDR_TEST_BINARY) : std::nullopt;
		};
	}
};

const char *const kGamedata = "\"Games\"\n{\n\t\"tf\"\n\t{\n"
                              "\t\t\"Signatures\"\n\t\t{\n"
                              "\t\t\t\"F\"\n\t\t\t{\n\t\t\t\t\"library\"\t\"server\"\n\t\t\t}\n\t\t}\n"
                              "\t\t\"MemPatches\"\n\t\t{\n"
                              "\t\t\t\"P\"\n\t\t\t{\n\t\t\t\t\"signature\"\t\"F\"\n"
                              "\t\t\t\t\"windows\"\n\t\t\t\t{\n"
                              "\t\t\t\t\t\"offset\"\t\"1h\"\n"
                              "\t\t\t\t\t\"verify\"\t\"\\xFF\\x15\"\n"
                              "\t\t\t\t\t\"patch\"\t\"\\x90\\x90\\x90\\x90\\x90\\x90\"\n"
                              "\t\t\t\t}\n\t\t\t}\n\t\t}\n\t}\n}\n";

const char *const kRecipes = "[\"F\"]\n"
                             "library = \"server\"\n"
                             "windows = { text = \"hello world\" }\n"
                             "windows64 = { text = \"hello world\" }\n"
                             "[\"P\"]\n"
                             "library = \"server\"\n"
                             "[\"P\".windows]\n"
                             "text = \"hello world\"\n"
                             "value = \"position\"\n"
                             "pattern = 'push \"hello world\"\\n(call) \\[Msg\\]$'\n";

WindowsFinding finding_of(const std::vector<WindowsFinding> &findings, const std::string &name,
                                 Platform platform) {
	for (const auto &finding : findings) {
		if (finding.name == name && finding.platform == platform) {
			return finding;
		}
	}
	throw std::runtime_error("no finding for " + name);
}

void writes_a_signature_and_then_the_place_that_counts_from_it() {
	const ServerFolder server;
	ServerBinaries binaries(server.resolver());
	const std::vector<Recipe> recipes = parse_recipes(kRecipes);

	// The signature is missing; without it the patch has nothing to count from.
	const GamedataFile first = GamedataFile::parse(kGamedata);
	const auto first_findings = check_windows(first, recipes, binaries);
	CHECK(finding_of(first_findings, "Signatures/F", Platform::Windows).status == WindowsFinding::Status::Missing);
	const WindowsFinding no_signature = finding_of(first_findings, "MemPatches/P", Platform::Windows);
	CHECK(no_signature.status == WindowsFinding::Status::Failed);
	CHECK(no_signature.detail.find("its signature \"F\" must match once") != std::string::npos);
	// No 64-bit binaries: skipped, and not written.
	const WindowsFinding skipped = finding_of(first_findings, "Signatures/F", Platform::Windows64);
	CHECK(skipped.status == WindowsFinding::Status::Skipped);
	CHECK_EQ(skipped.detail, std::string("no server binary for windows64"));

	const auto with_signature = with_next_edits(first, first_findings);
	CHECK(with_signature.has_value());
	// One key at a time: only the signature was applied.
	CHECK_EQ(with_signature->applied.size(), std::size_t{1});
	CHECK_EQ(first_findings[with_signature->applied.front()].name, std::string("Signatures/F"));
	const GamedataFile second = GamedataFile::parse(with_signature->text);
	const auto second_findings = check_windows(second, recipes, binaries);
	CHECK(finding_of(second_findings, "Signatures/F", Platform::Windows).status == WindowsFinding::Status::Ok);
	const WindowsFinding wrong_offset = finding_of(second_findings, "MemPatches/P", Platform::Windows);
	CHECK(wrong_offset.status == WindowsFinding::Status::Differs);
	CHECK_EQ(wrong_offset.detail, std::string("1h -> dh"));

	const auto with_offset = with_next_edits(second, second_findings);
	CHECK(with_offset.has_value());
	const GamedataFile third = GamedataFile::parse(with_offset->text);
	const auto third_findings = check_windows(third, recipes, binaries);
	const WindowsFinding right_offset = finding_of(third_findings, "MemPatches/P", Platform::Windows);
	CHECK(right_offset.status == WindowsFinding::Status::Ok);
	CHECK_EQ(right_offset.detail, std::string("dh"));
	CHECK(!with_next_edits(third, third_findings).has_value());
}

void a_patch_must_fit_its_instruction() {
	const ServerFolder server;
	ServerBinaries binaries(server.resolver());
	const std::vector<Recipe> recipes = parse_recipes(kRecipes);
	std::string text = kGamedata;
	// A patch of five bytes ends inside the six of "call [Msg]".
	text.replace(text.find("\\x90\\x90\\x90\\x90\\x90\\x90"), 24, "\\x90\\x90\\x90\\x90\\x90");
	const GamedataFile without_signature = GamedataFile::parse(text);
	const GamedataFile gamedata =
	    GamedataFile::parse(with_next_edits(without_signature, check_windows(without_signature, recipes, binaries))->text);
	const WindowsFinding finding = finding_of(check_windows(gamedata, recipes, binaries), "MemPatches/P", Platform::Windows);
	CHECK(finding.status == WindowsFinding::Status::Failed);
	CHECK(finding.detail.find("ends inside an instruction") != std::string::npos);
}

void a_value_that_cannot_be_read_fails_alone() {
	const ServerFolder server;
	ServerBinaries binaries(server.resolver());
	std::string text = kGamedata;
	// An empty signature is one to replace, not the end of the check.
	text.replace(text.find("\"library\"\t\"server\"\n"), 19, "\"library\"\t\"server\"\n\t\t\t\t\"windows\"\t\"\"\n");
	const GamedataFile gamedata = GamedataFile::parse(text);
	const auto findings = check_windows(gamedata, parse_recipes(kRecipes), binaries);
	const WindowsFinding signature = finding_of(findings, "Signatures/F", Platform::Windows);
	CHECK(signature.status == WindowsFinding::Status::Differs);
	CHECK(signature.detail.find("the file's is no signature") != std::string::npos);
	CHECK(finding_of(findings, "MemPatches/P", Platform::Windows).status == WindowsFinding::Status::Failed);
}

// A file with an Offsets entry O, a patch P of F and an address A of F,
// each with a "windows" section, and the signature of F.
const char *const kValues = "\"Games\"\n{\n\t\"tf\"\n\t{\n"
                            "\t\t\"Offsets\" { \"O\" { \"windows\" \"1\" } }\n"
                            "\t\t\"Signatures\" { \"F\" { \"library\" \"server\" } }\n"
                            "\t\t\"MemPatches\" { \"P\" { \"signature\" \"F\" \"windows\" { \"offset\" \"1h\" "
                            "\"verify\" \"\\xFF\" \"patch\" \"\\x90\" } } }\n"
                            "\t\t\"Addresses\" { \"A\" { \"windows\" { \"signature\" \"F\" \"read\" \"1\" } } }\n"
                            "\t}\n}\n";

void an_address_recipe_without_a_position_fails_before_any_binary_is_read() {
	int lookups = 0;
	ServerBinaries binaries([&](Library, Platform) -> std::optional<std::filesystem::path> {
		++lookups;
		return std::nullopt;
	});
	const std::vector<Recipe> recipes =
	    parse_recipes("[\"A\"]\nlibrary = \"server\"\n[\"A\".windows]\ntext = \"hello world\"\n"
	                  "pattern = '(call) \\[Msg\\]$'\n");
	const WindowsFinding finding =
	    finding_of(check_windows(GamedataFile::parse(kValues), recipes, binaries), "Addresses/A", Platform::Windows);
	CHECK(finding.status == WindowsFinding::Status::Failed);
	CHECK_EQ(finding.detail, std::string("an address's recipes must have value = \"operand\" or \"position\""));
	CHECK_EQ(lookups, 0);
}

void a_vtable_recipe_of_a_patch_fails_even_without_binaries() {
	ServerBinaries binaries([](Library, Platform) -> std::optional<std::filesystem::path> { return std::nullopt; });
	const std::vector<Recipe> recipes =
	    parse_recipes("[\"P\"]\nlibrary = \"server\"\n[\"P\".windows]\nvtable = \"A\"\nmethod = \"m\"\n");
	const WindowsFinding finding =
	    finding_of(check_windows(GamedataFile::parse(kValues), recipes, binaries), "MemPatches/P", Platform::Windows);
	CHECK(finding.status == WindowsFinding::Status::Failed);
	CHECK_EQ(finding.detail, std::string("a patch's recipes must have value = \"position\""));
}

void lists_every_reading_of_recipes_that_disagree() {
	const ServerFolder server;
	ServerBinaries binaries(server.resolver());
	// 0xc0 in B, which A calls; the position of the call of Msg in A.
	const std::vector<Recipe> recipes =
	    parse_recipes("[[\"O\"]]\nlibrary = \"server\"\n[\"O\".windows]\npattern = '\\[ecx\\+(0x[0-9a-f]+)\\]'\n"
	                  "via_text = \"hello world\"\nvia_pattern = '^(call) sub_'\n"
	                  "[[\"O\"]]\nlibrary = \"server\"\n[\"O\".windows]\ntext = \"hello world\"\nvalue = \"position\"\n"
	                  "pattern = '(call) \\[Msg\\]$'\n");
	const WindowsFinding finding =
	    finding_of(check_windows(GamedataFile::parse(kValues), recipes, binaries), "O", Platform::Windows);
	CHECK(finding.status == WindowsFinding::Status::Failed);
	CHECK_EQ(finding.detail, std::string("the recipes disagree: #1: 192; #2: 13"));
}

void places_in_different_functions_disagree() {
	const ServerFolder server;
	ServerBinaries binaries(server.resolver());
	// Position 0 of B and of A: equal numbers, different places.
	const std::vector<Recipe> recipes =
	    parse_recipes("[[\"P\"]]\nlibrary = \"server\"\n[\"P\".windows]\nvalue = \"position\"\npattern = '^(mov) '\n"
	                  "via_text = \"hello world\"\nvia_pattern = '^(call) sub_'\n"
	                  "[[\"P\"]]\nlibrary = \"server\"\n[\"P\".windows]\ntext = \"hello world\"\nvalue = \"position\"\n"
	                  "pattern = '^(push) ebp'\n");
	const WindowsFinding finding =
	    finding_of(check_windows(GamedataFile::parse(kValues), recipes, binaries), "MemPatches/P", Platform::Windows);
	CHECK(finding.status == WindowsFinding::Status::Failed);
	CHECK_EQ(finding.detail, std::string("the recipes disagree: #1: 0 into the function at 0x10001020; "
	                                     "#2: 0 into the function at 0x10001000"));
}

void a_signature_is_checked_in_the_library_sourcemod_reads_it_from() {
	const ServerFolder server;
	ServerBinaries binaries(server.resolver());
	std::string text = kGamedata;
	text.replace(text.find("\"library\"\t\"server\""), 19, "\"library\"\t\"engine\"");
	const auto findings = check_windows(GamedataFile::parse(text), parse_recipes(kRecipes), binaries);
	const WindowsFinding signature = finding_of(findings, "Signatures/F", Platform::Windows);
	CHECK(signature.status == WindowsFinding::Status::Failed);
	CHECK_EQ(signature.detail, std::string("the recipe reads server, SourceMod looks the signature up in engine"));
	CHECK(!signature.edit);
}

void a_place_counts_from_a_signature_in_the_library_of_its_recipe() {
	const ServerFolder server;
	ServerBinaries binaries(server.resolver());
	std::string text = kGamedata;
	text.replace(text.find("\"library\"\t\"server\""), 19,
	             "\"library\"\t\"engine\"\n\t\t\t\t\"windows\"\t\"\\x55\\x8B\\xEC\\xE8\"");
	const auto findings = check_windows(GamedataFile::parse(text), parse_recipes(kRecipes), binaries);
	const WindowsFinding patch = finding_of(findings, "MemPatches/P", Platform::Windows);
	CHECK(patch.status == WindowsFinding::Status::Failed);
	CHECK_EQ(patch.detail, std::string("its recipe reads server, its signature \"F\" is in engine"));
}

} // namespace

int main() {
	RUN_TEST(writes_a_signature_and_then_the_place_that_counts_from_it);
	RUN_TEST(a_patch_must_fit_its_instruction);
	RUN_TEST(a_value_that_cannot_be_read_fails_alone);
	RUN_TEST(an_address_recipe_without_a_position_fails_before_any_binary_is_read);
	RUN_TEST(a_vtable_recipe_of_a_patch_fails_even_without_binaries);
	RUN_TEST(lists_every_reading_of_recipes_that_disagree);
	RUN_TEST(places_in_different_functions_disagree);
	RUN_TEST(a_signature_is_checked_in_the_library_sourcemod_reads_it_from);
	RUN_TEST(a_place_counts_from_a_signature_in_the_library_of_its_recipe);
	return gdr_test::exit_code();
}
