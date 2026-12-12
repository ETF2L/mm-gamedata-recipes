// Copyright 2026 ETF2L Contributors, davenonymous
//
// The binaries of a server's four platforms, for the tools: each file is
// read at most once and shared by everything that needs it, the Linux
// check reads its ELF image, and a binary is analyzed (analysis.hpp) only
// when a Windows recipe or a command needs its functions and vtables.
#pragma once

#include <exception>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <utility>

#include "gamedata_recipes/analysis.hpp"
#include "gamedata_recipes/binary.hpp"
#include "gamedata_recipes/check.hpp"
#include "gamedata_recipes/counterparts.hpp"
#include "gamedata_recipes/platform.hpp"
#include "gamedata_recipes/windows_recipes.hpp"

namespace gamedata_recipes {

// The binaries of a dedicated server's folder, or any folder laid out like
// one (see server_binary_path).
BinaryResolver server_folder(const std::filesystem::path &server_dir);

class ServerBinaries {
public:
	explicit ServerBinaries(BinaryResolver resolve) : resolve_(std::move(resolve)) {}
	ServerBinaries(const ServerBinaries &) = delete;
	ServerBinaries &operator=(const ServerBinaries &) = delete;

	// Where the binary is, none when the resolver has none.
	std::optional<std::filesystem::path> path_of(Library library, Platform platform) const;

	// The binary of a library on a platform, or nullptr when the resolver has
	// none or there is no file where it points. Throws BinaryError when the
	// file cannot be inspected or read, is no binary, or is one of the other
	// system; a binary that failed throws the same each time it is asked for
	// again, without being read again.
	const Binary *find(Library library, Platform platform);

	// The ELF image of a Linux binary, for the Linux check; throws as find.
	const ElfImage *elf(Library library, Platform linux_platform);

	// The binary analyzed, at its first request; throws as find, and what
	// the analysis throws, each time for a binary whose analysis failed.
	const AnalyzedBinary *analyzed(Library library, Platform platform);

	// A Windows binary with its Linux partner, analyzed, and their pairing;
	// none when one of the two is missing. Throws as analyzed.
	std::optional<WindowsPair> pair(Library library, Platform windows_platform);

private:
	// What became of one file: its binary (nullptr for none), its analysis
	// once asked for, and why either failed.
	struct Loaded {
		std::shared_ptr<const Binary> binary;
		std::exception_ptr failure;
		std::unique_ptr<AnalyzedBinary> analysis;
		std::exception_ptr analysis_failure;
	};

	Loaded &load(Library library, Platform platform);

	BinaryResolver resolve_;
	std::map<std::pair<Library, Platform>, Loaded> loaded_;
	std::map<std::pair<Library, Platform>, std::unique_ptr<Counterparts>> counterparts_;
};

} // namespace gamedata_recipes
