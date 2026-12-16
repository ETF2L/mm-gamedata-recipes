// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/classes.hpp"

#include <cxxabi.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <optional>

namespace gamedata_recipes {

namespace {

// The most slots a vtable is read for.
constexpr std::size_t kMaxSlots = 4096;

bool starts_with(const std::string &text, const char *prefix) {
	return text.rfind(prefix, 0) == 0;
}

class LinuxReader {
public:
	LinuxReader(const Binary &binary, std::vector<Vtable> &vtables, std::map<std::string, std::string> &primary_bases,
	            std::multimap<std::string, std::string> &bases)
	    : binary_(binary), pointer_size_(binary.pointer_size()), vtables_(vtables), primary_bases_(primary_bases),
	      bases_(bases) {}

	void read() {
		for (const auto &[name, symbol] : binary_.elf()->symbols()) {
			if (starts_with(name, "_ZTV")) {
				read_vtable(name, symbol);
			} else if (starts_with(name, "_ZTI")) {
				read_typeinfo(name, symbol);
			}
		}
	}

private:
	const Binary &binary_;
	unsigned pointer_size_;
	std::vector<Vtable> &vtables_;
	std::map<std::string, std::string> &primary_bases_;
	std::multimap<std::string, std::string> &bases_;

	// What the pointer at the place points to: an address in the binary or,
	// by name, an imported symbol.
	struct Pointee {
		std::uint64_t address = 0;
		std::string imported;
		bool is_pointer = false; // a relocation fills the place
	};

	Pointee pointee_at(std::uint64_t place) const {
		Pointee pointee;
		pointee.is_pointer = binary_.is_relocated(place);
		if (!pointee.is_pointer) {
			return pointee;
		}
		pointee.imported = binary_.imported_symbol_at(place);
		if (pointee.imported.empty()) {
			pointee.address = binary_.pointer_at(place).value_or(0);
		}
		return pointee;
	}

	// A _ZTV symbol holds one table per base subobject, each headed by the
	// offset to the top of the object (0, then negative) and the pointer to
	// the class's typeinfo; the slots follow.
	void read_vtable(const std::string &name, const Symbol &symbol) {
		const std::string class_name = class_of_symbol(name);
		if (class_name.empty() || symbol.size < 2 * pointer_size_) {
			return;
		}
		const std::uint64_t end = symbol.address + symbol.size;
		const Pointee typeinfo = pointee_at(symbol.address + pointer_size_);
		const auto is_header = [&](std::uint64_t at) {
			if (at + 2 * pointer_size_ > end || binary_.is_relocated(at)) {
				return false;
			}
			const Pointee candidate = pointee_at(at + pointer_size_);
			return candidate.is_pointer == typeinfo.is_pointer && candidate.address == typeinfo.address &&
			       candidate.imported == typeinfo.imported;
		};
		for (std::uint64_t at = symbol.address; at < end;) {
			if (!is_header(at)) {
				return;
			}
			const auto offset_to_top = binary_.read_number(at, pointer_size_);
			if (!offset_to_top) {
				return;
			}
			// The offset to the top is the negative of the subobject's offset.
			const std::uint64_t mask = pointer_size_ == 8 ? ~std::uint64_t{0} : 0xffffffffu;
			Vtable vtable{class_name, at + 2 * pointer_size_, (0 - *offset_to_top) & mask, {}};
			at += 2 * pointer_size_;
			for (; at < end && !is_header(at) && vtable.slots.size() < kMaxSlots; at += pointer_size_) {
				const Pointee pointee = pointee_at(at);
				VtableSlot slot;
				if (!pointee.imported.empty()) {
					slot.names.push_back(pointee.imported);
				} else if (pointee.is_pointer) {
					slot.function = pointee.address;
					slot.names = binary_.names_at(pointee.address);
				}
				vtable.slots.push_back(std::move(slot));
			}
			vtables_.push_back(std::move(vtable));
		}
	}

