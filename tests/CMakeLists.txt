# Copyright 2026 ETF2L Contributors, davenonymous
#
# One test executable per library module, run by ctest; see check.hpp.

function(gdr_add_test module)
	add_executable(${module}_test ${module}_test.cpp)
	target_link_libraries(${module}_test PRIVATE gamedata_recipes)
	target_compile_options(${module}_test PRIVATE -Wall -Wextra)
	add_test(NAME ${module} COMMAND ${module}_test)
endfunction()

gdr_add_test(check)
gdr_add_test(disassembly)
gdr_add_test(files)
gdr_add_test(gamedata)
gdr_add_test(offsets)
gdr_add_test(overrides)
gdr_add_test(pattern)
gdr_add_test(platform)
gdr_add_test(recipes)

# The overrides test computes a value from a binary of its own, built for
# the host.
add_library(overrides_test_binary SHARED overrides_test_binary.cpp)
target_compile_definitions(overrides_test PRIVATE GDR_TEST_BINARY="$<TARGET_FILE:overrides_test_binary>")
add_dependencies(overrides_test overrides_test_binary)

# gamedata-check's report, which lives with the command line tool.
add_executable(report_test report_test.cpp)
target_link_libraries(report_test PRIVATE gamedata_check_report)
target_compile_options(report_test PRIVATE -Wall -Wextra)
add_test(NAME report COMMAND report_test)
