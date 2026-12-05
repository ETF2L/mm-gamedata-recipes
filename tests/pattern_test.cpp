// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/pattern.hpp"

#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"

using namespace gamedata_recipes;

namespace {

const std::string kListing = "push ebp\n"
                             "mov eax, [ecx+0x10]\n"
                             "mov edx, [ecx]\n"
                             "mov eax, [ecx+0x20]\n"
                             "ret\n";

void refuses_what_is_not_a_pattern_with_a_value() {
	CHECK_THROWS(Pattern::compile("(x"), PatternError, "is not a valid regex: ");
	CHECK_THROWS(Pattern::compile("x"), PatternError, "needs a capture group around the value");
}

void matches_each_line_in_multiline_mode() {
	const Pattern pattern = Pattern::compile("^mov eax, \\[ecx\\+(0x[0-9a-f]+)\\]$");
	CHECK_EQ(pattern.source(), std::string("^mov eax, \\[ecx\\+(0x[0-9a-f]+)\\]$"));
	const auto matches = pattern.find_all(kListing, "f");
	CHECK_EQ(matches.size(), 2u);
	CHECK(matches[0] && matches[0]->text == "0x10" && matches[0]->start == kListing.find("0x10"));
	CHECK(matches[1] && matches[1]->text == "0x20");
	// "." matches no newline.
	CHECK(Pattern::compile("(push.*ret)").find_all(kListing, "f").empty());
}

void reports_a_capture_group_without_part_in_the_match() {
	const auto matches = Pattern::compile("^mov edx, \\[ecx(?:\\+(0x[0-9a-f]+))?\\]$").find_all(kListing, "f");
	CHECK_EQ(matches.size(), 1u);
	CHECK(!matches.front());
}

void goes_past_an_empty_match_like_perl() {
	// Perl's "ab" =~ /(x?)/g matches empty at 0, 1 and 2.
	const auto empty = Pattern::compile("(x?)").find_all("ab", "s");
	CHECK_EQ(empty.size(), 3u);
	CHECK(empty[2] && empty[2]->start == 2 && empty[2]->text.empty());
	// "a" at 0, then the empty matches at 1 and at 2.
	const auto mixed = Pattern::compile("(a?)").find_all("ab", "s");
	CHECK_EQ(mixed.size(), 3u);
	CHECK(mixed[0] && mixed[0]->text == "a");
	CHECK(mixed[1] && mixed[1]->start == 1 && mixed[1]->text.empty());
}

void fails_a_match_that_runs_into_a_limit() {
	const std::string subject = std::string(30, 'a') + "bc";
	CHECK_THROWS(Pattern::compile("^((?:a|a)*)c").find_all(subject, "f"), PatternError,
	             "pattern ^((?:a|a)*)c fails in f: match limit exceeded");
}

void takes_the_nth_match_or_the_only_one() {
	const Pattern pattern = Pattern::compile("^mov \\w+, \\[ecx\\+(0x[0-9a-f]+)\\]$");
	CHECK(pattern.find_nth(kListing, "f", 2)->text == "0x20");
	CHECK_THROWS(pattern.find_nth(kListing, "f", std::nullopt), PatternError,
	             "matches 2 time(s) in f, once without \"nth\"");
	CHECK_THROWS(pattern.find_nth(kListing, "f", 3), PatternError, "matches 2 time(s) in f, match 3 was asked for");
	CHECK(Pattern::compile("^(ret)$").find_nth(kListing, "f", std::nullopt)->start == kListing.find("ret"));
	CHECK_THROWS(Pattern::compile("^(nop)$").find_nth(kListing, "f", std::nullopt), PatternError,
	             "matches 0 time(s) in f");
	CHECK_THROWS(pattern.find_nth(kListing, "f", 0u), std::invalid_argument, "count from 1");
}

} // namespace

int main() {
	RUN_TEST(refuses_what_is_not_a_pattern_with_a_value);
	RUN_TEST(matches_each_line_in_multiline_mode);
	RUN_TEST(reports_a_capture_group_without_part_in_the_match);
	RUN_TEST(goes_past_an_empty_match_like_perl);
	RUN_TEST(fails_a_match_that_runs_into_a_limit);
	RUN_TEST(takes_the_nth_match_or_the_only_one);
	return gdr_test::exit_code();
}
