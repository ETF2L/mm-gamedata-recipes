// Copyright 2026 ETF2L Contributors, davenonymous
//
// Evaluating the Windows steps of recipes. A Windows binary names no
// functions, so every step is computed with the Linux binary of the same
// build and word size as the guide:
//
//   - a function is the counterpart of a Linux symbol, when the evidence
//     for it is strong (counterparts.hpp), the only function that refers
//     to a given text, or the one called at a given place of a function
//     named in one of these ways;
//   - a vtable index is the Linux slot's, translated (pairing.hpp);
//   - a member value is what the recipe's pattern finds in the Windows
//     listing of the function (listing.hpp), whose text names imported
//     functions, texts, the Linux symbols of paired functions and the
//     classes of vtables ("vtable:CTFPlayer"), the landmarks both binaries
//     share;
//   - a signature is the shortest unique one of the function
//     (signature.hpp).
//
// Everything fails with a RecipeError that says what is missing, never
// with a guess: weak evidence for a counterpart is a failure.
#pragma once

#include <string>
#include <string_view>

#include "gamedata_recipes/analysis.hpp"
#include "gamedata_recipes/counterparts.hpp"
#include "gamedata_recipes/disassembly.hpp"
#include "gamedata_recipes/listing.hpp"
#include "gamedata_recipes/recipes.hpp"
#include "gamedata_recipes/signature.hpp"

namespace gamedata_recipes {

// A Windows binary with its Linux partner and the pairing of the two. It
// refers to all three, which must outlive it.
struct WindowsPair {
	const AnalyzedBinary &windows;
	const AnalyzedBinary &linux_binary;
	const Counterparts &counterparts;
};

// The names a listing of the Windows binary shows: in the text the Linux
// symbol of a function's counterpart and "vtable:<class>" (with "+<offset>"
// for the vtable of a second or later base); in the notes the symbol as
// people write it. They refer to the pair's binaries, not to the pair.
ListingNames windows_listing_names(const WindowsPair &pair);

// The line that stands in a pattern listing for bytes inside a function
// that are no instructions.
inline constexpr const char *kNoInstructionsLine = "(no instructions)";

// The listing a Windows recipe's pattern is matched against, under the
// name given (FunctionListing::function).
FunctionListing windows_pattern_listing(const WindowsPair &pair, const Function &function, const std::string &name);

// The Windows function a recipe names: by a call, the target of the call
// or jump the site's pattern marks in the calling function; by a text, the
// only function that refers to that string; by a Linux symbol, its
// counterpart, where an empty symbol stands for entry_symbol, the Linux
// symbol of the "Signatures" entry. Throws RecipeError or PatternError when
// there is no such function, or no strong evidence for one.
const Function &windows_function(const WindowsPair &pair, const FunctionRef &function,
                                 std::string_view entry_symbol = {});

// The index of the step's method in the Windows vtable of its class, or
// with the step's part in the Windows vtable of the same rank as the Linux
// vtable of that part. Throws RecipeError when the partner is no Linux
// binary, the part cannot be found (see part_offset in recipes.hpp) or has
// no vtable, the Linux vtable has no single slot of the method, the slot
// has none in the Windows vtable, or the translation does not account for
// every Windows slot.
long windows_vtable_index(const WindowsPair &pair, const VtableStep &step);

// What a member step finds, and the function it found it in: positions
// count from that function's start.
struct WindowsMemberValue {
	long value;
	const Function *function;
};

// Throws RecipeError or PatternError when nothing fits.
WindowsMemberValue windows_member_value(const WindowsPair &pair, const MemberStep &step);

// The signature of the function a signature recipe names, see
// windows_function for entry_symbol.
struct WindowsSignature {
	const Function *function;
	Signature signature;
};

// Throws RecipeError when the function is not found or has no unique
// signature.
WindowsSignature windows_signature(const WindowsPair &pair, const FunctionRef &function,
                                   const std::string &entry_symbol);

} // namespace gamedata_recipes
