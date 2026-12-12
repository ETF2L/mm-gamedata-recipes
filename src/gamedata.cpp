// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/gamedata.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <optional>
#include <utility>

namespace gamedata_recipes {

namespace {

struct Token {
	enum class Kind { OpenBrace, CloseBrace, String, End } kind;
	std::string text;
	std::size_t begin = 0; // the string's characters, quotes excluded
	std::size_t end = 0;
	unsigned line = 0;
};

// UTF-8's byte order mark, which SourceMod's SMC parser skips at the start
// of a file.
constexpr std::string_view kByteOrderMark = "\xEF\xBB\xBF";

std::size_t byte_order_mark_size(std::string_view text) {
	return text.compare(0, kByteOrderMark.size(), kByteOrderMark) == 0 ? kByteOrderMark.size() : 0;
}

// Positions are offsets into the whole text, the byte order mark included.
class Tokenizer {
public:
	explicit Tokenizer(std::string_view text) : text_(text), position_(byte_order_mark_size(text)) {}

	Token next() {
		skip_blanks_and_comments();
		if (position_ >= text_.size()) {
			return {Token::Kind::End, {}, position_, position_, line_};
		}
		const char c = text_[position_];
		if (c == '{' || c == '}') {
			++position_;
			return {c == '{' ? Token::Kind::OpenBrace : Token::Kind::CloseBrace, {}, position_ - 1, position_, line_};
		}
		return c == '"' ? quoted_string() : bare_string();
	}

	[[noreturn]] void fail(const std::string &message, unsigned line) const {
		throw GamedataError("line " + std::to_string(line) + ": " + message);
	}

private:
	std::string_view text_;
	std::size_t position_;
	unsigned line_ = 1;

	// SMC's whitespace.
	static bool is_blank(char c) {
		return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
	}

	bool at(std::string_view what) const { return text_.compare(position_, what.size(), what) == 0; }

	// Where a bare string ends: SMC ends it at whitespace, a brace, a quote,
	// or the start of a comment.
	bool at_bare_string_end() const {
		const char c = text_[position_];
		return is_blank(c) || c == '{' || c == '}' || c == '"' || c == ';' || at("//") || at("/*");
	}

	// Comments are SMC's: "//" and ";" to the end of the line, "/*" to "*/"
	// or the end of the file. A "/" that starts neither is skipped, as SMC
	// starts no string with it.
	void skip_blanks_and_comments() {
		while (position_ < text_.size()) {
			const char c = text_[position_];
			if (c == '\n') {
				++line_;
				++position_;
			} else if (is_blank(c)) {
				++position_;
			} else if (c == ';' || at("//")) {
				position_ = std::min(text_.find('\n', position_), text_.size());
			} else if (at("/*")) {
				const std::size_t close = std::min(text_.find("*/", position_ + 2), text_.size());
				line_ += static_cast<unsigned>(std::count(text_.begin() + position_, text_.begin() + close, '\n'));
				position_ = std::min(close + 2, text_.size());
			} else if (c == '/') {
				++position_;
			} else {
				return;
			}
		}
	}

	// As SMC reads it: a quote ends the string unless a backslash stands
	// right before it, and so does the end of the line (the newline is not
	// part of it). Escapes are resolved as SMC's FixupString does.
	Token quoted_string() {
		const std::size_t begin = ++position_;
		while (position_ < text_.size() && text_[position_] != '\n' &&
		       !(text_[position_] == '"' && text_[position_ - 1] != '\\')) {
			++position_;
		}
		if (position_ >= text_.size()) {
			fail("unterminated string", line_);
		}
		const std::size_t end = position_;
		if (text_[position_] == '"') {
			++position_;
		}
		return {Token::Kind::String, resolve_escapes(text_.substr(begin, end - begin)), begin, end, line_};
	}

	// "\n", "\t" and "\r" become the control character, "\\" and "\""
	// the character after the backslash; any other backslash stays as it is.
	static std::string resolve_escapes(std::string_view raw) {
		std::string value;
		for (std::size_t i = 0; i < raw.size(); ++i) {
			if (raw[i] != '\\' || i + 1 == raw.size()) {
				value += raw[i];
				continue;
			}
			const char escaped = raw[i + 1];
			if (escaped == 'n' || escaped == 't' || escaped == 'r' || escaped == '\\' || escaped == '"') {
				value += escaped == 'n' ? '\n' : escaped == 't' ? '\t' : escaped == 'r' ? '\r' : escaped;
				++i;
				continue;
			}
			value += raw[i];
		}
		return value;
	}

