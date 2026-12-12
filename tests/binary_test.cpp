// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/binary.hpp"

#include <string>
#include <utility>
#include <vector>

#include "check.hpp"
#include "pe_fixture.hpp"

using namespace gamedata_recipes;
using gdr_test::PeFixture;

namespace {

using Texts = std::vector<std::pair<std::uint64_t, std::string>>;

constexpr std::uint64_t kData = PeFixture::kImageBase + PeFixture::kData;

// The texts for_each_text visits in .data, which a Windows binary may keep
// text in; checks that string_at gives each of them as well.
Texts texts_in_data(const Binary &binary, std::size_t min_length) {
	Texts texts;
	binary.for_each_text(min_length, [&](std::uint64_t address, const std::string &text) {
		if (address >= kData) {
			texts.emplace_back(address, text);
			CHECK(binary.string_at(address, min_length) == text);
		}
		return true;
	});
	return texts;
}

// Two pages of .data: texts at its start and end, adjacent ones, a run
// without its zero byte, and a run longer than a text can be.
Binary two_pages_of_texts() {
	PeFixture pe;
	pe.data.resize(2 * PeFixture::kPage, 0);
	PeFixture::put(pe.data, 0, std::string("first"));
	PeFixture::put(pe.data, 6, std::string("ab"));
	PeFixture::put(pe.data, 9, std::string("three"));
	PeFixture::put(pe.data, 15, std::vector<std::uint8_t>{'n', 'o', 'z', 'e', 'r', 'o', 0x01});
	PeFixture::put(pe.data, 22, std::string("after"));
	PeFixture::put(pe.data, 100, std::string(5000, 'x'));
	PeFixture::put(pe.data, pe.data.size() - 5, std::string("last"));
	return Binary(PeImage::parse(pe.build()));
}

void visits_every_text_once() {
	const Binary binary = two_pages_of_texts();
	// The longest text is the last 4096 characters of a longer run.
	const Texts expected = {{kData, "first"},
	                        {kData + 9, "three"},
	                        {kData + 22, "after"},
	                        {kData + 100 + 5000 - 4096, std::string(4096, 'x')},
	                        {kData + 2 * PeFixture::kPage - 5, "last"}};
	CHECK(texts_in_data(binary, 4) == expected);
	// Shorter ones count with a smaller minimum.
	const Texts short_ones = texts_in_data(binary, 1);
	CHECK_EQ(short_ones.size(), expected.size() + 1);
	CHECK(short_ones.size() > 1 && short_ones[1] == std::make_pair(kData + 6, std::string("ab")));
}

void a_run_that_the_range_ends_is_no_text() {
	PeFixture pe;
	PeFixture::put(pe.data, 0, std::string("kept"));
	const std::string tail = "tail";
	std::copy(tail.begin(), tail.end(), pe.data.end() - 4);
	const Binary binary(PeImage::parse(pe.build()));
	const Texts expected = {{kData, "kept"}};
	CHECK(texts_in_data(binary, 4) == expected);
	CHECK(!binary.string_at(kData + PeFixture::kPage - 4, 4));
}

void stops_when_told_to() {
	const Binary binary = two_pages_of_texts();
	std::size_t visited = 0;
	binary.for_each_text(4, [&](std::uint64_t address, const std::string &) {
		visited += address >= kData ? 1 : 0;
		return address < kData;
	});
	CHECK_EQ(visited, std::size_t{1});
}

} // namespace

int main() {
	RUN_TEST(visits_every_text_once);
	RUN_TEST(a_run_that_the_range_ends_is_no_text);
	RUN_TEST(stops_when_told_to);
	return gdr_test::exit_code();
}
