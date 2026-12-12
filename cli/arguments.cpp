// Copyright 2026 ETF2L Contributors, davenonymous

#include "arguments.hpp"

#include <cstdlib>
#include <optional>
#include <vector>

#include "gamedata_recipes/signature.hpp"

using namespace gamedata_recipes;

namespace gamedata_cli {

namespace {

// The number "10398640", "0x10398640" or "sub_10398640" writes in hex.
std::optional<std::uint64_t> parse_address(const std::string &text) {
	std::string digits = text;
	for (const char *prefix : {"sub_", "0x", "0X"}) {
		if (digits.rfind(prefix, 0) == 0) {
			digits = digits.substr(std::string(prefix).size());
			break;
		}
	}
	if (digits.empty() || digits.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos ||
	    digits.size() > 16) {
		return std::nullopt;
	}
	return std::strtoull(digits.c_str(), nullptr, 16);
}

std::string missing(ServerBinaries &binaries, Library library, Platform platform) {
	const auto path = binaries.path_of(library, platform);
	return (path ? path->string() : std::string(library_key(library)) + " for " + platform_key(platform)) +
	       " is missing";
}

} // namespace

Library parse_library_argument(const std::string &text) {
	const auto library = parse_library(text);
	if (!library) {
		throw UsageError("unknown library \"" + text + "\" (known: engine, server)");
	}
	return *library;
}

Platform parse_platform_argument(const std::string &text, std::initializer_list<Platform> allowed,
                                 const std::string &what) {
	const auto platform = parse_platform(text);
	for (const Platform candidate : allowed) {
		if (platform == candidate) {
			return candidate;
		}
	}
	std::string known;
	for (const Platform candidate : allowed) {
		known += (known.empty() ? "" : ", ") + std::string(platform_key(candidate));
	}
	throw UsageError("unknown " + what + " \"" + text + "\" (known: " + known + ")");
}

const AnalyzedBinary &require_analyzed(ServerBinaries &binaries, Library library, Platform platform) {
	const AnalyzedBinary *analyzed = binaries.analyzed(library, platform);
	if (analyzed == nullptr) {
		throw UsageError(missing(binaries, library, platform));
	}
	return *analyzed;
}

const ElfImage &require_elf(ServerBinaries &binaries, Library library, Platform linux_platform) {
	const ElfImage *image = binaries.elf(library, linux_platform);
	if (image == nullptr) {
		throw UsageError(missing(binaries, library, linux_platform));
	}
	return *image;
}

NamedFunction parse_function_argument(const AnalyzedBinary &binary, const std::string &text) {
	const Program &program = binary.program;
	std::optional<std::uint64_t> address;
	if (!binary.binary.is_windows()) {
		const std::vector<Symbol> named = binary.binary.symbols_named(text);
		if (named.size() > 1) {
			throw UsageError("symbol " + text + " is defined at several addresses");
		}
		if (!named.empty()) {
			address = named.front().address;
		}
	} else if (text.rfind("\\x", 0) == 0) {
		const auto matches = find_signature(binary.binary, parse_signature(text), 2);
		if (matches.size() != 1) {
			throw UsageError("the signature matches " + std::string(matches.empty() ? "nowhere" : "more than once"));
		}
		address = matches.front();
	}
	if (!address) {
		address = parse_address(text);
	}
	if (!address) {
		throw UsageError(binary.binary.is_windows()
		                     ? "\"" + text + "\" is no address (10398640, 0x10398640, sub_10398640) and no signature"
		                     : "no symbol \"" + text + "\" (give the mangled name, as in \"@_ZN...\" without the @)");
	}
	const Function *function = program.function_containing(*address);
	if (function == nullptr) {
		throw UsageError("no function at " + hex(*address));
	}
	return {function, *address};
}

} // namespace gamedata_cli