	// The class a pointer to a _ZTI symbol names.
	std::string class_at(std::uint64_t place) const {
		const Pointee pointee = pointee_at(place);
		if (!pointee.imported.empty()) {
			return class_of_symbol(pointee.imported);
		}
		for (const auto &name : binary_.names_at(pointee.address)) {
			if (starts_with(name, "_ZTI")) {
				return class_of_symbol(name);
			}
		}
		return {};
	}

	// Which kind of typeinfo the object at the address is: the name of the
	// __cxxabiv1 class whose vtable its first pointer leads into.
	std::string typeinfo_kind(std::uint64_t address) const {
		const Pointee pointee = pointee_at(address);
		if (!pointee.imported.empty()) {
			return pointee.imported;
		}
		for (const auto &name : binary_.names_at(pointee.address - 2 * pointer_size_)) {
			if (starts_with(name, "_ZTV")) {
				return name;
			}
		}
		return {};
	}

	// A class with one base at offset 0 has an __si_class_type_info: the
	// pointer to the base's typeinfo follows the name. A class with several
	// bases has a __vmi_class_type_info: flags, a count and, per base, the
	// pointer and the base's offset shifted left by 8 over its flags.
	void read_typeinfo(const std::string &name, const Symbol &symbol) {
		const std::string class_name = class_of_symbol(name);
		const std::string kind = typeinfo_kind(symbol.address);
		const std::uint64_t after_name = symbol.address + 2 * pointer_size_;
		if (kind.find("__si_class_type_info") != std::string::npos) {
			primary_bases_[class_name] = class_at(after_name);
			bases_.emplace(class_name, class_at(after_name));
			return;
		}
		if (kind.find("__vmi_class_type_info") == std::string::npos) {
			return;
		}
		const auto count = binary_.read_number(after_name + 4, 4);
		for (std::uint64_t i = 0; count && i < *count && i < 64; ++i) {
			const std::uint64_t entry = after_name + 8 + i * 2 * pointer_size_;
			const auto offset_and_flags = binary_.read_number(entry + pointer_size_, pointer_size_);
			constexpr std::uint64_t kVirtualBase = 1;
			const std::string base = class_at(entry);
			bases_.emplace(class_name, base);
			const bool is_first = offset_and_flags && (*offset_and_flags >> 8) == 0 &&
			                      (*offset_and_flags & kVirtualBase) == 0;
			if (is_first && primary_bases_.count(class_name) == 0) {
				primary_bases_[class_name] = base;
			}
		}
	}
};

class WindowsReader {
public:
	WindowsReader(const Binary &binary, std::vector<Vtable> &vtables)
	    : binary_(binary), pe_(*binary.pe()), pointer_size_(binary.pointer_size()), vtables_(vtables) {}

	void read() {
		find_type_descriptors();
		find_locators();
		// The pointer in front of a vtable points to its locator.
		for (const std::uint64_t site : pe_.relocation_sites()) {
			if (binary_.is_executable(site)) {
				continue;
			}
			const auto pointer = binary_.read_number(site, pointer_size_);
			const auto locator = pointer ? locators_.find(*pointer) : locators_.end();
			if (locator != locators_.end()) {
				read_vtable(site + pointer_size_, locator->second);
			}
		}
	}

private:
	struct Locator {
		std::string class_name;
		std::uint64_t offset;
	};

	const Binary &binary_;
	const PeImage &pe_;
	unsigned pointer_size_;
	std::vector<Vtable> &vtables_;
	std::map<std::uint64_t, std::string> type_descriptors_; // by address: the class
	std::map<std::uint64_t, Locator> locators_;             // by address

	// A type descriptor is the pointer to type_info's vtable, a spare
	// pointer and the decorated name, ".?AV<class>@@" or ".?AU<struct>@@".
	void find_type_descriptors() {
		for (const auto &range : binary_.ranges()) {
			if (range.executable) {
				continue;
			}
			const std::uint8_t *end = range.data + range.size;
			for (const std::uint8_t *at = range.data; at + 4 < end; ++at) {
				at = static_cast<const std::uint8_t *>(std::memchr(at, '.', static_cast<std::size_t>(end - at - 4)));
				if (at == nullptr) {
					break;
				}
				if (at[1] != '?' || at[2] != 'A' || (at[3] != 'V' && at[3] != 'U')) {
					continue;
				}
				const std::uint64_t name_address = range.address + static_cast<std::uint64_t>(at - range.data);
				const auto name = binary_.string_at(name_address);
				if (name && name_address - range.address >= 2 * pointer_size_) {
					type_descriptors_[name_address - 2 * pointer_size_] = class_of_type_descriptor(*name);
				}
			}
		}
	}

