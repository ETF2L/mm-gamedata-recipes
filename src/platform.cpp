// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/platform.hpp"

namespace gamedata_recipes {

const char *platform_key(Platform platform) {
	switch (platform) {
	case Platform::Linux:
		return "linux";
	case Platform::Linux64:
		return "linux64";
	case Platform::Windows:
		return "windows";
	case Platform::Windows64:
		return "windows64";
	}
	return "";
}

std::optional<Platform> parse_platform(std::string_view key) {
	for (const Platform platform : {Platform::Linux, Platform::Linux64, Platform::Windows, Platform::Windows64}) {
		if (key == platform_key(platform)) {
			return platform;
		}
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
