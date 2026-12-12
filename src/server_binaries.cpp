// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/server_binaries.hpp"

#include <system_error>

namespace gamedata_recipes {

namespace fs = std::filesystem;

BinaryResolver server_folder(const fs::path &server_dir) {
	return [server_dir](Library library, Platform platform) -> std::optional<fs::path> {
		return server_binary_path(server_dir, library, platform);
	};
}

std::optional<fs::path> ServerBinaries::path_of(Library library, Platform platform) const {
	return resolve_(library, platform);
}

ServerBinaries::Loaded &ServerBinaries::load(Library library, Platform platform) {
	const auto key = std::make_pair(library, platform);
	const auto known = loaded_.find(key);
	if (known != loaded_.end()) {
		return known->second;
	}
	Loaded loaded;
	try {
		const auto path = resolve_(library, platform);
		std::error_code error;
		const bool exists = path && fs::exists(*path, error);
		if (error) {
			throw BinaryError("cannot inspect " + path->string() + ": " + error.message());
		}
		if (exists) {
			auto binary = std::make_shared<const Binary>(Binary::read_file(*path));
			if (binary->is_windows() != is_windows(platform)) {
				throw BinaryError(path->string() + " is a " + (binary->is_windows() ? "Windows" : "Linux") +
				                  " binary, not one for " + platform_key(platform));
			}
			loaded.binary = std::move(binary);
		}
	} catch (...) {
		loaded.failure = std::current_exception();
	}
	return loaded_.emplace(key, std::move(loaded)).first->second;
}

const Binary *ServerBinaries::find(Library library, Platform platform) {
	const Loaded &loaded = load(library, platform);
	if (loaded.failure) {
		std::rethrow_exception(loaded.failure);
	}
	return loaded.binary.get();
}

const ElfImage *ServerBinaries::elf(Library library, Platform linux_platform) {
	const Binary *binary = find(library, linux_platform);
	return binary != nullptr ? binary->elf() : nullptr;
}

const AnalyzedBinary *ServerBinaries::analyzed(Library library, Platform platform) {
	if (find(library, platform) == nullptr) {
		return nullptr;
	}
	Loaded &loaded = load(library, platform);
	if (!loaded.analysis && !loaded.analysis_failure) {
		try {
			loaded.analysis = std::make_unique<AnalyzedBinary>(loaded.binary);
		} catch (...) {
			loaded.analysis_failure = std::current_exception();
		}
	}
	if (loaded.analysis_failure) {
		std::rethrow_exception(loaded.analysis_failure);
	}
	return loaded.analysis.get();
}

std::optional<WindowsPair> ServerBinaries::pair(Library library, Platform windows_platform) {
	const AnalyzedBinary *windows = analyzed(library, windows_platform);
	const AnalyzedBinary *linux_binary = analyzed(library, linux_partner(windows_platform));
	if (windows == nullptr || linux_binary == nullptr) {
		return std::nullopt;
	}
	auto &counterparts = counterparts_[{library, windows_platform}];
	if (!counterparts) {
		counterparts = std::make_unique<Counterparts>(*linux_binary, *windows);
	}
	return WindowsPair{*windows, *linux_binary, *counterparts};
}

} // namespace gamedata_recipes