	// Escapes are not resolved outside quotes, as in SMC.
	Token bare_string() {
		const std::size_t begin = position_;
		while (position_ < text_.size() && !at_bare_string_end()) {
			++position_;
		}
		return {Token::Kind::String, std::string(text_.substr(begin, position_ - begin)), begin, position_, line_};
	}
};

std::string quoted(const std::string &text) {
	std::string result = "\"";
	for (const char c : text) {
		if (c == '"' || c == '\\') {
			result += '\\';
		}
		result += c;
	}
	return result + '"';
}

struct ValueAt {
	std::string text;
	std::size_t begin = 0;
	std::size_t end = 0;
};

// The keys of a MemPatches entry, from the entry itself or from one platform
// section of it (SourceScramble reads both, the platform's last).
struct PatchKeys {
	std::string signature;
	std::optional<ValueAt> offset;
	std::string verify;
	std::string patch;
};

struct PatchEntry {
	std::string game;
	std::string name;
	PatchKeys shared;
	std::vector<std::pair<std::string, PatchKeys>> platforms; // in file order
};

// A key of an Address as SourceMod reads it: from the Address itself (an
// empty platform) or from one platform section of it.
struct AddressItem {
	std::string platform;
	std::string key; // "signature", "read" or "offset"
	ValueAt value;
};

struct AddressEntry {
	std::string game;
	std::string name;
	std::vector<AddressItem> items; // in file order
};

bool is_address_key(const std::string &key) {
	return key == "signature" || key == "read" || key == "offset";
}

void set_patch_key(PatchKeys &keys, const std::string &key, const Token &value) {
	if (key == "signature") {
		keys.signature = value.text;
	} else if (key == "offset") {
		keys.offset = ValueAt{value.text, value.begin, value.end};
	} else if (key == "verify") {
		keys.verify = value.text;
	} else if (key == "patch") {
		keys.patch = value.text;
	}
}

// An entry with where its value stands in the text.
struct LocatedEntry {
	OffsetEntry entry;
	std::size_t value_begin;
	std::size_t value_end;
};

// Collects the entries of a GamedataFile while the tokenizer walks the file.
class OffsetCollector {
public:
	// Every section of an Address starts a new one: two sections of one name,
	// in two "#default" game sections for instance, are separate Addresses.
	void section_opened(const std::vector<std::string> &path) {
		if (path.size() == 4 && path[0] == "Games" && path[2] == "Addresses") {
			addresses_.push_back({path[1], path[3], {}});
			order_.push_back({Section::Addresses, addresses_.size() - 1});
		}
	}

	void key_value(const std::vector<std::string> &path, const Token &key, const Token &value) {
		if (path.size() == 3 && path[0] == "Games" && path[2] == "Keys") {
			add_single_value(Section::Keys, {path[1], key.text, {}, value.text, KeyFields{}}, value);
			return;
		}
		if (path.size() < 4 || path[0] != "Games") {
			return;
		}
		const std::string &game = path[1];
		const std::string &section = path[2];
		const std::string &name = path[3];
		if (path.size() == 4 && section == "Offsets") {
			add_single_value(Section::Offsets, {game, name, key.text, value.text, OffsetFields{}}, value);
		} else if (path.size() == 4 && section == "Keys") {
			add_single_value(Section::Keys, {game, name, key.text, value.text, KeyFields{}}, value);
		} else if (path.size() == 4 && section == "Signatures") {
			signatures_.push_back({game, name, key.text, value.text, 0, value.begin});
		} else if (path.size() == 4 && section == "MemPatches") {
			set_patch_key(patch_entry(game, name).shared, key.text, value);
		} else if (path.size() == 5 && section == "MemPatches") {
			set_patch_key(patch_platform(patch_entry(game, name), path[4]), key.text, value);
		} else if ((path.size() == 4 || path.size() == 5) && section == "Addresses" && is_address_key(key.text)) {
			const std::string platform = path.size() == 5 ? path[4] : std::string();
			addresses_.back().items.push_back({platform, key.text, {value.text, value.begin, value.end}});
		}
	}

