// Copyright 2026 ETF2L Contributors, davenonymous
//
// gamedata-check: computes the offsets of a gamedata file from the binaries
// of a TF2 dedicated server with the recipes next to it, and reports or
// writes them. See docs/gamedata-check.md.

#include <cstdio>
#include <exception>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include "gamedata_recipes/check.hpp"
#include "gamedata_recipes/check_file.hpp"
#include "gamedata_recipes/disassembly.hpp"
#include "gamedata_recipes/files.hpp"
#include "gamedata_recipes/platform.hpp"
#include "gamedata_recipes/server_binaries.hpp"
#include "arguments.hpp"
#include "report.hpp"

namespace fs = std::filesystem;
using namespace gamedata_recipes;
using namespace gamedata_check;
using namespace gamedata_cli;

namespace {

int check(const fs::path &server_dir, const fs::path &gamedata_path, bool write) {
	ServerBinaries binaries(server_folder(server_dir));
	const TextWriter writer = [](const fs::path &path, const std::string &text) { replace_file(path, text); };
	const std::vector<CheckLine> lines = check_file(gamedata_path, binaries, write ? &writer : nullptr);
	for (const CheckLine &line : lines) {
		std::printf("%s\n", format_line(line).c_str());
	}
	return exit_code(lines);
}

int print_disassembly(const fs::path &server_dir, const std::string &library_name, const std::string &platform_name,
                      const std::string &function) {
	const Platform platform = parse_platform_argument(platform_name, {Platform::Linux, Platform::Linux64});
	const Library library = parse_library_argument(library_name);
	ServerBinaries binaries(server_folder(server_dir));
	const ElfImage &image = require_elf(binaries, library, platform);
	for (const auto &line : FunctionListing::disassemble(image, function).printable_lines()) {
		std::printf("%s\n", line.c_str());
	}
	return kExitEqual;
}

const char *const kUsage =
    "usage: gamedata-check [--write] <server-dir> <path/name.txt>\n"
    "       gamedata-check --disassemble <server-dir> <library> <linux|linux64> <symbol>\n";

} // namespace

int main(int argc, char **argv) {
	const std::vector<std::string> args(argv + 1, argv + argc);
	try {
		if (args.size() == 5 && args[0] == "--disassemble") {
			return print_disassembly(args[1], args[2], args[3], args[4]);
		}
		if (args.size() == 3 && args[0] == "--write") {
			return check(args[1], args[2], true);
		}
		if (args.size() == 2 && args[0].rfind("--", 0) != 0) {
			return check(args[0], args[1], false);
		}
		std::fputs(kUsage, stderr);
		return kExitFailed;
	} catch (const std::exception &error) {
		std::fprintf(stderr, "gamedata-check: %s\n", error.what());
		return kExitFailed;
	}
}
