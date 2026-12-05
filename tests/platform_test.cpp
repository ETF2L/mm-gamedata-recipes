// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/platform.hpp"

#include <string>

#include "check.hpp"

using namespace gamedata_recipes;

namespace {

void platform_keys_parse_back() {
	for (const Platform platform : {Platform::Linux, Platform::Linux64}) {
		CHECK(parse_platform(platform_key(platform)) == platform);
	}
	CHECK_EQ(std::string(platform_key(Platform::Linux64)), std::string("linux64"));
	CHECK(!parse_platform("windows"));
}

void library_keys_parse_back() {
	for (const Library library : {Library::Engine, Library::Server}) {
		CHECK(parse_library(library_key(library)) == library);
	}
	CHECK_EQ(std::string(library_key(Library::Server)), std::string("server"));
	CHECK(!parse_library("client"));
}

} // namespace

int main() {
	RUN_TEST(platform_keys_parse_back);
	RUN_TEST(library_keys_parse_back);
	return gdr_test::exit_code();
}
