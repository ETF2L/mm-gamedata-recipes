// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/tf2_gamedata.hpp"

#include <string>
#include <vector>

#include "check.hpp"

using namespace gamedata_recipes;

namespace {

// A section with one "#supported" section of those keys, which ends at
// offset 10 of the text.
GameSection with_supported(const std::string &name, std::vector<std::pair<std::string, std::string>> keys) {
	return {name, {{std::move(keys), 10}}};
}

void reads_the_sections_a_tf2_server_reads() {
	// What stands after the "#supported" section, at offset 20.
	const auto reads = [](const GameSection &section) { return tf2_reads(section, 20); };
	CHECK(reads({"tf", {}}));
	CHECK(reads({"*", {}}));
	CHECK(reads({"#default", {}}));
	CHECK(reads(with_supported("#default", {{"engine", "orangebox_valve"}})));
	CHECK(reads(with_supported("#default", {{"engine", "tf2"}})));
	CHECK(reads(with_supported("#default", {{"game", "tf"}, {"engine", "bms"}})));
	// SourceMod reads "#supported" in order: an engine that did not match
	// keeps a later matching game from counting.
	CHECK(!reads(with_supported("#default", {{"engine", "bms"}, {"game", "tf"}})));
	CHECK(reads(with_supported("#default", {{"game", "ship"}, {"game", "tf"}})));
	CHECK(!reads(with_supported("#default", {{"engine", "bms"}, {"game", "ship"}})));
	// An empty "#supported" supports nothing.
	CHECK(!reads(with_supported("#default", {})));
	CHECK(!reads({"cstrike", {}}));
	// Only a "#default" section heeds "#supported".
	CHECK(reads(with_supported("tf", {{"engine", "bms"}})));
}

void reads_what_stands_before_a_supported_section_that_rules_tf2_out() {
	CHECK(tf2_reads(with_supported("#default", {{"engine", "bms"}}), 5));
	CHECK(!tf2_reads(with_supported("#default", {{"engine", "bms"}}), 20));
	// A second "#supported" counts only when SourceMod reads on to it.
	const GameSection twice{"#default", {{{{"engine", "tf2"}}, 10}, {{{"engine", "bms"}}, 30}}};
	CHECK(tf2_reads(twice, 20));
	CHECK(!tf2_reads(twice, 40));
	// From the file: the offset before an empty "#supported" counts, the one
	// after it does not.
	const GamedataFile gamedata = GamedataFile::parse(
	    "\"Games\" { \"#default\" { \"Offsets\" { \"Before\" { \"windows\" \"1\" } }\n"
	    "\"Signatures\" { \"F\" { \"windows\" \"\\x01\" } }\n"
	    "\"#supported\" { }\n"
	    "\"Offsets\" { \"After\" { \"windows\" \"2\" } }\n"
	    "\"Signatures\" { \"G\" { \"windows\" \"\\x02\" } } } }\n");
	const auto groups = tf2_value_groups(gamedata);
	CHECK(groups.size() == 1 && groups.front().name == "Before");
	const auto signatures = tf2_signature_entries(gamedata);
	CHECK(signatures.size() == 1 && signatures.front().name == "F");
}

void names_values_as_reports_do() {
	CHECK_EQ(display_name(Section::Offsets, "O"), std::string("O"));
	CHECK_EQ(display_name(Section::MemPatches, "P"), std::string("MemPatches/P"));
	CHECK_EQ(display_name(Section::Keys, "K"), std::string("Keys/K"));
	CHECK_EQ(signature_display_name("F"), std::string("Signatures/F"));
}

void a_later_section_overrides_the_keys_it_has() {
	const GamedataFile gamedata = GamedataFile::parse(
	    "\"Games\" { \"#default\" { \"Signatures\" { \"F\" { \"library\" \"engine\" \"linux\" \"@f\" \"windows\" \"\\x01\" } } }\n"
	    "\"tf\" { \"Signatures\" { \"F\" { \"library\" \"engine\" \"windows\" \"\\x02\" } } } }\n");
	const auto entries = tf2_signature_entries(gamedata);
	CHECK_EQ(entries.size(), std::size_t{1});
	CHECK_EQ(entries.front().game, std::string("tf"));
	CHECK_EQ(entries.front().values.at("windows"), std::string("\\x02"));
	CHECK_EQ(entries.front().values.at("linux"), std::string("@f"));
	CHECK_EQ(*linux_reference(entries.front().values, Platform::Windows64), std::string("@f"));
	CHECK_EQ(linux_symbol(entries.front(), Platform::Windows), std::string("f"));
	CHECK_EQ(symbol_on(entries.front(), Platform::Linux), std::string("f"));
	CHECK_EQ(symbol_on(entries.front(), Platform::Windows), std::string());
	CHECK(signature_named(entries, "F") == &entries.front());
	CHECK(signature_named(entries, "G") == nullptr);
}

void a_value_keeps_the_library_of_the_entry_it_comes_from() {
	const GamedataFile gamedata = GamedataFile::parse(
	    "\"Games\" { \"#default\" { \"Signatures\" { \"F\" { \"library\" \"engine\" \"linux\" \"@f\" \"windows\" \"\\x01\" } } }\n"
	    "\"tf\" { \"Signatures\" { \"F\" { \"library\" \"server\" \"windows\" \"\\x02\" \"windows64\" \"\" } } } }\n");
	const auto entries = tf2_signature_entries(gamedata);
	CHECK_EQ(entries.size(), std::size_t{1});
	const SignatureEntry &entry = entries.front();
	// SourceMod resolves linux's "@f" in the engine, windows' bytes in the
	// server: each where the section it read the value from says.
	CHECK_EQ(entry.library_on(Platform::Linux), std::string("engine"));
	CHECK_EQ(entry.library_on(Platform::Windows), std::string("server"));
	// Without a value, the library of the entry new keys are written into.
	CHECK_EQ(entry.library_on(Platform::Windows64), std::string("server"));
	CHECK_EQ(entry.library_on(Platform::Linux64), std::string("server"));
	CHECK_EQ(entry.library, std::string("server"));
}

void an_empty_signature_overrides_nothing() {
	const GamedataFile gamedata = GamedataFile::parse(
	    "\"Games\" { \"#default\" { \"Signatures\" { \"F\" { \"windows\" \"\\x01\" } } }\n"
	    "\"tf\" { \"Signatures\" { \"F\" { \"windows\" \"\" \"linux\" \"\" } } } }\n");
	const auto entries = tf2_signature_entries(gamedata);
	CHECK_EQ(entries.front().values.at("windows"), std::string("\\x01"));
	CHECK_EQ(entries.front().values.at("linux"), std::string());
}

void a_default_section_after_tf_counts() {
	// SourceMod reads "#default" after "tf" in both of its passes: its
	// signature is the one a patch of "tf" counts from.
	const GamedataFile gamedata = GamedataFile::parse(
	    "\"Games\" { \"tf\" { \"Signatures\" { \"F\" { \"linux\" \"@in_tf\" } }\n"
	    "\"MemPatches\" { \"P\" { \"signature\" \"F\" \"linux\" { \"offset\" \"1\" } } }\n"
	    "\"Offsets\" { \"O\" { \"windows\" \"1\" \"linux\" \"3\" } } }\n"
	    "\"#default\" { \"Signatures\" { \"F\" { \"linux\" \"@in_default\" } }\n"
	    "\"Offsets\" { \"O\" { \"windows\" \"2\" } } } }\n");
	const auto entries = tf2_signature_entries(gamedata);
	CHECK_EQ(entries.size(), std::size_t{1});
	CHECK_EQ(entries.front().game, std::string("#default"));
	CHECK_EQ(symbol_on(entries.front(), Platform::Linux), std::string("in_default"));
	const auto groups = tf2_value_groups(gamedata);
	CHECK_EQ(groups.size(), std::size_t{2});
	CHECK_EQ(groups.back().name, std::string("O"));
	CHECK_EQ(groups.back().game, std::string("#default"));
	CHECK_EQ(groups.back().by_platform.at("windows")->value, std::string("2"));
	CHECK_EQ(groups.back().by_platform.at("linux")->value, std::string("3"));
}

void tf_wins_over_a_default_for_the_base_engine_only() {
	// A "#default" for "orangebox_valve" alone is read in the first pass
	// only; "tf" is read again in the second and counts.
	const GamedataFile gamedata = GamedataFile::parse(
	    "\"Games\" { \"tf\" { \"Signatures\" { \"F\" { \"linux\" \"@in_tf\" } } }\n"
	    "\"#default\" { \"#supported\" { \"engine\" \"orangebox_valve\" }\n"
	    "\"Signatures\" { \"F\" { \"linux\" \"@in_default\" } } } }\n");
	const auto entries = tf2_signature_entries(gamedata);
	CHECK_EQ(entries.size(), std::size_t{1});
	CHECK_EQ(entries.front().game, std::string("tf"));
	CHECK_EQ(symbol_on(entries.front(), Platform::Linux), std::string("in_tf"));
}

void leaves_out_sections_the_server_does_not_read() {
	const GamedataFile gamedata = GamedataFile::parse(
	    "\"Games\" { \"cstrike\" { \"Signatures\" { \"F\" { \"linux\" \"@f\" } } \"Offsets\" { \"O\" { \"linux\" \"1\" } } } }\n");
	CHECK(tf2_signature_entries(gamedata).empty());
	CHECK(tf2_value_groups(gamedata).empty());
}

} // namespace

int main() {
	RUN_TEST(reads_the_sections_a_tf2_server_reads);
	RUN_TEST(reads_what_stands_before_a_supported_section_that_rules_tf2_out);
	RUN_TEST(names_values_as_reports_do);
	RUN_TEST(a_later_section_overrides_the_keys_it_has);
	RUN_TEST(a_value_keeps_the_library_of_the_entry_it_comes_from);
	RUN_TEST(an_empty_signature_overrides_nothing);
	RUN_TEST(a_default_section_after_tf_counts);
	RUN_TEST(tf_wins_over_a_default_for_the_base_engine_only);
	RUN_TEST(leaves_out_sections_the_server_does_not_read);
	return gdr_test::exit_code();
}
