// Copyright 2026 ETF2L Contributors, davenonymous
//
// The regular expressions of member recipes: PCRE2 (Perl syntax) in
// multiline mode ("^" and "$" match at every line, lines end in "\n", "."
// matches no newline), with a capture group whose first match is the
// value. A match that backtracks too much fails instead of running away.
#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gamedata_recipes {

class PatternError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

// What the first capture group of a match captured, and where in the
// subject it begins.
struct Capture {
	std::size_t start;
	std::string text;
};

// One match of a pattern: its first capture group, unless the group took no
// part in the match.
using PatternMatch = std::optional<Capture>;

// A compiled pattern. Copies share the compiled code, which never changes.
class Pattern {
public:
	// Throws PatternError when the source is no valid regex or has no capture
	// group. Its message says what is wrong with the pattern and is meant to
	// follow the pattern's name: "is not a valid regex: <why> at offset <n>",
	// "needs a capture group around the value".
	static Pattern compile(std::string source);

	const std::string &source() const { return source_; }

	// Every match in the subject, left to right, like Perl's m//g: after an
	// empty match the next one must not be empty at the same place.
	// subject_name names the subject in errors ("in <subject_name>"). Throws
	// PatternError when a match runs into a limit.
	std::vector<PatternMatch> find_all(std::string_view subject, const std::string &subject_name) const;

	// The match that counts: the nth (from 1), or without nth the only one.
	// Throws PatternError, naming the number of matches, when there are fewer
	// than nth, or without nth when there are none or several; and as
	// find_all does. An nth of 0 throws std::invalid_argument.
	PatternMatch find_nth(std::string_view subject, const std::string &subject_name,
	                      std::optional<unsigned> nth) const;

private:
	struct Code; // the code PCRE2 compiled

	Pattern(std::string source, std::shared_ptr<const Code> code)
	    : source_(std::move(source)), code_(std::move(code)) {}

	std::string source_;
	std::shared_ptr<const Code> code_;
};

} // namespace gamedata_recipes
