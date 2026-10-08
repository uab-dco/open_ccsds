# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
#
#   dco_add_fuzzer(<name> SOURCES <files...> [LINK <targets...>] [CORPUS <dir>])
#
# A fuzz harness is one LLVMFuzzerTestOneInput function. DCO_FUZZ_ENGINE picks
# the driver:
#   libfuzzer  fuzzer binary linked with -fsanitize=fuzzer
#   afl        same source, built with afl-clang-fast++ (it supplies the driver
#              when -fsanitize=fuzzer is given)
#   replay     plain main that feeds files and directories to the harness; used
#              for coverage, valgrind and corpus regression tests

include_guard(GLOBAL)

function(dco_add_fuzzer name)
    cmake_parse_arguments(ARG "" "CORPUS" "SOURCES;LINK" ${ARGN})
    add_executable(${name} ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE dco::warnings dco::build devtool ${ARG_LINK})
    if(DCO_FUZZ_ENGINE STREQUAL "replay")
        target_link_libraries(${name} PRIVATE dco_fuzz_replay)
        if(ARG_CORPUS AND IS_DIRECTORY "${ARG_CORPUS}")
            add_test(NAME fuzz_replay_${name} COMMAND ${name} "${ARG_CORPUS}")
            set_tests_properties(fuzz_replay_${name} PROPERTIES LABELS "fuzz-replay")
        endif()
    else()
        target_compile_options(${name} PRIVATE -fsanitize=fuzzer)
        target_link_options(${name} PRIVATE -fsanitize=fuzzer)
    endif()
endfunction()

# dco_add_tool(<name> SOURCES <files...> [LINK <targets...>])
#
# A command-line binary of a standard (compressor, decompressor, header tool,
# ...). Each standard may define as many as it needs, one source file each in
# <standard>/main/. Tools are the I/O edge of the library, so the STL is allowed
# there; the library they link keeps the restricted language subset.
function(dco_add_tool name)
    cmake_parse_arguments(ARG "" "" "SOURCES;LINK" ${ARGN})
    add_executable(${name} ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE dco::warnings dco::build ${ARG_LINK})
endfunction()