	// A complete object locator: a signature (0 on 32-bit, 1 on 64-bit), the
	// offset of the vtable's subobject in the class, a second offset, the
	// type descriptor and the class hierarchy; on 64-bit the two are
	// relative to the image base and the locator's own address follows.
	void find_locators() {
		const bool is_64bit = binary_.is_64bit();
		const std::uint64_t base = pe_.image_base();
		for (const auto &range : binary_.ranges()) {
			if (range.executable || range.writable) {
				continue;
			}
			const std::uint64_t locator_size = is_64bit ? 24 : 20;
			for (std::uint64_t at = range.address; at + locator_size <= range.address + range.size; at += 4) {
				const std::uint64_t signature = *binary_.read_number(at, 4);
				if (signature != (is_64bit ? 1u : 0u)) {
					continue;
				}
				const std::uint64_t descriptor = *binary_.read_number(at + 12, 4) + (is_64bit ? base : 0);
				const auto found = type_descriptors_.find(descriptor);
				if (found == type_descriptors_.end()) {
					continue;
				}
				const bool is_locator = is_64bit ? *binary_.read_number(at + 20, 4) + base == at
				                                 : binary_.is_relocated(at + 12) && binary_.is_relocated(at + 16);
				if (is_locator) {
					locators_[at] = {found->second, *binary_.read_number(at + 4, 4)};
				}
			}
		}
	}

	void read_vtable(std::uint64_t address, const Locator &locator) {
		Vtable vtable{locator.class_name, address, locator.offset, {}};
		for (std::uint64_t at = address; vtable.slots.size() < kMaxSlots; at += pointer_size_) {
			const auto function = binary_.read_number(at, pointer_size_);
			if (!function || !binary_.is_relocated(at) || !binary_.is_executable(*function)) {
				break;
			}
			vtable.slots.push_back({*function, {}});
		}
		if (!vtable.slots.empty()) {
			vtables_.push_back(std::move(vtable));
		}
	}
};

// The bases of classes, from the typeinfo of an ELF image (Itanium ABI): an
// __si_class_type_info names one base at offset 0 after the class's name; an
// __vmi_class_type_info holds flags, a count and, per base, the pointer to
// its typeinfo and its offset shifted left by 8 over its flags.
class BaseReader {
public:
	explicit BaseReader(const ElfImage &image) : image_(image), pointer_size_(image.pointer_size()) {}

	void add_bases(const std::string &typeinfo, const BasePart &of, std::vector<BasePart> &parts) const {
		const auto symbol = image_.symbols().find(typeinfo);
		if (symbol == image_.symbols().end() || of.depth >= kMaxDepth) {
			return;
		}
		const std::uint64_t after_name = symbol->second.address + 2 * pointer_size_;
		const std::string kind = typeinfo_kind(symbol->second.address);
		if (kind.find("__si_class_type_info") != std::string::npos) {
			add_base(typeinfo_at(after_name), 0, false, of, parts);
			return;
		}
		if (kind.find("__vmi_class_type_info") == std::string::npos) {
			return;
		}
		const auto count = number_at(after_name + 4, 4);
		for (std::int64_t i = 0; count && i < *count && i < kMaxBases; ++i) {
			const std::uint64_t entry = after_name + 8 + static_cast<std::uint64_t>(i) * 2 * pointer_size_;
			const auto offset_and_flags = number_at(entry + pointer_size_, pointer_size_);
			if (!offset_and_flags) {
				continue;
			}
			constexpr std::int64_t kVirtualBase = 1;
			const bool is_virtual = (*offset_and_flags & kVirtualBase) != 0;
			add_base(typeinfo_at(entry), is_virtual ? 0 : *offset_and_flags >> 8, is_virtual, of, parts);
		}
	}

private:
	static constexpr unsigned kMaxDepth = 32;
	static constexpr std::int64_t kMaxBases = 64;

