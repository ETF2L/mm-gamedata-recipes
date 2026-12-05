// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/disassembly.hpp"

#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"

using namespace gamedata_recipes;

namespace {

FunctionListing three_instructions() {
	return FunctionListing("f", 0x1000,
	                       {{0, 1, "push ebp", {}},
	                        {1, 3, "mov eax, [ecx+0x10]", {{2, 0x10}}},
	                        {4, 1, "ret", {}}});
}

void joins_the_instructions_into_lines() {
	const FunctionListing listing = three_instructions();
	CHECK_EQ(listing.function(), std::string("f"));
	CHECK_EQ(listing.text(), std::string("push ebp\nmov eax, [ecx+0x10]\nret\n"));
	CHECK_EQ(listing.size(), 5u);
	CHECK_EQ(listing.instructions().size(), 3u);
}

void finds_the_instruction_of_a_text_offset() {
	const FunctionListing listing = three_instructions();
	CHECK_EQ(listing.instruction_at(0).position, 0u);
	CHECK_EQ(listing.instruction_at(listing.text().find("0x10")).position, 1u);
	// The newline belongs to its instruction's line.
	CHECK_EQ(listing.instruction_at(listing.text().find("\nret")).position, 1u);
	CHECK_EQ(listing.instruction_at(listing.text().size() - 1).position, 4u);
	CHECK_THROWS(listing.instruction_at(listing.text().size()), std::out_of_range, "outside the listing of f");
}

void tells_instruction_boundaries() {
	const FunctionListing listing = three_instructions();
	CHECK(listing.is_instruction_boundary(0));
	CHECK(listing.is_instruction_boundary(4));
	CHECK(listing.is_instruction_boundary(5)); // the function's end
	CHECK(!listing.is_instruction_boundary(2));
	CHECK(!listing.is_instruction_boundary(6));
}

void prints_lines_with_their_addresses() {
	const std::vector<std::string> expected = {"1000  push ebp", "1001  mov eax, [ecx+0x10]", "1004  ret"};
	CHECK(three_instructions().printable_lines() == expected);
}

void refuses_instructions_with_a_gap() {
	CHECK_THROWS(FunctionListing("f", 0, {{0, 1, "nop", {}}, {2, 1, "ret", {}}}), std::invalid_argument,
	             "the instruction at 2 of f does not follow the one before, which ends at 1");
}

} // namespace

int main() {
	RUN_TEST(joins_the_instructions_into_lines);
	RUN_TEST(finds_the_instruction_of_a_text_offset);
	RUN_TEST(tells_instruction_boundaries);
	RUN_TEST(prints_lines_with_their_addresses);
	RUN_TEST(refuses_instructions_with_a_gap);
	return gdr_test::exit_code();
}
