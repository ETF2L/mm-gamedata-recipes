// Copyright 2026 ETF2L Contributors, davenonymous
//
// The checks of the test executables, one executable per library module.
// A failed check prints its file and line and what failed, and the test goes
// on; main returns gdr_test::exit_code(), which is non-zero after any failed
// check. A test function that throws counts as failed as well.
//
//   int main() {
//       RUN_TEST(reads_offsets);
//       return gdr_test::exit_code();
//   }
#pragma once

#include <exception>
#include <iostream>
#include <sstream>
#include <string>

namespace gdr_test {

inline int &failure_count() {
	static int count = 0;
	return count;
}

inline void fail(const char *file, int line, const std::string &what) {
	++failure_count();
	std::cerr << file << ":" << line << ": " << what << "\n";
}

template <typename T> std::string describe(const T &value) {
	std::ostringstream text;
	text << value;
	return text.str();
}

inline std::string describe(const std::string &value) {
	return "\"" + value + "\"";
}

template <typename Test> void run(const char *name, Test test) {
	try {
		test();
	} catch (const std::exception &error) {
		++failure_count();
		std::cerr << name << ": threw " << error.what() << "\n";
	}
}

inline int exit_code() {
	if (failure_count() == 0) {
		return 0;
	}
	std::cerr << failure_count() << " check(s) failed\n";
	return 1;
}

} // namespace gdr_test

#define RUN_TEST(test) gdr_test::run(#test, test)

#define CHECK(condition)                                                                                             \
	do {                                                                                                               \
		if (!(condition)) {                                                                                            \
			gdr_test::fail(__FILE__, __LINE__, "CHECK(" #condition ") is false");                                      \
		}                                                                                                              \
	} while (false)

// Both sides must be comparable with == and printable with <<.
#define CHECK_EQ(actual, expected)                                                                                   \
	do {                                                                                                               \
		const auto &gdr_actual = (actual);                                                                             \
		const auto &gdr_expected = (expected);                                                                         \
		if (!(gdr_actual == gdr_expected)) {                                                                           \
			gdr_test::fail(__FILE__, __LINE__,                                                                         \
			               "CHECK_EQ(" #actual ", " #expected "): " + gdr_test::describe(gdr_actual) +               \
			                   " is not " + gdr_test::describe(gdr_expected));                                         \
		}                                                                                                              \
	} while (false)

// The expression must throw the exception type with a message that contains
// the text given ("" for any message).
#define CHECK_THROWS(expression, exception_type, message_part)                                                       \
	do {                                                                                                               \
		try {                                                                                                          \
			static_cast<void>(expression);                                                                             \
			gdr_test::fail(__FILE__, __LINE__, "CHECK_THROWS(" #expression "): nothing thrown");                       \
		} catch (const exception_type &gdr_error) {                                                                    \
			if (std::string(gdr_error.what()).find(message_part) == std::string::npos) {                              \
				gdr_test::fail(__FILE__, __LINE__,                                                                     \
				               "CHECK_THROWS(" #expression "): \"" + std::string(gdr_error.what()) +                   \
				                   "\" does not contain \"" + std::string(message_part) + "\"");                       \
			}                                                                                                          \
		} catch (const std::exception &gdr_error) {                                                                    \
			gdr_test::fail(__FILE__, __LINE__,                                                                         \
			               "CHECK_THROWS(" #expression "): not a " #exception_type ": " +                          \
			                   std::string(gdr_error.what()));                                                         \
		}                                                                                                              \
	} while (false)
