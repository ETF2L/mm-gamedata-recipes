// Copyright 2026 ETF2L Contributors, davenonymous
//
// Which binary a recipe reads: the platform (the "linux", "linux64",
// "windows" or "windows64" section of a gamedata file) and the library of
// the dedicated server.
//
// The Linux binaries name their functions, and recipes compute their values
// from them alone. The Windows binaries name none: a Windows value is
// computed with the Linux binary of the same word size, its partner, as the
// guide (see windows_recipes.hpp).
#pragma once

#include <optional>
#include <string_view>

namespace gamedata_recipes {

enum class Platform { Linux, Linux64, Windows, Windows64 };

inline constexpr Platform kLinuxPlatforms[] = {Platform::Linux, Platform::Linux64};
inline constexpr Platform kWindowsPlatforms[] = {Platform::Windows, Platform::Windows64};

constexpr bool is_windows(Platform platform) {
	return platform == Platform::Windows || platform == Platform::Windows64;
}

// The Linux platform of the same word size as a Windows platform; a Linux
// platform is its own partner.
constexpr Platform linux_partner(Platform platform) {
	return platform == Platform::Windows64 || platform == Platform::Linux64 ? Platform::Linux64 : Platform::Linux;
}

// "linux", "linux64", "windows" or "windows64"; anything else is not a
// platform recipes know.
const char *platform_key(Platform platform);
std::optional<Platform> parse_platform(std::string_view key);

// engine_srv.so and server_srv.so.
enum class Library { Engine, Server };

// "engine" or "server"; anything else is not a library recipes know.
const char *library_key(Library library);
std::optional<Library> parse_library(std::string_view key);

} // namespace gamedata_recipes