	std::vector<LocatedEntry> entries() const {
		std::vector<LocatedEntry> result;
		for (const auto &[section, index] : order_) {
			if (section == Section::Offsets || section == Section::Keys) {
				result.push_back(single_values_[index]);
				continue;
			}
			if (section == Section::Addresses) {
				append_address_entries(addresses_[index], result);
				continue;
			}
			const PatchEntry &patch = patches_[index];
			for (const auto &[platform, keys] : patch.platforms) {
				if (!keys.offset) {
					continue;
				}
				const std::string signature = keys.signature.empty() ? patch.shared.signature : keys.signature;
				PatchFields fields{keys.verify.empty() ? patch.shared.verify : keys.verify,
				                   keys.patch.empty() ? patch.shared.patch : keys.patch, signature};
				result.push_back({{patch.game, patch.name, platform, keys.offset->text, std::move(fields)},
				                  keys.offset->begin,
				                  keys.offset->end});
			}
		}
		return result;
	}

	const std::vector<SignatureKey> &signature_keys() const { return signatures_; }

private:
	std::vector<LocatedEntry> single_values_; // of Offsets and Keys, whose entry is its value
	std::vector<PatchEntry> patches_;
	std::vector<AddressEntry> addresses_;
	std::vector<SignatureKey> signatures_;
	std::vector<std::pair<Section, std::size_t>> order_; // (section, index in its list)

	void add_single_value(Section section, OffsetEntry entry, const Token &value) {
		single_values_.push_back({std::move(entry), value.begin, value.end});
		order_.push_back({section, single_values_.size() - 1});
	}

	// One entry per platform section of the Address, when the platform's
	// first "read" or "offset" stands in it: what SourceMod sees on that
	// platform is the Address's own keys and the section's, in file order.
	void append_address_entries(const AddressEntry &address, std::vector<LocatedEntry> &result) const {
		std::vector<std::string> platforms;
		for (const auto &item : address.items) {
			if (!item.platform.empty() &&
			    std::find(platforms.begin(), platforms.end(), item.platform) == platforms.end()) {
				platforms.push_back(item.platform);
			}
		}
		for (const auto &platform : platforms) {
			std::string signature;
			std::vector<const AddressItem *> reads;
			for (const auto &item : address.items) {
				if (!item.platform.empty() && item.platform != platform) {
					continue;
				}
				if (item.key == "signature") {
					signature = item.value.text;
				} else {
					reads.push_back(&item);
				}
			}
			if (reads.empty() || reads.front()->platform.empty()) {
				continue;
			}
			std::vector<AddressRead> written;
			for (const AddressItem *read : reads) {
				written.push_back({read->key, read->value.text});
			}
			const ValueAt &first = reads.front()->value;
			AddressFields fields{signature, std::move(written)};
			result.push_back({{address.game, address.name, platform, first.text, std::move(fields)}, first.begin, first.end});
		}
	}

	PatchEntry &patch_entry(const std::string &game, const std::string &name) {
		for (auto &patch : patches_) {
			if (patch.game == game && patch.name == name) {
				return patch;
			}
		}
		patches_.push_back({game, name, {}, {}});
		order_.push_back({Section::MemPatches, patches_.size() - 1});
		return patches_.back();
	}

