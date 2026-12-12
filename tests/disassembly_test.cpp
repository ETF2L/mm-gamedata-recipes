// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/disassembly.hpp"

#include <algorithm>
#include <regex>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"
#include "gamedata_recipes/recipes.hpp"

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

// On 64-bit, an operand relative to the instruction shows the address it
// leads to, and that address is the number "operand" recipes look for: the
// position of the displacement that encodes it.
void finds_the_operand_of_a_rip_relative_address() {
	const ElfImage image = ElfImage::read_file(GDR_TEST_BINARY);
	// A memory operand without a register shows a number where nothing has
	// a name. In 64-bit code it is relative to the instruction and the
	// listing shows the address it leads to; in the 32-bit tree it is the
	// absolute address the instruction holds. Either way "operand" finds the
	// bytes of the instruction that hold it.
	const std::regex rip_relative("\\[(0x[0-9a-f]+)\\]");
	std::size_t found = 0;
	for (const auto &[name, symbol] : image.symbols()) {
		if (!symbol.is_function || symbol.size == 0) {
			continue;
		}
		const FunctionListing listing = FunctionListing::disassemble(image, name);
		const auto &instructions = listing.instructions();
		std::smatch match;
		const auto first = std::find_if(instructions.begin(), instructions.end(), [&](const Instruction &instruction) {
			return std::regex_search(instruction.text, match, rip_relative);
		});
		if (first == instructions.end()) {
			continue;
		}
		// The first operand of that address in the function.
		const MemberStep step{name, Pattern::compile("\\[(" + match[1].str() + ")\\]"), 1, 0,
		                      MemberStep::Value::Operand};
		CHECK(!first->numbers.empty());
		CHECK_EQ(first->numbers.front().value, std::stol(match[1].str(), nullptr, 16));
		CHECK_EQ(evaluate_member(step, listing), static_cast<long>(first->position + first->numbers.front().offset));
		++found;
	}
	CHECK(found > 0);
}

} // namespace

int main() {
	RUN_TEST(joins_the_instructions_into_lines);
	RUN_TEST(finds_the_instruction_of_a_text_offset);
	RUN_TEST(tells_instruction_boundaries);
	RUN_TEST(prints_lines_with_their_addresses);
	RUN_TEST(refuses_instructions_with_a_gap);
	RUN_TEST(finds_the_operand_of_a_rip_relative_address);
	return gdr_test::exit_code();
}
