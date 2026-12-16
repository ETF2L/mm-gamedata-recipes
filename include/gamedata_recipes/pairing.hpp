// Copyright 2026 ETF2L Contributors, davenonymous
//
// Where the slots of a Linux vtable are in the Windows vtable of the same
// class. Both compilers lay a vtable out in the order the class declares
// its virtual functions, with three differences:
//
//   - GCC gives a virtual destructor two slots (the complete and the
//     deleting destructor), MSVC one, which deletes: it pairs with the
//     second of GCC's.
//   - MSVC moves the overloads of a function a class declares to the place
//     of the first and reverses their order.
//   - GCC gives a function that overrides one of a second or later base
//     class a slot in the primary vtable as well; MSVC keeps it in the
//     vtable of that base only.
//
// The translation needs the names of the Linux slots and the class's chain
// of primary bases, which only the Linux binary has.
#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "gamedata_recipes/classes.hpp"

namespace gamedata_recipes {

// What a mangled function symbol declares, without its class: for
// "_ZN11CBaseEntity8TeleportEPK6VectorPK6QAngleS2_" the signature
// "Teleport(Vector const*, QAngle const*, Vector const*)". A thunk gives
// the signature of its function, every destructor "~".
std::string method_signature(const std::string &symbol);

// The symbol of the function a "_ZThn<offset>_<rest>" thunk adjusts "this"
// for: "_Z<rest>". The symbol itself when it is no such thunk.
std::string thunk_target(const std::string &symbol);

// Whether one of a slot's names is the method's symbol, or a thunk that
// adjusts "this" for it.
bool names_method(const std::vector<std::string> &names, const std::string &method);

// The signature without its parameters: "Teleport", "~".
std::string method_name(const std::string &symbol);

// Translates the vtables of one Linux binary. It refers to the classes,
// which must outlive it.
//
// The vtable of a second or later base class is translated as if one class
// declared all its functions: its destructor takes one slot and overloads
// are grouped, but overloads that different classes of that base's own
// ancestry declare are grouped as well, which MSVC does not do.
class VtableTranslator {
public:
	explicit VtableTranslator(const Classes &linux_classes) : classes_(linux_classes) {}

	// A symbol for the function of each slot of a Linux vtable, ""
	// for a slot nothing names. A slot's function may have no name of its
	// own (pure virtual functions, the destructors of an abstract class) or
	// many (empty functions the linker folded into one): such a slot gets
	// the symbol of the function a base or derived class has there, which
	// names the same virtual function.
	std::vector<std::string> slot_symbols(const Vtable &vtable);

	// The slots of a Linux vtable in the order of the Windows vtable of the
	// same class and base: element w is the index of the Linux slot that Windows has at
	// index w. Linux slots without a Windows slot are left out.
	std::vector<std::size_t> windows_order(const Vtable &vtable);

private:
	// A class of a chain of primary bases with the number of slots its
	// primary vtable has: it adds the slots past its base's.
	struct Level {
		std::string class_name;
		std::size_t slot_count;
	};

	const Classes &classes_;
	// The symbol that names a slot, by the class that adds the slot and the
	// slot's index.
	std::map<std::pair<std::string, std::size_t>, std::string> declared_;

	std::vector<Level> chain_of(const Vtable &vtable) const;
	const std::string &declared_symbol(const std::string &adding_class, std::size_t index);
};

// A Linux vtable and the Windows vtable of the same class and rank.
struct VtablePair {
	const Vtable &linux_vtable;
	const Vtable *windows_vtable;           // nullptr: Windows has none at its rank
	std::vector<std::size_t> windows_order; // element w: the Linux slot Windows has at index w

	// Whether the translation gives the Windows vtable exactly as many slots
	// as it has: only then do its indices count.
	bool accounts_for_every_slot() const {
		return windows_vtable != nullptr && windows_vtable->slots.size() == windows_order.size();
	}

	// The Windows index of a Linux slot; none when the slot has no Windows
	// slot in this vtable.
	std::optional<std::size_t> windows_index_of(std::size_t linux_slot) const;
};

// A class's vtables on both systems, rank by rank, the primary first: the
// n-th Linux vtable (by offset) pairs with the Windows vtable at the n-th
// distinct offset, where the primary pairs only with one at offset 0 and a
// secondary only with one elsewhere. Of several Windows vtables at one
// offset, the first whose size the translation gives counts, else the
// first. Empty when the Linux binary has no vtable of the class.
std::vector<VtablePair> pair_class_vtables(const std::string &class_name, VtableTranslator &translator,
                                           const Classes &linux_classes, const Classes &windows_classes);

} // namespace gamedata_recipes
