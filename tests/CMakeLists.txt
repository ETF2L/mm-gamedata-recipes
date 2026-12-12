# Copyright 2026 ETF2L Contributors, davenonymous
#
# One test executable per library module, run by ctest; see check.hpp.

function(gdr_add_test module)
	add_executable(${module}_test ${module}_test.cpp)
	target_link_libraries(${module}_test PRIVATE gamedata_recipes)
	target_compile_options(${module}_test PRIVATE -Wall -Wextra)
	add_test(NAME ${module} COMMAND ${module}_test)
endfunction()

gdr_add_test(binary)
gdr_add_test(check)
gdr_add_test(check_file)
gdr_add_test(classes)
gdr_add_test(counterparts)
gdr_add_test(disassembly)
gdr_add_test(files)
gdr_add_test(gamedata)
gdr_add_test(listing)
gdr_add_test(offsets)
gdr_add_test(overrides)
gdr_add_test(pairing)
gdr_add_test(pattern)
gdr_add_test(pe)
gdr_add_test(platform)
gdr_add_test(program)
gdr_add_test(recipes)
gdr_add_test(server_binaries)
gdr_add_test(signature)
gdr_add_test(tf2_gamedata)
gdr_add_test(windows_check)
gdr_add_test(windows_proposals)
gdr_add_test(windows_recipes)

# The instruction module is internal: its test reads its header from src/
# and uses Zydis, which that header includes.
gdr_add_test(instruction)
target_include_directories(instruction_test PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(instruction_test PRIVATE Zydis)

# The overrides test computes a value from a binary of its own, built for
# the host.
add_library(overrides_test_binary SHARED overrides_test_binary.cpp)
target_compile_definitions(overrides_test PRIVATE GDR_TEST_BINARY="$<TARGET_FILE:overrides_test_binary>")
add_dependencies(overrides_test overrides_test_binary)

# The arguments of the command line tools, which live with them.
add_executable(arguments_test arguments_test.cpp)
target_link_libraries(arguments_test PRIVATE gamedata_cli_arguments)
target_compile_options(arguments_test PRIVATE -Wall -Wextra)
target_compile_definitions(arguments_test PRIVATE GDR_TEST_BINARY="$<TARGET_FILE:classes_test_binary>")
add_dependencies(arguments_test classes_test_binary)
add_test(NAME arguments COMMAND arguments_test)

# gamedata-check's report, which lives with the command line tool.
add_executable(report_test report_test.cpp)
target_link_libraries(report_test PRIVATE gamedata_check_report)
target_compile_options(report_test PRIVATE -Wall -Wextra)
add_test(NAME report COMMAND report_test)

# The check_file, classes, counterparts, disassembly, listing, pairing,
# server_binaries, windows_check, windows_proposals and windows_recipes tests
# read a Linux binary of their own, built for the host.
add_library(classes_test_binary SHARED classes_test_binary.cpp)
foreach(test check_file classes counterparts disassembly listing pairing server_binaries windows_check
        windows_proposals windows_recipes)
	target_compile_definitions(${test}_test PRIVATE GDR_TEST_BINARY="$<TARGET_FILE:classes_test_binary>")
	add_dependencies(${test}_test classes_test_binary)
endforeach()
