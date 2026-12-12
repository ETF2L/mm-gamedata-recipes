// Copyright 2026 ETF2L Contributors, davenonymous
//
// The vtables of a binary's classes. A Linux binary names them (_ZTV
// symbols) and, through its typeinfo (_ZTI), each class's base classes. A
// Windows binary has no names for functions, but MSVC's run-time type
// information names the class of every vtable: the pointer in front of a
// vtable leads to the class's ".?AV<name>@@" type descriptor.
//
// A class that inherits from several bases has one vtable per base
// subobject; "offset" is where that subobject starts in the class. The
// vtable at offset 0 is the primary one, which gamedata offsets count in.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "gamedata_recipes/binary.hpp"

namespace gamedata_recipes {

struct VtableSlot {
	// The function the slot points to; 0 when it points to nothing in the
	// binary (a pure virtual function on Linux).
	std::uint64_t function = 0;
	// Linux: the symbols at the function, or the imported symbol the slot
	// holds (__cxa_pure_virtual). Windows: empty.
	std::vector<std::string> names;
};

struct Vtable {
	std::string class_name;  // "CBaseEntity", "Outer::Inner"
	std::uint64_t address;   // of its first slot
	std::uint64_t offset;    // of its subobject in the class; 0: the primary vtable
	std::vector<VtableSlot> slots;
};

class Classes {
public:
	// Reads every vtable the binary names. Malformed tables are left out.
	static Classes read(const Binary &binary);

	// Every vtable: by class name, then offset.
	const std::vector<Vtable> &vtables() const { return vtables_; }

	// The vtables of a class in ascending order of offset; empty when the
	// binary names no such class.
	std::vector<const Vtable *> of_class(const std::string &class_name) const;

	// The primary vtable of a class, or nullptr.
	const Vtable *primary_of(const std::string &class_name) const;

	// The base class whose vtable a class's primary vtable extends (Linux
	// only: the base at offset 0); empty when it has none.
	std::string primary_base_of(const std::string &class_name) const;

	// Every class the class inherits from, directly or through others
	// (Linux only), in no particular order.
	std::vector<std::string> ancestors_of(const std::string &class_name) const;

	// The classes whose primary base the class is (Linux only).
	std::vector<std::string> derived_of(const std::string &class_name) const;

	// The vtable whose first slot is at the address, or nullptr.
	const Vtable *vtable_at(std::uint64_t address) const;

private:
	std::vector<Vtable> vtables_;
	std::map<std::string, std::string> primary_bases_;
	std::multimap<std::string, std::string> derived_; // by primary base
	std::multimap<std::string, std::string> bases_;   // every direct base, by class
	std::map<std::uint64_t, std::size_t> by_address_;
};

// The class of a _ZTV or _ZTI symbol ("_ZTV11CBaseEntity" gives
// "CBaseEntity"); empty when the symbol is neither.
std::string class_of_symbol(const std::string &symbol);

// The class of an MSVC type descriptor name: ".?AVCBaseEntity@@" gives
// "CBaseEntity", ".?AVInner@Outer@@" gives "Outer::Inner". Names of
// templates are returned as they are.
std::string class_of_type_descriptor(const std::string &name);

// A mangled Linux symbol as people write it: "CBaseEntity::Spawn()"; the
// symbol itself when it is no mangled name.
std::string demangled(const std::string &symbol);

} // namespace gamedata_recipes
