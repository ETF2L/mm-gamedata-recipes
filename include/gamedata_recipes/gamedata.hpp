// Copyright 2026 ETF2L Contributors, davenonymous
//
// Reading and writing the numbers of a SourceMod gamedata file that recipes
// compute:
//
//   "Offsets"    { "<name>" { "<platform>" "<value>" } }
//   "MemPatches" { "<name>" { "signature" "<key>"  "<platform>" { "offset" "<value>" ... } } }
//   "Addresses"  { "<name>" { "<platform>" { "signature" "<key>"  "read" "<value>" ... } } }
//   "Keys"       { "<name>" { "<platform>" "<value>" } }  or  { "<name>" "<value>" }
//
// (all inside "Games" { "<game>" { ... } }). "MemPatches" is the section of
// the SourceScramble extension: the offset is the position of the patched
// instruction in the function of the signature, the patch's "verify" bytes
// must be there. Of an Address, the value is its first "read" or "offset":
// the position in the function of the signature that SourceMod reads a
// pointer at or moves to; the later ones count from what was read. A key
// without a platform section holds one value for every platform, Windows
// included: it is checked, but never written into the file. A
// GamedataFile keeps where each value stands in its text, so that values
// can be replaced in place without touching comments or layout.
#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace gamedata_recipes {

class GamedataError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

enum class Section { Offsets, MemPatches, Addresses, Keys };

const char *section_key(Section section);

// A "read" or "offset" of an Address, as written.
struct AddressRead {
	std::string key; // "read" or "offset"
	std::string value;
};

// What only an "Offsets" entry has: nothing beyond the value.
struct OffsetFields {};

// What only a "Keys" entry has: nothing beyond the value.
struct KeyFields {};

// What only a "MemPatches" entry has.
struct PatchFields {
	std::string verify; // the patch's bytes as written, empty when it has none
	std::string patch;
	std::string signature; // the signature's key
};

// What only an "Addresses" entry has.
struct AddressFields {
	std::string signature; // the signature's key
	// Every "read" and "offset" of the platform in SourceMod's order, the
	// first of which is this entry.
	std::vector<AddressRead> reads;
};

// One value of a gamedata file, with what its section adds to it.
struct OffsetEntry {
	std::string game;     // "tf", "#default", ...
	std::string name;     // the offset's, the patch's or the address's key
	// "linux", "linux64", "windows", ...; empty for a key without a platform
	// section, which holds the value of every platform.
	std::string platform;
	std::string value; // the value as written
	std::variant<OffsetFields, PatchFields, AddressFields, KeyFields> fields;

	// Which game section of the file it stands in: an index into
	// GamedataFile::game_sections. A file can have several of one name.
	std::size_t game_section = 0;

	// Where its value stands in the text, as an offset.
	std::size_t at = 0;

	Section section() const {
		if (std::holds_alternative<PatchFields>(fields)) {
			return Section::MemPatches;
		}
		if (std::holds_alternative<KeyFields>(fields)) {
			return Section::Keys;
		}
		return std::holds_alternative<AddressFields>(fields) ? Section::Addresses : Section::Offsets;
	}

	// A key without a platform section: its one value is every platform's.
	bool is_for_every_platform() const { return platform.empty(); }
};

// One key of a "Signatures" entry, as written: a platform with its
// signature ("linux" "@_ZN...", "windows" "\x55\x8B..."), or "library".
struct SignatureKey {
	std::string game;
	std::string name;
	std::string key;
	std::string value;
	std::size_t game_section = 0; // as for OffsetEntry
	std::size_t at = 0;           // as for OffsetEntry
};

// A "#supported" section of a game section: its keys in file order, which
// say which engines and games a "#default" section is for ("engine"
// "orangebox_valve", "game" "tf"), and where it ends in the text (its "}").
struct SupportedSection {
	std::vector<std::pair<std::string, std::string>> keys;
	std::size_t end = 0;
};

// A section of "Games": its name ("tf", "#default") and its "#supported"
// sections, in file order (see tf2_gamedata.hpp for how SourceMod reads
// them).
struct GameSection {
	std::string name;
	std::vector<SupportedSection> supported;
};

// The sections whose entries hold one value per platform key, which
// set_key writes.
enum class KeyedSection { Offsets, Signatures };

// A new value for an entry of a GamedataFile.
struct NewValue {
	const OffsetEntry *entry;
	long value;
};

