# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
#
# Special cases of ccsds124x0b1; everything else is built from the layout (see
# devtool/cmake/DcoProject.cmake).
#
# The hardware-ready core is C++17. Each main/cxx17_check_<module>.cpp includes the core headers of
# a module and is compiled as strict C++17 (the extensions are off for the whole repository), then
# run as a test.

file(GLOB cxx17_checks CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/main/cxx17_check_*.cpp")
foreach(source IN LISTS cxx17_checks)
    get_filename_component(stem "${source}" NAME_WE)
    set_target_properties(ccsds124x0b1_${stem} PROPERTIES CXX_STANDARD 17)
    add_test(NAME ccsds124x0b1_${stem} COMMAND ccsds124x0b1_${stem})
endforeach()

# The command-line tools are tested as programs by a CMake script, which needs nothing beyond
# CMake. Fuzzing builds have no ctest tests.
if(DCO_FUZZ_ENGINE STREQUAL "replay")
    add_test(NAME ccsds124x0b1_tools
             COMMAND ${CMAKE_COMMAND}
                     -DCOMPRESS=$<TARGET_FILE:ccsds124x0b1_compress>
                     -DDECOMPRESS=$<TARGET_FILE:ccsds124x0b1_decompress>
                     -DWORK=${CMAKE_CURRENT_BINARY_DIR}/tools_test
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/main/tools_test.cmake")

    # The verification run over external vectors (main/verify_samples.cpp), one test per set. The
    # vectors are not in the repository; they are read from sample/private, and
    foreach(set IN ITEMS encoder decode invalid
                         roundtrip_original roundtrip_sequences roundtrip_synthetic)
        add_test(NAME ccsds124x0b1_samples_${set}
                 COMMAND ccsds124x0b1_verify_samples
                         "${CMAKE_CURRENT_SOURCE_DIR}/sample/private" ${set})
        set_tests_properties(ccsds124x0b1_samples_${set}
                             PROPERTIES SKIP_RETURN_CODE 77 LABELS "samples" TIMEOUT 7200)
    endforeach()
endif()

# The cases of the extreme sizes are slow without optimization, mostly because of the reference
# model, so they carry a label of their own: ctest -LE extreme leaves them out of a quick run.
# Optimized builds run them quickly.
if(DCO_FUZZ_ENGINE STREQUAL "replay")
    set_tests_properties(fuzz_replay_ccsds124x0b1_fuzz_extreme
                         DIRECTORY "${PROJECT_SOURCE_DIR}"
                         PROPERTIES LABELS "fuzz-replay;extreme")
endif()

# The replay driver only checks the properties of a harness. This test also compares the output of
# the harnesses with the expected outputs under sample/out/. Fuzzing builds have no ctest tests.
if(DCO_FUZZ_ENGINE STREQUAL "replay")
    add_test(NAME ccsds124x0b1_expected
             COMMAND ccsds124x0b1_check_expected "${CMAKE_CURRENT_SOURCE_DIR}/sample")
    # The comparison with the reference model, the round trip and the round trip of the library
    # also run over the cases of the compressor, which have the same input format.
    foreach(harness IN ITEMS encoder_reference roundtrip tools_roundtrip)
        add_test(NAME ccsds124x0b1_${harness}_on_encoder_cases
                 COMMAND ccsds124x0b1_fuzz_${harness}
                         "${CMAKE_CURRENT_SOURCE_DIR}/sample/in/fuzz_encoder/manual")
    endforeach()
endif()
