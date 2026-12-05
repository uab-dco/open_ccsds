# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
#
# Special cases of ccsds122x1b1; everything else is built from the layout (see
# devtool/cmake/DcoProject.cmake).
#
# The hardware-ready core is C++17. Each main/cxx17_check_<module>.cpp includes the core headers of
# a module and is compiled as strict C++17 (the extensions are off for the whole repository), then
# run as a test.

file(GLOB cxx17_checks CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/main/cxx17_check_*.cpp")
foreach(source IN LISTS cxx17_checks)
    get_filename_component(stem "${source}" NAME_WE)
    set_target_properties(ccsds122x1b1_${stem} PROPERTIES CXX_STANDARD 17)
    add_test(NAME ccsds122x1b1_${stem} COMMAND ccsds122x1b1_${stem})
endforeach()

# The replay driver only checks the properties of a harness. This test also compares the output of
# the harnesses with the expected outputs under sample/out/. Fuzzing builds have no ctest tests.
if(DCO_FUZZ_ENGINE STREQUAL "replay")
    add_test(NAME ccsds122x1b1_expected
             COMMAND ccsds122x1b1_check_expected "${CMAKE_CURRENT_SOURCE_DIR}/sample")
endif()

# The command-line tools are tested as programs by a CMake script, which needs nothing beyond
# CMake. Fuzzing builds have no ctest tests.
if(DCO_FUZZ_ENGINE STREQUAL "replay")
    add_test(NAME ccsds122x1b1_tools
             COMMAND ${CMAKE_COMMAND}
                     -DCOMPRESS=$<TARGET_FILE:ccsds122x1b1_compress>
                     -DDECOMPRESS=$<TARGET_FILE:ccsds122x1b1_decompress>
                     -DWORK=${CMAKE_CURRENT_BINARY_DIR}/tools_test
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/main/tools_test.cmake")
endif()

# The verification run over external reference tables (main/verify_tables.cpp). The tables
# are not in the repository; they are read from sample/private/lut, and the
# test is skipped (status 77) when that folder is absent. Fuzzing builds have no ctest tests.
if(DCO_FUZZ_ENGINE STREQUAL "replay")
    add_test(NAME ccsds122x1b1_samples_tables
             COMMAND ccsds122x1b1_verify_tables "${CMAKE_CURRENT_SOURCE_DIR}/sample/private/lut")
    set_tests_properties(ccsds122x1b1_samples_tables
                         PROPERTIES SKIP_RETURN_CODE 77 LABELS "samples" TIMEOUT 7200)
    # The tool itself, on synthetic tables made with the reference model (no external files).
    add_test(NAME ccsds122x1b1_verify_tables_selftest
             COMMAND ${CMAKE_COMMAND}
                     -DVERIFY=$<TARGET_FILE:ccsds122x1b1_verify_tables>
                     -DSAMPLE=${CMAKE_CURRENT_SOURCE_DIR}/sample
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/main/verify_tables_selftest.cmake")
endif()

# GCC 14 -fanalyzer reports a use of an uninitialized value inside libstdc++ string concatenation
# (operator+ of a literal and a std::string), a false positive. Harnesses and tools are test code
# and build text freely, so the finding is switched off for them; the core, which the check
# main/cxx17_check_*.cpp compile, keeps every analyzer finding.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    file(GLOB test_code CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/fuzz/fuzz_*.cpp"
         "${CMAKE_CURRENT_SOURCE_DIR}/main/*.cpp")
    foreach(source IN LISTS test_code)
        get_filename_component(stem "${source}" NAME_WE)
        if(NOT stem MATCHES "^cxx17_check_")
            target_compile_options(ccsds122x1b1_${stem} PRIVATE
                                   -Wno-analyzer-use-of-uninitialized-value)
        endif()
    endforeach()
endif()
