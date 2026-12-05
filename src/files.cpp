// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/files.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <string>
#include <system_error>

namespace gamedata_recipes {

namespace {

namespace fs = std::filesystem;

std::string reason(int error_number) {
	return std::generic_category().message(error_number);
}

// A file made by mkstemp, closed and removed again unless it is kept.
class TemporaryFile {
public:
	explicit TemporaryFile(const fs::path &next_to)
	    : path_((next_to.parent_path() / ("." + next_to.filename().string() + ".XXXXXX")).string()),
	      descriptor_(mkstemp(path_.data())) {
		if (descriptor_ < 0) {
			const int error_number = errno;
			throw FileError("cannot create a temporary file next to " + next_to.string() + ": " + reason(error_number));
		}
	}

	TemporaryFile(const TemporaryFile &) = delete;
	TemporaryFile &operator=(const TemporaryFile &) = delete;

	~TemporaryFile() {
		if (descriptor_ >= 0) {
			::close(descriptor_);
		}
		if (!kept_) {
			::unlink(path_.c_str());
		}
	}

	const std::string &path() const { return path_; }

	void write(std::string_view contents) {
		while (!contents.empty()) {
			const ssize_t written = ::write(descriptor_, contents.data(), contents.size());
			if (written < 0 && errno == EINTR) {
				continue;
			}
			if (written < 0) {
				fail("cannot write");
			}
			contents.remove_prefix(static_cast<std::size_t>(written));
		}
	}

	void set_permissions(fs::perms permissions) {
		if (::fchmod(descriptor_, static_cast<mode_t>(permissions & fs::perms::mask)) != 0) {
			fail("cannot set the permissions of");
		}
	}

	// Flushes the contents to the disk and closes the file.
	void finish() {
		if (::fsync(descriptor_) != 0) {
			fail("cannot flush");
		}
		const int descriptor = descriptor_;
		descriptor_ = -1;
		if (::close(descriptor) != 0) {
			fail("cannot close");
		}
	}

	void rename_to(const fs::path &target) {
		if (std::rename(path_.c_str(), target.c_str()) != 0) {
			const int error_number = errno;
			throw FileError("cannot rename " + path_ + " to " + target.string() + ": " + reason(error_number));
		}
		kept_ = true;
	}

private:
	std::string path_;
	int descriptor_;
	bool kept_ = false;

	// Reports errno, which the failed call left.
	[[noreturn]] void fail(const char *what) const {
		const int error_number = errno;
		throw FileError(std::string(what) + " " + path_ + ": " + reason(error_number));
	}
};

// A file opened for reading, closed again when it goes.
class ReadOnlyFile {
public:
	explicit ReadOnlyFile(const fs::path &path) : descriptor_(::open(path.c_str(), O_RDONLY | O_CLOEXEC)) {
		if (descriptor_ < 0) {
			const int error_number = errno;
			throw FileError("cannot read " + path.string() + ": " + reason(error_number));
		}
	}
	ReadOnlyFile(const ReadOnlyFile &) = delete;
	ReadOnlyFile &operator=(const ReadOnlyFile &) = delete;
	~ReadOnlyFile() { ::close(descriptor_); }

	int descriptor() const { return descriptor_; }

private:
	int descriptor_;
};

// The file a symbolic link leads to, so that replacing keeps the link.
fs::path link_target(const fs::path &path) {
	std::error_code error;
	if (!fs::is_symlink(fs::symlink_status(path, error))) {
		return path;
	}
	const fs::path target = fs::canonical(path, error);
	if (error) {
		throw FileError("cannot follow the link " + path.string() + ": " + error.message());
	}
	return target;
}

} // namespace

std::string read_text_file(const fs::path &path) {
	const ReadOnlyFile file(path);
	std::string contents;
	char buffer[64 * 1024];
	for (;;) {
		const ssize_t count = ::read(file.descriptor(), buffer, sizeof(buffer));
		if (count < 0 && errno == EINTR) {
			continue;
		}
		if (count < 0) {
			const int error_number = errno;
			throw FileError("cannot read " + path.string() + ": " + reason(error_number));
		}
		if (count == 0) {
			return contents;
		}
		contents.append(buffer, static_cast<std::size_t>(count));
	}
}

void replace_file(const fs::path &link_or_file, std::string_view contents) {
	const fs::path path = link_target(link_or_file);
	std::error_code error;
	const fs::file_status status = fs::status(path, error);
	if (error && error != std::errc::no_such_file_or_directory) {
		throw FileError("cannot inspect " + path.string() + ": " + error.message());
	}
	const bool exists = fs::exists(status);
	if (exists && !fs::is_regular_file(status)) {
		throw FileError(path.string() + " is not a regular file");
	}
	if (exists && ::access(path.c_str(), W_OK) != 0) {
		const int error_number = errno;
		throw FileError("cannot write " + path.string() + ": " + reason(error_number));
	}
	const fs::perms permissions = exists ? status.permissions()
	                                     : fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read |
	                                           fs::perms::others_read;

	TemporaryFile temporary(path);
	temporary.write(contents);
	temporary.set_permissions(permissions);
	temporary.finish();
	temporary.rename_to(path);
}

} // namespace gamedata_recipes
