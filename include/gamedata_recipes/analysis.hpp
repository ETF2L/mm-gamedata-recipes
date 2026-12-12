// Copyright 2026 ETF2L Contributors, davenonymous
//
// A binary with everything that is read from it once: its functions and
// references, its vtables, and the translator of its vtables.
#pragma once

#include <memory>
#include <stdexcept>
#include <utility>

#include "gamedata_recipes/binary.hpp"
#include "gamedata_recipes/classes.hpp"
#include "gamedata_recipes/pairing.hpp"
#include "gamedata_recipes/program.hpp"

namespace gamedata_recipes {

// The members refer to each other: an analyzed binary stays where it is.
// It shares the binary it analyzes, which others may read as well.
struct AnalyzedBinary {
	std::shared_ptr<const Binary> shared_binary;
	const Binary &binary;
	Program program;
	Classes classes;
	// Of a Linux binary's vtables; it remembers what it worked out.
	mutable VtableTranslator translator;

	// Throws std::invalid_argument for no binary, and what Program::analyze
	// and Classes::read throw.
	explicit AnalyzedBinary(std::shared_ptr<const Binary> analyzed)
	    : shared_binary(std::move(analyzed)), binary(existing(shared_binary)), program(Program::analyze(binary)),
	      classes(Classes::read(binary)), translator(classes) {}
	explicit AnalyzedBinary(Binary read) : AnalyzedBinary(std::make_shared<const Binary>(std::move(read))) {}
	AnalyzedBinary(const AnalyzedBinary &) = delete;
	AnalyzedBinary &operator=(const AnalyzedBinary &) = delete;

private:
	static const Binary &existing(const std::shared_ptr<const Binary> &binary) {
		if (!binary) {
			throw std::invalid_argument("no binary to analyze");
		}
		return *binary;
	}
};

} // namespace gamedata_recipes
