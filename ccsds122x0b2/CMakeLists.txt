# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
#
# Special cases of ccsds122x0b2; everything else is built from the layout (see
# devtool/cmake/DcoProject.cmake).
#
# The hardware-ready core is C++17. Each main/cxx17_check_<module>.cpp includes the core headers of
# a module and is compiled as strict C++17 (the extensions are off for the whole repository), then
# run as a test.

file(GLOB cxx17_checks CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/main/cxx17_check_*.cpp")
foreach(source IN LISTS cxx17_checks)
    get_filename_component(stem "${source}" NAME_WE)
    set_target_properties(ccsds122x0b2_${stem} PROPERTIES CXX_STANDARD 17)
    add_test(NAME ccsds122x0b2_${stem} COMMAND ccsds122x0b2_${stem})
endforeach()

# The command-line tools are tested as programs by a CMake script, which needs nothing beyond
# CMake. Fuzzing builds have no ctest tests.
if(DCO_FUZZ_ENGINE STREQUAL "replay")
    add_test(NAME ccsds122x0b2_tools
             COMMAND ${CMAKE_COMMAND}
                     -DCOMPRESS=$<TARGET_FILE:ccsds122x0b2_compress>
                     -DDECOMPRESS=$<TARGET_FILE:ccsds122x0b2_decompress>
                     -DWORK=${CMAKE_CURRENT_BINARY_DIR}/tools_test
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/main/tools_test.cmake")
endif()

# The replay driver only checks the properties of a harness. This test also compares the output of
# the harnesses with the expected outputs under sample/out/. Fuzzing builds have no ctest tests.
if(DCO_FUZZ_ENGINE STREQUAL "replay")
    add_test(NAME ccsds122x0b2_expected
             COMMAND ccsds122x0b2_check_expected "${CMAKE_CURRENT_SOURCE_DIR}/sample")
endif()

# The verification run over external vectors (main/verify_samples.cpp), one test per set. The
# vectors are not in the repository; they are read from sample/private, and
# a set that is absent is skipped. Fuzzing builds have no ctest tests.
if(DCO_FUZZ_ENGINE STREQUAL "replay")
    foreach(set IN ITEMS OutputByte Output2Byte)
        add_test(NAME ccsds122x0b2_samples_${set}
                 COMMAND ccsds122x0b2_verify_samples
                         "${CMAKE_CURRENT_SOURCE_DIR}/sample/private" ${set})
        set_tests_properties(ccsds122x0b2_samples_${set}
                             PROPERTIES SKIP_RETURN_CODE 77 LABELS "samples" TIMEOUT 7200)
    endforeach()
    # The tool itself, on synthetic vectors made with the reference model (no external files).
    add_test(NAME ccsds122x0b2_verify_samples_selftest
             COMMAND ${CMAKE_COMMAND}
                     -DVERIFY=$<TARGET_FILE:ccsds122x0b2_verify_samples>
                     -DSAMPLE=${CMAKE_CURRENT_SOURCE_DIR}/sample
                     -DWORK=${CMAKE_CURRENT_BINARY_DIR}/verify_samples_selftest
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/main/verify_samples_selftest.cmake")
endif()

# The extreme sizes: the cases of the kinds that take minutes and hundreds of
# megabytes are kept in sample/in/fuzz_extremes_heavy, outside the replay of the harness, and run by
# their own label. Off by default so that the ctest of a preset stays quick:
#   cmake --preset bin-fast -DDCO_EXTREME_TESTS=ON && ctest --preset bin-fast -L extreme
option(DCO_EXTREME_TESTS "Run the extreme size cases of ccsds122x0b2 (label extreme)" OFF)
if(DCO_EXTREME_TESTS AND DCO_FUZZ_ENGINE STREQUAL "replay")
    add_test(NAME ccsds122x0b2_extremes
             COMMAND ccsds122x0b2_fuzz_extremes
                     "${CMAKE_CURRENT_SOURCE_DIR}/sample/in/fuzz_extremes_heavy/manual")
    set_tests_properties(ccsds122x0b2_extremes PROPERTIES LABELS "extreme" TIMEOUT 7200
                          ENVIRONMENT "CCSDS122_EXTREME=1")
endif()
