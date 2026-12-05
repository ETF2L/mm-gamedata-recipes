// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/platform.hpp"

namespace gamedata_recipes {

const char *platform_key(Platform platform) {
	return platform == Platform::Linux ? "linux" : "linux64";
}

std::optional<Platform> parse_platform(std::string_view key) {
	if (key == "linux") {
		return Platform::Linux;
	}
	if (key == "linux64") {
		return Platform::Linux64;
	}
	return std::nullopt;
}

const char *library_key(Library library) {
	return library == Library::Engine ? "engine" : "server";
}

std::optional<Library> parse_library(std::string_view key) {
	if (key == "engine") {
		return Library::Engine;
	}
	if (key == "server") {
		return Library::Server;
	}
	return std::nullopt;
}

} // namespace gamedata_recipes
