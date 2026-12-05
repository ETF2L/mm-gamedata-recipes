// Copyright 2026 ETF2L Contributors, davenonymous
//
// Which binary a recipe reads: the platform (the "linux" or "linux64"
// section of a gamedata file) and the library of the dedicated server.
#pragma once

#include <optional>
#include <string_view>

namespace gamedata_recipes {

enum class Platform { Linux, Linux64 };

// "linux" or "linux64"; anything else is not a platform recipes know.
const char *platform_key(Platform platform);
std::optional<Platform> parse_platform(std::string_view key);

// engine_srv.so and server_srv.so.
enum class Library { Engine, Server };

// "engine" or "server"; anything else is not a library recipes know.
const char *library_key(Library library);
std::optional<Library> parse_library(std::string_view key);

} // namespace gamedata_recipes
