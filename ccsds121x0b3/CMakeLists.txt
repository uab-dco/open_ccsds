# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
#
# Special cases of ccsds121x0b3; everything else is built from the layout (see
# devtool/cmake/DcoProject.cmake).
#
# The hardware-ready core is C++17. Each main/cxx17_check_<module>.cpp includes the core headers of
# a module and is compiled as strict C++17 (the extensions are off for the whole repository), then
# run as a test.

file(GLOB cxx17_checks CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/main/cxx17_check_*.cpp")
foreach(source IN LISTS cxx17_checks)
    get_filename_component(stem "${source}" NAME_WE)
    set_target_properties(ccsds121x0b3_${stem} PROPERTIES CXX_STANDARD 17)
    add_test(NAME ccsds121x0b3_${stem} COMMAND ccsds121x0b3_${stem})
endforeach()

# The command-line tools are tested as programs by a CMake script, which needs nothing beyond
# CMake. Fuzzing builds have no ctest tests.
if(DCO_FUZZ_ENGINE STREQUAL "replay")
    add_test(NAME ccsds121x0b3_tools
             COMMAND ${CMAKE_COMMAND}
                     -DCOMPRESS=$<TARGET_FILE:ccsds121x0b3_compress>
                     -DDECOMPRESS=$<TARGET_FILE:ccsds121x0b3_decompress>
                     -DWORK=${CMAKE_CURRENT_BINARY_DIR}/tools_test
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/main/tools_test.cmake")
endif()

# The replay driver only checks the properties of a harness. This test also compares the output of
# the harnesses with the expected outputs under sample/out/. Fuzzing builds have no ctest tests.
if(DCO_FUZZ_ENGINE STREQUAL "replay")
    add_test(NAME ccsds121x0b3_expected
             COMMAND ccsds121x0b3_check_expected "${CMAKE_CURRENT_SOURCE_DIR}/sample")
    # The round trip also runs over the cases of the coder, and the coder over those of the round
    # trip, which have the same input format.
    add_test(NAME ccsds121x0b3_roundtrip_on_encoder_cases
             COMMAND ccsds121x0b3_fuzz_roundtrip
                     "${CMAKE_CURRENT_SOURCE_DIR}/sample/in/fuzz_encoder/manual")
    add_test(NAME ccsds121x0b3_encoder_on_roundtrip_cases
             COMMAND ccsds121x0b3_fuzz_encoder
                     "${CMAKE_CURRENT_SOURCE_DIR}/sample/in/fuzz_roundtrip/manual")
endif()

# The verification run over external vectors (main/verify_samples.cpp), one test per set. The
# vectors are not in the repository; they are read from sample/private, and
# a set that is absent is skipped. Fuzzing builds have no ctest tests.
if(DCO_FUZZ_ENGINE STREQUAL "replay")
    foreach(set IN ITEMS b2 test4 test5 test6)
        add_test(NAME ccsds121x0b3_samples_${set}
                 COMMAND ccsds121x0b3_verify_samples
                         "${CMAKE_CURRENT_SOURCE_DIR}/sample/private" ${set})
        set_tests_properties(ccsds121x0b3_samples_${set}
                             PROPERTIES SKIP_RETURN_CODE 77 LABELS "samples" TIMEOUT 7200)
    endforeach()
    # The tool itself, on synthetic vectors made with the reference model (no external files).
    add_test(NAME ccsds121x0b3_verify_samples_selftest
             COMMAND ${CMAKE_COMMAND}
                     -DVERIFY=$<TARGET_FILE:ccsds121x0b3_verify_samples>
                     -DSAMPLE=${CMAKE_CURRENT_SOURCE_DIR}/sample
                     -DWORK=${CMAKE_CURRENT_BINARY_DIR}/verify_samples_selftest
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/main/verify_samples_selftest.cmake")
endif()
