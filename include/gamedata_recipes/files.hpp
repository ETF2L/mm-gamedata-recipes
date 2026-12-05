// Copyright 2026 ETF2L Contributors, davenonymous
//
// Reading text files, and replacing a file so that readers see either its
// old or its new contents, never a half-written file.
#pragma once

#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>

namespace gamedata_recipes {

// A file could not be inspected, read or written. The message names the
// path and the reason.
class FileError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

// The whole contents of the file, byte for byte. Throws FileError when it
// cannot be opened or read.
std::string read_text_file(const std::filesystem::path &path);

// Writes the contents to a temporary file in the same directory and renames
// it over the path. The temporary file is named ".<file name>.XXXXXX" (six
// random characters, unique among processes) and removed again on failure.
// The new file keeps the permissions of the file it replaces; a new one gets
// rw-r--r--. A symbolic link stays: the file it leads to is replaced. Throws
// FileError, naming the path and the reason, when the path is something
// other than a regular file, when an existing file is not writable for this
// process, or when writing or renaming fails; the file is then unchanged.
void replace_file(const std::filesystem::path &path, std::string_view contents);

} // namespace gamedata_recipes