	static PatchKeys &patch_platform(PatchEntry &patch, const std::string &platform) {
		for (auto &[name, keys] : patch.platforms) {
			if (name == platform) {
				return keys;
			}
		}
		patch.platforms.push_back({platform, {}});
		return patch.platforms.back().second;
	}
};

} // namespace

std::string format_like(const std::string &old_value, long value) {
	const std::string_view old = std::string_view(old_value).substr(old_value.rfind('-', 0) == 0 ? 1 : 0);
	const bool is_ida_hex = !old.empty() && (old.back() == 'h' || old.back() == 'H');
	const bool is_c_hex = old.rfind("0x", 0) == 0 || old.rfind("0X", 0) == 0;
	if (!is_ida_hex && !is_c_hex) {
		return std::to_string(value);
	}
	const std::string_view old_digits = is_ida_hex ? old.substr(0, old.size() - 1) : old.substr(2);
	const bool is_upper = old_digits.find_first_of("ABCDEF") != std::string_view::npos;
	const unsigned long magnitude =
	    value < 0 ? 0UL - static_cast<unsigned long>(value) : static_cast<unsigned long>(value);
	char digits[32];
	std::snprintf(digits, sizeof(digits), is_upper ? "%lX" : "%lx", magnitude);
	const std::string sign = value < 0 ? "-" : "";
	if (is_ida_hex) {
		return sign + digits + old.back();
	}
	return sign + std::string(old.substr(0, 2)) + digits;
}

const char *section_key(Section section) {
	switch (section) {
	case Section::Offsets:
		return "Offsets";
	case Section::MemPatches:
		return "MemPatches";
	case Section::Addresses:
		return "Addresses";
	case Section::Keys:
		return "Keys";
	}
	return "";
}

GamedataFile GamedataFile::parse(std::string text) {
	Tokenizer tokenizer(text);
	OffsetCollector collector;
	std::vector<std::string> path;
	std::vector<unsigned> opened_on_line; // of each section of the path
	std::vector<EntryBlock> blocks;
	std::vector<GameSection> game_sections;
	// Where each game section starts in the text, and of each signature key
	// the section it stands in: entries are told their section afterwards.
	std::vector<std::size_t> section_starts;
	std::vector<std::size_t> signature_sections;
	// Whether the section at path is an entry of a keyed section, the last
	// of blocks.
	const auto in_entry_block = [&] {
		return path.size() == 4 && path[0] == "Games" && (path[2] == "Offsets" || path[2] == "Signatures");
	};

	for (Token token = tokenizer.next(); token.kind != Token::Kind::End; token = tokenizer.next()) {
		if (token.kind == Token::Kind::CloseBrace) {
			if (path.empty()) {
				tokenizer.fail("'}' without an open section", token.line);
			}
			if (in_entry_block()) {
				blocks.back().close = token.begin;
			}
			if (path.size() == 3 && path[0] == "Games" && path[2] == "#supported") {
				game_sections.back().supported.back().end = token.begin;
			}
			path.pop_back();
			opened_on_line.pop_back();
			continue;
		}
		if (token.kind == Token::Kind::OpenBrace) {
			tokenizer.fail("'{' without a section name", token.line);
		}
		const Token after = tokenizer.next();
		if (after.kind == Token::Kind::OpenBrace) {
			path.push_back(token.text);
			opened_on_line.push_back(token.line);
			collector.section_opened(path);
			if (path.size() == 2 && path[0] == "Games") {
				game_sections.push_back({path[1], {}});
				section_starts.push_back(after.begin);
			}
			if (path.size() == 3 && path[0] == "Games" && path[2] == "#supported") {
				game_sections.back().supported.push_back({});
			}
			if (in_entry_block()) {
				blocks.push_back({path[2] == "Offsets" ? KeyedSection::Offsets : KeyedSection::Signatures,
				                  game_sections.size() - 1, path[3], {}, 0});
			}
			continue;
		}
		if (after.kind != Token::Kind::String) {
			tokenizer.fail("key \"" + token.text + "\" without a value or section", token.line);
		}
		collector.key_value(path, token, after);
		if (path.size() == 3 && path[0] == "Games" && path[2] == "#supported") {
			game_sections.back().supported.back().keys.push_back({token.text, after.text});
		}
		if (path.size() == 4 && path[0] == "Games" && path[2] == "Signatures") {
			signature_sections.push_back(game_sections.size() - 1);
		}
		if (in_entry_block()) {
			blocks.back().keys.push_back({token.text, token.begin, {after.begin, after.end}});
		}
	}
	if (!path.empty()) {
		tokenizer.fail("section \"" + path.back() + "\" is not closed", opened_on_line.back());
	}
	std::vector<OffsetEntry> entries;
	std::vector<ValueSpan> spans;
	for (auto &located : collector.entries()) {
		// The last section that starts before the entry's value holds it.
		const auto after = std::upper_bound(section_starts.begin(), section_starts.end(), located.value_begin);
		located.entry.game_section = static_cast<std::size_t>(after - section_starts.begin()) - 1;
		located.entry.at = located.value_begin;
		entries.push_back(std::move(located.entry));
		spans.push_back({located.value_begin, located.value_end});
	}
	std::vector<SignatureKey> signature_keys = collector.signature_keys();
	for (std::size_t i = 0; i < signature_keys.size() && i < signature_sections.size(); ++i) {
		signature_keys[i].game_section = signature_sections[i];
	}
	return GamedataFile(std::move(text), std::move(entries), std::move(spans), std::move(signature_keys),
	                    std::move(blocks), std::move(game_sections));
}

std::string GamedataFile::with_key(KeyedSection section, std::size_t game_section, const std::string &name,
                                   const std::string &key, const std::string &value) const {
	const auto block = std::find_if(blocks_.begin(), blocks_.end(), [&](const EntryBlock &candidate) {
		return candidate.section == section && candidate.game_section == game_section && candidate.name == name;
	});
	if (block == blocks_.end()) {
		const std::string game = game_section < game_sections_.size() ? game_sections_[game_section].name : "?";
		throw GamedataError("\"" + game + "\" has no " + (section == KeyedSection::Offsets ? "offset" : "signature") +
		                    " \"" + name + "\" to set \"" + key + "\" of");
	}
	std::string result = text_;
	for (const KeyAt &existing : block->keys) {
		if (existing.key == key) {
			return result.replace(existing.value.begin, existing.value.end - existing.value.begin, value);
		}
	}
	const auto line_start = [&](std::size_t position) {
		const std::size_t line_break = text_.rfind('\n', position);
		return line_break == std::string::npos ? std::size_t{0} : line_break + 1;
	};
	const auto blanks_from = [&](std::size_t position) {
		const std::size_t end = text_.find_first_not_of(" \t", position);
		return text_.substr(position, (end == std::string::npos ? text_.size() : end) - position);
	};
	// Like the entry's last key: its indentation and the blanks between its
	// key and its value. An entry without keys is indented one tab past its
	// closing brace.
	const std::size_t close_line = line_start(block->close);
	std::string indentation = blanks_from(close_line) + "\t";
	std::string separator = "\t";
	if (!block->keys.empty()) {
		const KeyAt &last = block->keys.back();
		indentation = blanks_from(line_start(last.key_begin));
		// The blanks stand between the closing quote of the key and the
		// opening quote of the value, when both are quoted.
		const std::size_t after_key = last.key_begin + last.key.size() + 1;
		if (after_key < last.value.begin && blanks_from(after_key).size() + after_key + 1 == last.value.begin) {
			separator = blanks_from(after_key);
		}
	}
	// A brace that closes the entry on a line of its own keeps that line;
	// one that follows the last key on its line gets a line of its own.
	const bool brace_starts_line = close_line + blanks_from(close_line).size() == block->close;
	const std::string line = indentation + "\"" + key + "\"" + separator + "\"" + value + "\"\n";
	if (brace_starts_line) {
		return result.insert(close_line, line);
	}
	return result.insert(block->close, "\n" + line + blanks_from(close_line));
}

std::string GamedataFile::with_values(const std::vector<NewValue> &new_values) const {
	std::vector<std::pair<ValueSpan, std::string>> replacements;
	for (const auto &new_value : new_values) {
		const OffsetEntry *entry = new_value.entry;
		// std::less orders pointers into different arrays as well.
		const std::less<const OffsetEntry *> before;
		if (before(entry, entries_.data()) || !before(entry, entries_.data() + entries_.size())) {
			throw GamedataError("a new value is for an entry of another gamedata file");
		}
		if (entry->is_for_every_platform()) {
			throw GamedataError("the key " + entry->name + " holds the value of every platform, so it is not written");
		}
		const auto index = static_cast<std::size_t>(entry - entries_.data());
		replacements.push_back({spans_[index], format_like(entry->value, new_value.value)});
	}
	// From the end of the text backwards, so that the spans before stay valid.
	std::sort(replacements.begin(), replacements.end(),
	          [](const auto &a, const auto &b) { return a.first.begin > b.first.begin; });
	std::string result = text_;
	for (const auto &[span, value] : replacements) {
		result.replace(span.begin, span.end - span.begin, value);
	}
	return result;
}

namespace {

// The lines of one value inside its section, at the depth of a section's
// entries.
std::string render_override_entry(const NewValue &new_value) {
	const OffsetEntry &entry = *new_value.entry;
	const std::string number = quoted(std::to_string(new_value.value));
	const std::string open = "\t\t\t" + quoted(entry.name) + "\n\t\t\t{\n";
	const std::string close = "\t\t\t}\n";
	if (entry.is_for_every_platform()) {
		return "\t\t\t" + quoted(entry.name) + "\t" + number + "\n";
	}
	if (std::holds_alternative<OffsetFields>(entry.fields) || std::holds_alternative<KeyFields>(entry.fields)) {
		return open + "\t\t\t\t" + quoted(entry.platform) + "\t" + number + "\n" + close;
	}
	std::string keys;
	if (const auto *address = std::get_if<AddressFields>(&entry.fields)) {
		keys = "\t\t\t\t\t\"signature\"\t" + quoted(address->signature) + "\n";
		for (std::size_t i = 0; i < address->reads.size(); ++i) {
			const AddressRead &read = address->reads[i];
			keys += "\t\t\t\t\t" + quoted(read.key) + "\t" + (i == 0 ? number : quoted(read.value)) + "\n";
		}
	} else {
		keys = "\t\t\t\t\t\"offset\"\t" + number + "\n";
	}
	return open + "\t\t\t\t" + quoted(entry.platform) + "\n\t\t\t\t{\n" + keys + "\t\t\t\t}\n" + close;
}

} // namespace

std::string render_override(const std::vector<std::string> &header_lines, const std::vector<NewValue> &values) {
	std::string text;
	for (const auto &line : header_lines) {
		text += "// " + line + "\n";
	}
	text += "\"Games\"\n{\n";

	std::vector<std::string> games;
	for (const auto &value : values) {
		if (std::find(games.begin(), games.end(), value.entry->game) == games.end()) {
			games.push_back(value.entry->game);
		}
	}
	for (const auto &game : games) {
		text += "\t" + quoted(game) + "\n\t{\n";
		for (const Section section : {Section::Offsets, Section::MemPatches, Section::Addresses, Section::Keys}) {
			std::string entries;
			for (const auto &value : values) {
				if (value.entry->game == game && value.entry->section() == section) {
					entries += render_override_entry(value);
				}
			}
			if (!entries.empty()) {
				text += "\t\t" + quoted(section_key(section)) + "\n\t\t{\n" + entries + "\t\t}\n";
			}
		}
		text += "\t}\n";
	}
	return text + "}\n";
}

long parse_offset_value(Section section, const std::string &text) {
	const bool is_ida_hex =
	    section == Section::MemPatches && !text.empty() && (text.back() == 'h' || text.back() == 'H');
	const std::string digits = is_ida_hex ? text.substr(0, text.size() - 1) : text;
	const bool is_c_hex = digits.rfind("0x", 0) == 0 || digits.rfind("0X", 0) == 0;
	const int base = section != Section::MemPatches ? 0 : is_ida_hex || is_c_hex ? 16 : 10;
	errno = 0;
	char *end = nullptr;
	const long value = std::strtol(digits.c_str(), &end, base);
	if (digits.empty() || *end != '\0' || errno == ERANGE) {
		throw GamedataError("\"" + text + "\" is not a whole number");
	}
	return value;
}

std::vector<std::uint8_t> parse_patch_bytes(const std::string &text) {
	std::vector<std::uint8_t> bytes;
	std::size_t position = 0;
	while (position < text.size()) {
		position = text.find_first_not_of("\\x ", position);
		if (position == std::string::npos) {
			break;
		}
		const std::size_t end = std::min(text.find_first_of("\\x ", position), text.size());
		const std::string digits = text.substr(position, end - position);
		char *digits_end = nullptr;
		const unsigned long byte = std::strtoul(digits.c_str(), &digits_end, 16);
		if (*digits_end != '\0' || byte > 0xff) {
			throw GamedataError("\"" + text + "\" is not a byte string");
		}
		bytes.push_back(static_cast<std::uint8_t>(byte));
		position = end;
	}
	return bytes;
}

} // namespace gamedata_recipes
