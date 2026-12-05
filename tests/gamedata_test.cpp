// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/gamedata.hpp"

#include <string>
#include <vector>

#include "check.hpp"

using namespace gamedata_recipes;

namespace {

// A gamedata file with a value of every section, comments of every kind
// and a byte order mark.
const std::string kGamedata = "\xEF\xBB\xBF"
                              "\"Games\"\n"
                              "{\n"
                              "\t\"tf\"\n"
                              "\t{\n"
                              "\t\t\"Offsets\"\n"
                              "\t\t{\n"
                              "\t\t\t\"CNetChan::SendNetMsg\" // the vtable index\n"
                              "\t\t\t{\n"
                              "\t\t\t\t\"linux\"   \"38\"\n"
                              "\t\t\t\t\"windows\" \"37\"\n"
                              "\t\t\t}\n"
                              "\t\t}\n"
                              "\t\t\"Signatures\"\n"
                              "\t\t{\n"
                              "\t\t\t\"Shutdown\" { \"linux\" \"@_ZN11CHLTVServer8ShutdownEv\" }\n"
                              "\t\t\t\"Reload\"   { \"linux\" \"\\x55\\x8B\" }\n"
                              "\t\t}\n"
                              "\t\t/* SourceScramble's\n"
                              "\t\t   patches */\n"
                              "\t\t\"MemPatches\"\n"
                              "\t\t{\n"
                              "\t\t\t\"Shutdown::nop\"\n"
                              "\t\t\t{\n"
                              "\t\t\t\t\"signature\" \"Shutdown\"\n"
                              "\t\t\t\t\"verify\"    \"\\x74\"\n"
                              "\t\t\t\t\"linux\" { \"offset\" \"48h\"  \"patch\" \"\\x90\\x90\" }\n"
                              "\t\t\t\t\"windows\" { \"offset\" \"10h\" }\n"
                              "\t\t\t}\n"
                              "\t\t\t\"Reload::nop\" { \"signature\" \"Reload\" \"offset\" \"5\" }\n"
                              "\t\t}\n"
                              "\t\t\"Addresses\"\n"
                              "\t\t{\n"
                              "\t\t\t\"m_DemoRecorder\"\n"
                              "\t\t\t{\n"
                              "\t\t\t\t\"linux\" { \"signature\" \"Shutdown\" \"read\" \"24\" \"offset\" \"4\" }\n"
                              "\t\t\t}\n"
                              "\t\t\t\"shared_read\"\n"
                              "\t\t\t{ \"signature\" \"Shutdown\" \"read\" \"8\" \"linux\" { \"read\" \"2\" } }\n"
                              "\t\t}\n"
                              "\t}\n"
                              "}\n";

const OffsetEntry *find_entry(const std::vector<OffsetEntry> &entries, const std::string &name,
                              const std::string &platform) {
	for (const auto &entry : entries) {
		if (entry.name == name && entry.platform == platform) {
			return &entry;
		}
	}
	return nullptr;
}

void reads_every_section_in_file_order() {
	const GamedataFile file = GamedataFile::parse(kGamedata);
	const auto &entries = file.entries();
	std::vector<std::string> names;
	for (const auto &entry : entries) {
		names.push_back(std::string(section_key(entry.section())) + "/" + entry.name + "/" + entry.platform);
	}
	const std::vector<std::string> expected = {
	    "Offsets/CNetChan::SendNetMsg/linux", "Offsets/CNetChan::SendNetMsg/windows",
	    "MemPatches/Shutdown::nop/linux",     "MemPatches/Shutdown::nop/windows",
	    "Addresses/m_DemoRecorder/linux",
	};
	CHECK(names == expected);
	CHECK_EQ(entries.front().game, std::string("tf"));
	CHECK_EQ(entries.front().value, std::string("38"));
}

void reads_patch_fields_from_the_patch_and_its_platform() {
	const GamedataFile file = GamedataFile::parse(kGamedata);
	const auto &entries = file.entries();
	const OffsetEntry *patch = find_entry(entries, "Shutdown::nop", "linux");
	CHECK(patch != nullptr);
	if (patch == nullptr) {
		return;
	}
	const auto &fields = std::get<PatchFields>(patch->fields);
	CHECK_EQ(patch->value, std::string("48h"));
	CHECK_EQ(fields.signature_symbol, std::string("_ZN11CHLTVServer8ShutdownEv"));
	CHECK_EQ(fields.verify, std::string("\\x74"));
	CHECK_EQ(fields.patch, std::string("\\x90\\x90"));
	const OffsetEntry *windows = find_entry(entries, "Shutdown::nop", "windows");
	CHECK(windows != nullptr && std::get<PatchFields>(windows->fields).signature_symbol.empty());
}

void reads_the_first_read_of_an_address_in_a_platform_section() {
	const GamedataFile file = GamedataFile::parse(kGamedata);
	const auto &entries = file.entries();
	const OffsetEntry *address = find_entry(entries, "m_DemoRecorder", "linux");
	CHECK(address != nullptr);
	if (address == nullptr) {
		return;
	}
	const auto &fields = std::get<AddressFields>(address->fields);
	CHECK_EQ(address->value, std::string("24"));
	CHECK_EQ(fields.signature, std::string("Shutdown"));
	CHECK_EQ(fields.signature_symbol, std::string("_ZN11CHLTVServer8ShutdownEv"));
	CHECK_EQ(fields.reads.size(), 2u);
	CHECK_EQ(fields.reads.back().key, std::string("offset"));
	// Its first read stands outside the platform section.
	CHECK(find_entry(entries, "shared_read", "linux") == nullptr);
}

void resolves_escapes_in_quoted_strings_only() {
	const auto entries =
	    GamedataFile::parse("\"Games\" { \"tf\" { \"Offsets\" { \"a\\\"b\\q\" { linux 0x10 } } } }").entries();
	CHECK_EQ(entries.size(), 1u);
	CHECK_EQ(entries.front().name, std::string("a\"b\\q"));
	CHECK_EQ(entries.front().value, std::string("0x10"));
}

void reports_syntax_errors_with_their_line() {
	CHECK_THROWS(GamedataFile::parse("\"Games\"\n{\n\t\"tf\"\n\t{\n"), GamedataError,
	             "line 3: section \"tf\" is not closed");
	CHECK_THROWS(GamedataFile::parse("}\n"), GamedataError, "line 1: '}' without an open section");
	CHECK_THROWS(GamedataFile::parse("\n{\n"), GamedataError, "line 2: '{' without a section name");
	CHECK_THROWS(GamedataFile::parse("\"Games\" { \"key\" }"), GamedataError, "key \"key\" without a value");
	CHECK_THROWS(GamedataFile::parse("\"Games\" { \"open"), GamedataError, "unterminated string");
}

void replaces_values_in_place() {
	const GamedataFile file = GamedataFile::parse(kGamedata);
	const auto &entries = file.entries();
	const std::string text = file.with_values({{find_entry(entries, "CNetChan::SendNetMsg", "linux"), 39},
	                                           {find_entry(entries, "Shutdown::nop", "linux"), 0x4A},
	                                           {find_entry(entries, "m_DemoRecorder", "linux"), 12}});
	std::string expected = kGamedata;
	expected.replace(expected.find("\"24\""), 4, "\"12\"");
	expected.replace(expected.find("\"48h\""), 5, "\"4ah\"");
	expected.replace(expected.find("\"38\""), 4, "\"39\"");
	CHECK_EQ(text, expected);
}

void reads_the_new_values_back() {
	const GamedataFile file = GamedataFile::parse(kGamedata);
	std::vector<NewValue> new_values;
	for (const auto &entry : file.entries()) {
		new_values.push_back({&entry, -3});
	}
	const GamedataFile rewritten = GamedataFile::parse(file.with_values(new_values));
	CHECK_EQ(rewritten.entries().size(), file.entries().size());
	for (const auto &entry : rewritten.entries()) {
		CHECK_EQ(parse_offset_value(entry.section(), entry.value), -3L);
	}
	CHECK(rewritten.text().find("// the vtable index\n") != std::string::npos);
	CHECK(rewritten.text().find("/* SourceScramble's\n\t\t   patches */") != std::string::npos);
	CHECK(rewritten.text().find("\"offset\" \"4\"") != std::string::npos);
}

void refuses_a_new_value_for_an_entry_of_another_file() {
	const GamedataFile file = GamedataFile::parse(kGamedata);
	const GamedataFile copy = file;
	CHECK_THROWS(copy.with_values({{&file.entries().front(), 1}}), GamedataError, "an entry of another gamedata file");
}

void renders_an_override_of_every_section() {
	const GamedataFile file = GamedataFile::parse(kGamedata);
	const auto &entries = file.entries();
	const std::string text = render_override({"Generated", "by a test."},
	                                         {{find_entry(entries, "CNetChan::SendNetMsg", "linux"), 39},
	                                          {find_entry(entries, "m_DemoRecorder", "linux"), 12},
	                                          {find_entry(entries, "Shutdown::nop", "linux"), 0x49}});
	const std::string expected = "// Generated\n"
	                             "// by a test.\n"
	                             "\"Games\"\n"
	                             "{\n"
	                             "\t\"tf\"\n"
	                             "\t{\n"
	                             "\t\t\"Offsets\"\n"
	                             "\t\t{\n"
	                             "\t\t\t\"CNetChan::SendNetMsg\"\n"
	                             "\t\t\t{\n"
	                             "\t\t\t\t\"linux\"\t\"39\"\n"
	                             "\t\t\t}\n"
	                             "\t\t}\n"
	                             "\t\t\"MemPatches\"\n"
	                             "\t\t{\n"
	                             "\t\t\t\"Shutdown::nop\"\n"
	                             "\t\t\t{\n"
	                             "\t\t\t\t\"linux\"\n"
	                             "\t\t\t\t{\n"
	                             "\t\t\t\t\t\"offset\"\t\"73\"\n"
	                             "\t\t\t\t}\n"
	                             "\t\t\t}\n"
	                             "\t\t}\n"
	                             "\t\t\"Addresses\"\n"
	                             "\t\t{\n"
	                             "\t\t\t\"m_DemoRecorder\"\n"
	                             "\t\t\t{\n"
	                             "\t\t\t\t\"linux\"\n"
	                             "\t\t\t\t{\n"
	                             "\t\t\t\t\t\"signature\"\t\"Shutdown\"\n"
	                             "\t\t\t\t\t\"read\"\t\"12\"\n"
	                             "\t\t\t\t\t\"offset\"\t\"4\"\n"
	                             "\t\t\t\t}\n"
	                             "\t\t\t}\n"
	                             "\t\t}\n"
	                             "\t}\n"
	                             "}\n";
	CHECK_EQ(text, expected);
}

// Keys with and without a platform section, after an "OS" key of text.
const std::string kKeys = "\"Games\" { \"tf\" { \"Keys\" {\n"
                          "\t\"OS\" { \"linux\" \"linux\" }\n"
                          "\t\"Info::m_flDamage\" \"48\"\n"
                          "\t\"Info::m_hAttacker\" { \"linux\" \"40\" \"windows\" \"36\" }\n"
                          "} } }\n";

void reads_keys_with_and_without_a_platform() {
	const GamedataFile file = GamedataFile::parse(kKeys);
	std::vector<std::string> names;
	for (const auto &entry : file.entries()) {
		names.push_back(std::string(section_key(entry.section())) + "/" + entry.name + "/" + entry.platform + "=" +
		                entry.value);
	}
	const std::vector<std::string> expected = {"Keys/OS/linux=linux", "Keys/Info::m_flDamage/=48",
	                                           "Keys/Info::m_hAttacker/linux=40",
	                                           "Keys/Info::m_hAttacker/windows=36"};
	CHECK(names == expected);
	CHECK(find_entry(file.entries(), "Info::m_flDamage", "")->is_for_every_platform());
	CHECK(!find_entry(file.entries(), "Info::m_hAttacker", "linux")->is_for_every_platform());
}

void writes_a_key_of_one_platform_but_not_one_of_every_platform() {
	const GamedataFile file = GamedataFile::parse(kKeys);
	const auto &entries = file.entries();
	std::string expected = kKeys;
	expected.replace(expected.find("\"40\""), 4, "\"44\"");
	CHECK_EQ(file.with_values({{find_entry(entries, "Info::m_hAttacker", "linux"), 44}}), expected);
	CHECK_THROWS(file.with_values({{find_entry(entries, "Info::m_flDamage", ""), 52}}), GamedataError,
	             "the key Info::m_flDamage holds the value of every platform, so it is not written");
}

void renders_keys_in_an_override_as_they_stand() {
	const GamedataFile file = GamedataFile::parse(kKeys);
	const auto &entries = file.entries();
	const std::string text = render_override({}, {{find_entry(entries, "Info::m_flDamage", ""), 52},
	                                              {find_entry(entries, "Info::m_hAttacker", "linux"), 44}});
	const std::string expected = "\"Games\"\n{\n\t\"tf\"\n\t{\n\t\t\"Keys\"\n\t\t{\n"
	                             "\t\t\t\"Info::m_flDamage\"\t\"52\"\n"
	                             "\t\t\t\"Info::m_hAttacker\"\n\t\t\t{\n\t\t\t\t\"linux\"\t\"44\"\n\t\t\t}\n"
	                             "\t\t}\n\t}\n}\n";
	CHECK_EQ(text, expected);
}

void formats_values_like_the_old_ones() {
	CHECK_EQ(format_like("72", 73), std::string("73"));
	CHECK_EQ(format_like("0x48", 74), std::string("0x4a"));
	CHECK_EQ(format_like("0X4A", 75), std::string("0X4B"));
	CHECK_EQ(format_like("48h", 74), std::string("4ah"));
	CHECK_EQ(format_like("4AH", 75), std::string("4BH"));
	CHECK_EQ(format_like("-0x48", -74), std::string("-0x4a"));
	CHECK_EQ(format_like("48h", -74), std::string("-4ah"));
	CHECK_EQ(format_like("-72", -73), std::string("-73"));
}

void parses_values_like_their_readers() {
	CHECK_EQ(parse_offset_value(Section::Offsets, "72"), 72L);
	CHECK_EQ(parse_offset_value(Section::Offsets, "0x48"), 72L);
	CHECK_EQ(parse_offset_value(Section::Offsets, "-0x48"), -72L);
	CHECK_EQ(parse_offset_value(Section::Offsets, "010"), 8L);
	CHECK_EQ(parse_offset_value(Section::Addresses, "010"), 8L);
	CHECK_EQ(parse_offset_value(Section::Keys, "0x30"), 48L);
	CHECK_EQ(parse_offset_value(Section::MemPatches, "48h"), 72L);
	CHECK_EQ(parse_offset_value(Section::MemPatches, "0x48"), 72L);
	CHECK_EQ(parse_offset_value(Section::MemPatches, "010"), 10L);
	CHECK_THROWS(parse_offset_value(Section::Offsets, "48h"), GamedataError, "\"48h\" is not a whole number");
	CHECK_THROWS(parse_offset_value(Section::MemPatches, ""), GamedataError, "is not a whole number");
	CHECK_THROWS(parse_offset_value(Section::Offsets, "99999999999999999999"), GamedataError,
	             "is not a whole number");
}

void parses_patch_bytes() {
	CHECK(parse_patch_bytes("\\x74\\x64") == std::vector<std::uint8_t>({0x74, 0x64}));
	CHECK(parse_patch_bytes("74 64 2A") == std::vector<std::uint8_t>({0x74, 0x64, 0x2A}));
	CHECK(parse_patch_bytes("").empty());
	CHECK_THROWS(parse_patch_bytes("\\x7g"), GamedataError, "is not a byte string");
	CHECK_THROWS(parse_patch_bytes("\\x100"), GamedataError, "is not a byte string");
}

} // namespace

int main() {
	RUN_TEST(reads_every_section_in_file_order);
	RUN_TEST(reads_patch_fields_from_the_patch_and_its_platform);
	RUN_TEST(reads_the_first_read_of_an_address_in_a_platform_section);
	RUN_TEST(resolves_escapes_in_quoted_strings_only);
	RUN_TEST(reports_syntax_errors_with_their_line);
	RUN_TEST(replaces_values_in_place);
	RUN_TEST(reads_the_new_values_back);
	RUN_TEST(refuses_a_new_value_for_an_entry_of_another_file);
	RUN_TEST(renders_an_override_of_every_section);
	RUN_TEST(reads_keys_with_and_without_a_platform);
	RUN_TEST(writes_a_key_of_one_platform_but_not_one_of_every_platform);
	RUN_TEST(renders_keys_in_an_override_as_they_stand);
	RUN_TEST(formats_values_like_the_old_ones);
	RUN_TEST(parses_values_like_their_readers);
	RUN_TEST(parses_patch_bytes);
	return gdr_test::exit_code();
}
