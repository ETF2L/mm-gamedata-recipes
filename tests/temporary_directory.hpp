// Copyright 2026 ETF2L Contributors, davenonymous
//
// A directory of its own for a test's files.
#pragma once

#include <stdlib.h>

#include <filesystem>
#include <stdexcept>
#include <string>
#include <system_error>

namespace gdr_test {

// A new directory under the system's temporary directory, removed with all
// it holds at the end of the test.
class TemporaryDirectory {
public:
	TemporaryDirectory() {
		std::string pattern = (std::filesystem::temp_directory_path() / "gdr-test.XXXXXX").string();
		if (::mkdtemp(pattern.data()) == nullptr) {
			throw std::runtime_error("cannot create a temporary directory");
		}
		path_ = pattern;
	}
	TemporaryDirectory(const TemporaryDirectory &) = delete;
	TemporaryDirectory &operator=(const TemporaryDirectory &) = delete;
	~TemporaryDirectory() {
		std::error_code ignored;
		// A test may have taken the permissions away.
		std::filesystem::permissions(path_, std::filesystem::perms::owner_all, std::filesystem::perm_options::add,
		                             ignored);
		std::filesystem::remove_all(path_, ignored);
	}

	const std::filesystem::path &path() const { return path_; }

private:
	std::filesystem::path path_;
};

} // namespace gdr_test
