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
#include "gamedata_recipes/disassembly.hpp"
#include "gamedata_recipes/elf.hpp"
#include "gamedata_recipes/files.hpp"
#include "gamedata_recipes/platform.hpp"
#include "report.hpp"

namespace fs = std::filesystem;
using namespace gamedata_recipes;
using namespace gamedata_check;

namespace {

class UsageError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

// Where a dedicated server keeps the binary, under its folder.
fs::path binary_path(const fs::path &server_dir, Library library, Platform platform) {
	const fs::path arch = platform == Platform::Linux64 ? "linux64" : "";
	if (library == Library::Engine) {
		return server_dir / "bin" / arch / "engine_srv.so";
	}
	return server_dir / "tf" / "bin" / arch / "server_srv.so";
}

Binaries server_binaries(const fs::path &server_dir) {
	return Binaries([server_dir](Library library, Platform platform) -> std::optional<fs::path> {
		return binary_path(server_dir, library, platform);
	});
}

int check(const fs::path &server_dir, const fs::path &gamedata_path, bool write) {
	Binaries binaries = server_binaries(server_dir);
	const CheckResult result = check_gamedata(gamedata_path, {Platform::Linux, Platform::Linux64}, binaries);
	Report report = make_report(result, gamedata_path.filename().string(), write);
	if (report.text_to_write) {
		try {
			replace_file(gamedata_path, *report.text_to_write);
		} catch (const FileError &error) {
			report = with_write_failure(std::move(report), error.what());
		}
	}
	for (const auto &line : report.lines) {
		std::printf("%s\n", format_line(line).c_str());
	}
	return report.exit_code();
}

int print_disassembly(const fs::path &server_dir, const std::string &library_name, const std::string &platform_name,
                      const std::string &function) {
	const auto platform = parse_platform(platform_name);
	if (!platform) {
		throw UsageError("unknown platform \"" + platform_name + "\" (known: linux, linux64)");
	}
	const auto library = parse_library(library_name);
	if (!library) {
		throw UsageError("unknown library \"" + library_name + "\" (known: engine, server)");
	}
	Binaries binaries = server_binaries(server_dir);
	const ElfImage *image = binaries.find(*library, *platform);
	if (image == nullptr) {
		throw UsageError(binary_path(server_dir, *library, *platform).string() + " is missing");
	}
	for (const auto &line : FunctionListing::disassemble(*image, function).printable_lines()) {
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