	const ElfImage &image_;
	unsigned pointer_size_;

	void add_base(const std::string &typeinfo, std::int64_t offset, bool is_virtual, const BasePart &of,
	              std::vector<BasePart> &parts) const {
		if (typeinfo.empty()) {
			return;
		}
		const bool through_virtual = of.is_virtual || is_virtual;
		BasePart part{typeinfo, class_of_symbol(typeinfo),
		              through_virtual ? 0 : of.offset + static_cast<std::uint64_t>(offset), of.depth + 1,
		              through_virtual};
		parts.push_back(part);
		add_bases(typeinfo, part, parts);
	}

	// A little-endian signed number of the size at the address.
	std::optional<std::int64_t> number_at(std::uint64_t address, unsigned size) const {
		const std::uint8_t *data = image_.data_at(address, size);
		if (data == nullptr) {
			return std::nullopt;
		}
		std::uint64_t value = 0;
		for (unsigned i = size; i-- > 0;) {
			value = value << 8 | data[i];
		}
		const unsigned bits = size * 8;
		if (bits < 64 && (value >> (bits - 1)) != 0) {
			value |= ~std::uint64_t{0} << bits;
		}
		return static_cast<std::int64_t>(value);
	}

	std::string typeinfo_at(std::uint64_t place) const {
		for (const auto &name : image_.pointee_names(place)) {
			if (starts_with(name, "_ZTI")) {
				return name;
			}
		}
		return {};
	}

