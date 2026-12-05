// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/files.hpp"

#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "check.hpp"
#include "temporary_directory.hpp"

namespace fs = std::filesystem;
using namespace gamedata_recipes;
using gdr_test::TemporaryDirectory;

namespace {

void write_text(const fs::path &path, const std::string &text) {
	std::ofstream(path, std::ios::binary) << text;
}

std::string read_text(const fs::path &path) {
	std::ifstream in(path, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(in), {});
}

std::size_t entry_count(const fs::path &directory) {
	return static_cast<std::size_t>(std::distance(fs::directory_iterator(directory), fs::directory_iterator()));
}

void reads_a_file_byte_for_byte() {
	const TemporaryDirectory directory;
	const fs::path file = directory.path() / "a.txt";
	const std::string contents("\xEF\xBB\xBF\"Games\"\r\n\0{}", 15);
	write_text(file, contents);
	CHECK_EQ(read_text_file(file), contents);
	write_text(file, "");
	CHECK_EQ(read_text_file(file), std::string());
}

void names_the_file_it_cannot_read() {
	const TemporaryDirectory directory;
	const fs::path missing = directory.path() / "missing.txt";
	CHECK_THROWS(read_text_file(missing), FileError, "cannot read " + missing.string() + ": No such file");
	CHECK_THROWS(read_text_file(directory.path()), FileError, "cannot read " + directory.path().string() + ": ");
}

void replaces_the_contents_and_keeps_the_permissions() {
	const TemporaryDirectory directory;
	const fs::path file = directory.path() / "a.txt";
	write_text(file, "old");
	fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_write);
	replace_file(file, "new");
	CHECK_EQ(read_text(file), std::string("new"));
	CHECK(fs::status(file).permissions() == (fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_write));
	CHECK_EQ(entry_count(directory.path()), 1u);
}

void creates_a_new_file_readable_by_all() {
	const TemporaryDirectory directory;
	const fs::path file = directory.path() / "new.txt";
	replace_file(file, "text");
	CHECK_EQ(read_text(file), std::string("text"));
	CHECK(fs::status(file).permissions() ==
	      (fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read | fs::perms::others_read));
}

void follows_a_symbolic_link() {
	const TemporaryDirectory directory;
	const fs::path target = directory.path() / "target.txt";
	const fs::path link = directory.path() / "link.txt";
	write_text(target, "old");
	fs::create_symlink(target, link);
	replace_file(link, "new");
	CHECK(fs::is_symlink(fs::symlink_status(link)));
	CHECK_EQ(read_text(target), std::string("new"));
}

void refuses_a_file_it_may_not_write() {
	if (::geteuid() == 0) {
		return; // root may write any file
	}
	const TemporaryDirectory directory;
	const fs::path file = directory.path() / "read-only.txt";
	write_text(file, "old");
	fs::permissions(file, fs::perms::owner_read);
	CHECK_THROWS(replace_file(file, "new"), FileError, "cannot write " + file.string());
	CHECK_EQ(read_text(file), std::string("old"));
	CHECK_EQ(entry_count(directory.path()), 1u);
}

void refuses_what_is_not_a_regular_file() {
	const TemporaryDirectory directory;
	CHECK_THROWS(replace_file(directory.path(), "new"), FileError, "is not a regular file");
}

} // namespace

int main() {
	RUN_TEST(reads_a_file_byte_for_byte);
	RUN_TEST(names_the_file_it_cannot_read);
	RUN_TEST(replaces_the_contents_and_keeps_the_permissions);
	RUN_TEST(creates_a_new_file_readable_by_all);
	RUN_TEST(follows_a_symbolic_link);
	RUN_TEST(refuses_a_file_it_may_not_write);
	RUN_TEST(refuses_what_is_not_a_regular_file);
	return gdr_test::exit_code();
}
