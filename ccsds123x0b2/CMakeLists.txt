# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
#
# Special cases of ccsds123x0b2; everything else is built from the layout (see
# devtool/cmake/DcoProject.cmake).
#
# The hardware-ready core is C++17. Each main/cxx17_check_<module>.cpp includes the core headers of
# a module and is compiled as strict C++17 (the extensions are off for the whole repository), then
# run as a test.

file(GLOB cxx17_checks CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/main/cxx17_check_*.cpp")
foreach(source IN LISTS cxx17_checks)
    get_filename_component(stem "${source}" NAME_WE)
    set_target_properties(ccsds123x0b2_${stem} PROPERTIES CXX_STANDARD 17)
    add_test(NAME ccsds123x0b2_${stem} COMMAND ccsds123x0b2_${stem})
endforeach()

# The command-line tools are tested as programs by a CMake script, which needs nothing beyond
# CMake. Fuzzing builds have no ctest tests.
if(DCO_FUZZ_ENGINE STREQUAL "replay")
    add_test(NAME ccsds123x0b2_tools
             COMMAND ${CMAKE_COMMAND}
                     -DCOMPRESS=$<TARGET_FILE:ccsds123x0b2_compress>
                     -DDECOMPRESS=$<TARGET_FILE:ccsds123x0b2_decompress>
                     -DWORK=${CMAKE_CURRENT_BINARY_DIR}/tools_test
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/main/tools_test.cmake")

    # The verification run over external vectors (main/verify_samples.cpp), one test per set. The
    # vectors are not in the repository (read from sample/private); a set that is absent is skipped.
    foreach(set IN ITEMS Test1 Test2 Test3 20180213 20180302 20180420 20181031)
        add_test(NAME ccsds123x0b2_samples_${set}
                 COMMAND ccsds123x0b2_verify_samples
                         "${CMAKE_CURRENT_SOURCE_DIR}/sample/private" ${set})
        set_tests_properties(ccsds123x0b2_samples_${set}
                             PROPERTIES SKIP_RETURN_CODE 77 LABELS "samples" TIMEOUT 3600)
    endforeach()
endif()