	// The __cxxabiv1 class of the typeinfo: its first pointer leads two
	// words into that class's vtable, or names the vtable when imported.
	std::string typeinfo_kind(std::uint64_t address) const {
		const RelocationTarget *target = image_.relocation_at(address);
		if (target == nullptr) {
			return {};
		}
		if (!target->address) {
			return target->undefined_symbol;
		}
		for (const auto &name : image_.names_at(*target->address - 2 * pointer_size_)) {
			if (starts_with(name, "_ZTV")) {
				return name;
			}
		}
		return {};
	}
};

} // namespace

std::vector<BasePart> base_parts(const ElfImage &image, const std::string &typeinfo_symbol) {
	std::vector<BasePart> parts;
	BaseReader(image).add_bases(typeinfo_symbol, BasePart{typeinfo_symbol, class_of_symbol(typeinfo_symbol), 0, 0, false},
	                            parts);
	return parts;
}

const BasePart *part_at(const std::vector<BasePart> &parts, std::uint64_t offset) {
	const auto names_one_part = [&](const BasePart &candidate) {
		return std::all_of(parts.begin(), parts.end(), [&](const BasePart &other) {
			return other.typeinfo != candidate.typeinfo || (!other.is_virtual && other.offset == offset);
		});
	};
	const BasePart *nearest = nullptr;
	for (const BasePart &part : parts) {
		const bool starts_there = !part.is_virtual && part.offset == offset;
		if (starts_there && (nearest == nullptr || part.depth < nearest->depth) && names_one_part(part)) {
			nearest = &part;
		}
	}
	return nearest;
}

std::string part_key_of(const BasePart &part) {
	return is_plain_class_name(part.class_name) ? part.class_name : part.typeinfo;
}

bool is_plain_class_name(const std::string &name) {
	return !name.empty() &&
	       name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") == std::string::npos;
}

Classes Classes::read(const Binary &binary) {
	Classes classes;
	if (binary.is_windows()) {
		WindowsReader(binary, classes.vtables_).read();
	} else {
		LinuxReader(binary, classes.vtables_, classes.primary_bases_, classes.bases_).read();
	}
	std::sort(classes.vtables_.begin(), classes.vtables_.end(), [](const Vtable &a, const Vtable &b) {
		return a.class_name != b.class_name ? a.class_name < b.class_name
		                                    : a.offset != b.offset ? a.offset < b.offset : a.address < b.address;
	});
	for (std::size_t i = 0; i < classes.vtables_.size(); ++i) {
		classes.by_address_[classes.vtables_[i].address] = i;
	}
	for (const auto &[derived, base] : classes.primary_bases_) {
		classes.derived_.emplace(base, derived);
	}
	return classes;
}

std::vector<const Vtable *> Classes::of_class(const std::string &class_name) const {
	std::vector<const Vtable *> found;
	auto at = std::lower_bound(vtables_.begin(), vtables_.end(), class_name,
	                           [](const Vtable &vtable, const std::string &name) { return vtable.class_name < name; });
	for (; at != vtables_.end() && at->class_name == class_name; ++at) {
		found.push_back(&*at);
	}
	return found;
}

const Vtable *Classes::primary_of(const std::string &class_name) const {
	const auto found = of_class(class_name);
	return !found.empty() && found.front()->offset == 0 ? found.front() : nullptr;
}

std::string Classes::primary_base_of(const std::string &class_name) const {
	const auto found = primary_bases_.find(class_name);
	return found != primary_bases_.end() ? found->second : std::string();
}

std::vector<std::string> Classes::ancestors_of(const std::string &class_name) const {
	std::vector<std::string> ancestors;
	std::vector<std::string> pending{class_name};
	for (std::size_t next = 0; next < pending.size(); ++next) {
		const auto [first, last] = bases_.equal_range(pending[next]);
		for (auto base = first; base != last; ++base) {
			if (!base->second.empty() &&
			    std::find(ancestors.begin(), ancestors.end(), base->second) == ancestors.end()) {
				ancestors.push_back(base->second);
				pending.push_back(base->second);
			}
		}
	}
	return ancestors;
}

std::vector<std::string> Classes::derived_of(const std::string &class_name) const {
	std::vector<std::string> derived;
	const auto [first, last] = derived_.equal_range(class_name);
	for (auto it = first; it != last; ++it) {
		derived.push_back(it->second);
	}
	return derived;
}

const Vtable *Classes::vtable_at(std::uint64_t address) const {
	const auto found = by_address_.find(address);
	return found != by_address_.end() ? &vtables_[found->second] : nullptr;
}

std::string demangled(const std::string &symbol) {
	if (!starts_with(symbol, "_Z")) {
		return symbol;
	}
	int status = 0;
	char *text = abi::__cxa_demangle(symbol.c_str(), nullptr, nullptr, &status);
	if (status != 0 || text == nullptr) {
		std::free(text);
		return symbol;
	}
	std::string result = text;
	std::free(text);
	return result;
}

std::string class_of_symbol(const std::string &symbol) {
	const bool is_vtable = starts_with(symbol, "_ZTV");
	if (!is_vtable && !starts_with(symbol, "_ZTI")) {
		return {};
	}
	const std::string text = demangled(symbol);
	const std::string prefix = is_vtable ? "vtable for " : "typeinfo for ";
	return starts_with(text, prefix.c_str()) ? text.substr(prefix.size()) : std::string();
}

std::string readable_class(const std::string &symbol) {
	const std::string name = class_of_symbol(symbol);
	return name.empty() ? symbol : name;
}

std::string class_of_type_descriptor(const std::string &name) {
	const bool is_plain = name.size() > 6 && name[0] == '.' && name[1] == '?' && name[2] == 'A' &&
	                      name.compare(name.size() - 2, 2, "@@") == 0 &&
	                      name.find_first_of("?$<>", 4) == std::string::npos;
	if (!is_plain) {
		return name;
	}
	// "Inner@Outer": the scopes from the innermost out.
	std::string result;
	std::size_t begin = 4;
	const std::size_t end = name.size() - 2;
	while (begin < end) {
		std::size_t at = name.find('@', begin);
		if (at == std::string::npos || at > end) {
			at = end;
		}
		const std::string part = name.substr(begin, at - begin);
		result = result.empty() ? part : part + "::" + result;
		begin = at + 1;
	}
	return result;
}

} // namespace gamedata_recipes
