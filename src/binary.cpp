// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/binary.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>

namespace gamedata_recipes {

namespace {

// The longest text string_at reads; longer data is no text a function
// refers to by its start.
constexpr std::size_t kMaxStringLength = 4096;

bool is_text_byte(std::uint8_t byte) {
	return (byte >= 0x20 && byte < 0x7f) || byte == '\n' || byte == '\t' || byte == '\r';
}

// Linux keeps text in a read-only segment, Windows in .rdata and, for text
// that is written to, in .data.
bool may_hold_text(const MappedRange &range, bool is_windows) {
	return !range.executable && (!range.writable || is_windows);
}

} // namespace

Binary Binary::read_file(const std::filesystem::path &path) {
	char magic[4] = {};
	std::ifstream in(path, std::ios::binary);
	if (!in.read(magic, sizeof(magic))) {
		throw BinaryError("cannot read " + path.string());
	}
	in.close();
	try {
		if (magic[0] == 0x7f && magic[1] == 'E' && magic[2] == 'L' && magic[3] == 'F') {
			return Binary(ElfImage::read_file(path));
		}
		if (magic[0] == 'M' && magic[1] == 'Z') {
			return Binary(PeImage::read_file(path));
		}
	} catch (const ElfError &error) {
		throw BinaryError(error.what());
	} catch (const PeError &error) {
		throw BinaryError(error.what());
	}
	throw BinaryError(path.string() + " is neither an ELF nor a PE file");
}

Binary::Binary(ElfImage image) : elf_(std::make_unique<const ElfImage>(std::move(image))) {
	is_64bit_ = elf_->is_64bit();
	for (const auto &range : elf_->loaded_ranges()) {
		if (range.size != 0) {
			ranges_.push_back(
			    {range.address, range.size, elf_->data_at(range.address, range.size), range.executable, range.writable});
		}
	}
	std::sort(ranges_.begin(), ranges_.end(),
	          [](const MappedRange &a, const MappedRange &b) { return a.address < b.address; });
}

Binary::Binary(PeImage image) : pe_(std::make_unique<const PeImage>(std::move(image))) {
	is_64bit_ = pe_->is_64bit();
	for (const auto &section : pe_->sections()) {
		if (section.file_size != 0) {
			ranges_.push_back({section.address, section.file_size, pe_->data_at(section.address, section.file_size),
			                   section.executable, section.writable});
		}
	}
	std::sort(ranges_.begin(), ranges_.end(),
	          [](const MappedRange &a, const MappedRange &b) { return a.address < b.address; });
}

const MappedRange *Binary::range_at(std::uint64_t address) const {
	auto after = std::upper_bound(ranges_.begin(), ranges_.end(), address,
	                              [](std::uint64_t at, const MappedRange &range) { return at < range.address; });
	if (after == ranges_.begin()) {
		return nullptr;
	}
	const MappedRange &range = *std::prev(after);
	return range.contains(address) ? &range : nullptr;
}

const std::uint8_t *Binary::data_at(std::uint64_t address, std::uint64_t size) const {
	const MappedRange *range = range_at(address);
	if (range == nullptr || size > range->size - (address - range->address)) {
		return nullptr;
	}
	return range->data + (address - range->address);
}

bool Binary::is_executable(std::uint64_t address) const {
	const MappedRange *range = range_at(address);
	return range != nullptr && range->executable;
}

std::optional<std::uint64_t> Binary::read_number(std::uint64_t address, unsigned size) const {
	const std::uint8_t *data = size <= 8 ? data_at(address, size) : nullptr;
	if (data == nullptr) {
		return std::nullopt;
	}
	std::uint64_t value = 0;
	for (unsigned i = 0; i < size; ++i) {
		value |= std::uint64_t{data[i]} << (8 * i);
	}
	return value;
}

std::optional<std::uint64_t> Binary::pointer_at(std::uint64_t address) const {
	if (elf_) {
		if (const RelocationTarget *target = elf_->relocation_at(address)) {
			return target->address;
		}
	}
	return read_number(address, pointer_size());
}

std::string Binary::imported_symbol_at(std::uint64_t address) const {
	if (!elf_) {
		return {};
	}
	const RelocationTarget *target = elf_->relocation_at(address);
	return target != nullptr ? target->undefined_symbol : std::string();
}

bool Binary::is_relocated(std::uint64_t address) const {
	return elf_ ? elf_->relocation_at(address) != nullptr : pe_->is_relocated(address);
}

std::vector<Symbol> Binary::symbols_named(const std::string &name) const {
	std::vector<Symbol> found;
	if (!elf_) {
		return found;
	}
	const auto [first, last] = elf_->symbols().equal_range(name);
	for (auto symbol = first; symbol != last; ++symbol) {
		found.push_back(symbol->second);
	}
	std::stable_sort(found.begin(), found.end(),
	                 [](const Symbol &a, const Symbol &b) { return a.address < b.address; });
	found.erase(std::unique(found.begin(), found.end(),
	                        [](const Symbol &a, const Symbol &b) { return a.address == b.address; }),
	            found.end());
	return found;
}

const BranchRelocation *Binary::branch_relocation_at(std::uint64_t field_address) const {
	return elf_ ? elf_->branch_target_at(field_address) : nullptr;
}

std::vector<std::string> Binary::names_at(std::uint64_t address) const {
	auto names = elf_ ? elf_->names_at(address) : pe_->names_at(address);
	std::sort(names.begin(), names.end());
	return names;
}

std::optional<std::string> Binary::string_at(std::uint64_t address, std::size_t min_length) const {
	const MappedRange *range = range_at(address);
	if (range == nullptr || !may_hold_text(*range, is_windows())) {
		return std::nullopt;
	}
	const std::uint8_t *start = range->data + (address - range->address);
	const std::size_t room = static_cast<std::size_t>(range->size - (address - range->address));
	std::size_t length = 0;
	while (length < room && length < kMaxStringLength && is_text_byte(start[length])) {
		++length;
	}
	if (length < min_length || length == room || start[length] != 0) {
		return std::nullopt;
	}
	return std::string(reinterpret_cast<const char *>(start), length);
}

void Binary::for_each_text(std::size_t min_length,
                           const std::function<bool(std::uint64_t address, const std::string &text)> &visit) const {
	for (const MappedRange &range : ranges_) {
		if (!may_hold_text(range, is_windows())) {
			continue;
		}
		// A run of text bytes that a zero byte ends holds one text: string_at
		// reads at most kMaxStringLength of them, so a longer run holds the
		// last kMaxStringLength only. A run without its zero byte holds none.
		for (std::uint64_t start = 0; start < range.size;) {
			std::uint64_t end = start;
			while (end < range.size && is_text_byte(range.data[end])) {
				++end;
			}
			const std::uint64_t length = end - start;
			const bool is_ended = end < range.size && range.data[end] == 0;
			const std::uint64_t text_start = length > kMaxStringLength ? end - kMaxStringLength : start;
			const std::uint64_t text_length = end - text_start;
			if (is_ended && text_length >= min_length && text_length > 0 &&
			    !visit(range.address + text_start,
			           std::string(reinterpret_cast<const char *>(range.data + text_start), text_length))) {
				return;
			}
			start = end + 1;
		}
	}
}

std::string quoted_text(const std::string &text, std::size_t max_length) {
	std::string result = "\"";
	for (std::size_t i = 0; i < text.size(); ++i) {
		if (i == max_length) {
			return result + "...\"";
		}
		const char c = text[i];
		if (c == '\n') {
			result += "\\n";
		} else if (c == '\t') {
			result += "\\t";
		} else if (c == '\r') {
			result += "\\r";
		} else if (c == '"' || c == '\\') {
			result += '\\';
			result += c;
		} else {
			result += c;
		}
	}
	return result + '"';
}

} // namespace gamedata_recipes