// The text of a gamedata file with its entries: every Offsets entry, every
// MemPatches offset in a platform section, every Address whose first
// "read" or "offset" stands in a platform section and every key, in file
// order.
class GamedataFile {
public:
	// The text is read the way SourceMod's SMC parser reads it: a leading
	// UTF-8 byte order mark is skipped, "//", ";" and "/* */" are comments,
	// and in quoted strings \n, \t, \r, \\ and \" are escapes while any
	// other backslash stays. Throws GamedataError on a syntax error, with the
	// line.
	static GamedataFile parse(std::string text);

	const std::string &text() const { return text_; }
	const std::vector<OffsetEntry> &entries() const { return entries_; }

	// The sections of "Games", in file order.
	const std::vector<GameSection> &game_sections() const { return game_sections_; }

	// Every key of every "Signatures" entry, in file order.
	const std::vector<SignatureKey> &signature_keys() const { return signature_keys_; }

	// The text with the values of the given entries, which must be entries
	// of this file, replaced by the new values, each written the way its old
	// value was (see format_like); comments and layout stay. Throws
	// GamedataError for an entry of another file and for a key of every
	// platform, which a value computed for one platform must not replace.
	std::string with_values(const std::vector<NewValue> &new_values) const;

	// The text with a key of an entry of "Offsets" or "Signatures" set to a
	// value: "windows" of the signature "CTFPlayer::Regenerate" in "tf", for
	// instance. An existing value is replaced where it stands; a new key is
	// added as the entry's last line, indented and spaced like the entry's
	// other keys. The value is written as given, between double quotes.
	// game_section is an index into game_sections. Throws GamedataError
	// when that section has no such entry.
	std::string with_key(KeyedSection section, std::size_t game_section, const std::string &name,
	                     const std::string &key, const std::string &value) const;

private:
	// Where a value stands in the text: its characters, quotes excluded.
	struct ValueSpan {
		std::size_t begin;
		std::size_t end;
	};

	// An entry of a keyed section: where its keys and its closing brace stand.
	struct KeyAt {
		std::string key;
		std::size_t key_begin; // of the key's characters, quotes excluded
		ValueSpan value;
	};
	struct EntryBlock {
		KeyedSection section;
		std::size_t game_section;
		std::string name;
		std::vector<KeyAt> keys;
		std::size_t close = 0; // of its "}"
	};

	GamedataFile(std::string text, std::vector<OffsetEntry> entries, std::vector<ValueSpan> spans,
	             std::vector<SignatureKey> signature_keys, std::vector<EntryBlock> blocks,
	             std::vector<GameSection> game_sections)
	    : text_(std::move(text)), entries_(std::move(entries)), spans_(std::move(spans)),
	      signature_keys_(std::move(signature_keys)), blocks_(std::move(blocks)),
	      game_sections_(std::move(game_sections)) {}

	std::string text_;
	std::vector<OffsetEntry> entries_;
	std::vector<ValueSpan> spans_; // of each entry, by its index
	std::vector<SignatureKey> signature_keys_;
	std::vector<EntryBlock> blocks_;
	std::vector<GameSection> game_sections_;
};

// A gamedata file that contains only these values, headed by the comment
// lines given (without "// "). An Address is written whole, with its
// signature and all its reads, since SourceMod replaces an Address of an
// override as a whole and drops one without a signature. A key of every
// platform is written without a platform section, as it stands in its file.
std::string render_override(const std::vector<std::string> &header_lines, const std::vector<NewValue> &values);

// The value in the form the old one had: "4Ah" (the case of the digits and
// of the "h" kept), "0x4a" (likewise for the "0x"), or decimal. A negative
// value gets a sign before its magnitude ("-4Ah", "-0x4a", "-74"), as
// SourceMod's strtol reads it. (SourceScramble reads "-4Ah" and "-74" but
// not "-0x4a"; the position of a patch is never negative.)
std::string format_like(const std::string &old_value, long value);

// Parses a value of a gamedata file the way its reader does: SourceMod's
// strtol with base 0 for Offsets and Addresses ("72", "0x48", "-0x48",
// "010" is 8), and likewise for Keys, which SourceMod hands to plugins as
// text, SourceScramble's for MemPatches ("48h" and "0x48" hex,
// anything else decimal, "010" is 10). Throws GamedataError when it is not a
// whole number.
long parse_offset_value(Section section, const std::string &text);

// Parses SourceScramble's byte strings ("\x74\x64", "74 64"); a 0x2A byte
// ('*') in "verify" matches any byte.
std::vector<std::uint8_t> parse_patch_bytes(const std::string &text);

} // namespace gamedata_recipes
