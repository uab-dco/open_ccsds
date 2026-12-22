# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
#
# The libraries, executables and harnesses of common come from its layout (dco_add_project in the
# root CMakeLists.txt). This file only guards the boundary of the hardware-ready part, src/hw/:
#
#   1. at configure time, a header of src/hw/ may include only other headers of src/hw/ and the
#      standard headers listed below, so it cannot depend on the software part;
#   2. the target common_hw_cxx17, built by default in every preset, compiles every header of
#      src/hw/ on its own, and the instantiations of hw_check/instantiate.cpp, strictly as C++17,
#      with an include directory that holds src/hw/ and nothing else of common.

set(hw_dir "${CMAKE_CURRENT_SOURCE_DIR}/src/hw")
set(hw_allowed_standard_headers cassert cstdint)

file(GLOB hw_headers CONFIGURE_DEPENDS RELATIVE "${hw_dir}" "${hw_dir}/*")

set(hw_include_root "${CMAKE_CURRENT_BINARY_DIR}/hw_include")
file(MAKE_DIRECTORY "${hw_include_root}/common")
file(RELATIVE_PATH hw_relative "${hw_include_root}/common" "${hw_dir}")
if(WIN32)
    # Links to directories are not reliable on Windows: the headers are copied.
    set(hw_link_result 1)
else()
    file(CREATE_LINK "${hw_relative}" "${hw_include_root}/common/hw" SYMBOLIC RESULT hw_link_result)
endif()
if(NOT hw_link_result EQUAL 0)
    if(NOT WIN32)
        message(WARNING "Cannot link ${hw_include_root}/common/hw (${hw_link_result}); copying the "
                        "headers. Run cmake again after editing them.")
    endif()
    file(COPY "${hw_dir}/" DESTINATION "${hw_include_root}/common/hw")
endif()

set(hw_sources "${CMAKE_CURRENT_SOURCE_DIR}/hw_check/instantiate.cpp")
foreach(header IN LISTS hw_headers)
    # Only headers belong here, flat: a subfolder or another file would escape both checks.
    if(IS_DIRECTORY "${hw_dir}/${header}" OR NOT header MATCHES "^[a-z0-9_]+\\.hpp$")
        message(FATAL_ERROR "common/src/hw/ holds only headers, without subfolders: ${header}")
    endif()

    # Boundary check; editing a header runs configure, and so this check, again.
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${hw_dir}/${header}")
    file(STRINGS "${hw_dir}/${header}" includes REGEX "^[ \t]*#[ \t]*include")
    foreach(line IN LISTS includes)
        set(allowed FALSE)
        if(line MATCHES "^#include <common/hw/[a-z0-9_]+\\.hpp>")
            set(allowed TRUE)
        elseif(line MATCHES "^#include <([a-z0-9_]+)>")
            if(CMAKE_MATCH_1 IN_LIST hw_allowed_standard_headers)
                set(allowed TRUE)
            endif()
        endif()
        if(NOT allowed)
            message(FATAL_ERROR "common/src/hw/${header} is hardware-ready and may not have: "
                                "${line}\nSee common/CLAUDE.md.")
        endif()
    endforeach()

    get_filename_component(stem "${header}" NAME_WE)
    set(alone "${CMAKE_CURRENT_BINARY_DIR}/hw_check/${stem}_alone.cpp")
    file(CONFIGURE OUTPUT "${alone}" CONTENT "#include <common/hw/${header}>\n" @ONLY)
    list(APPEND hw_sources "${alone}")
endforeach()

add_library(common_hw_cxx17 OBJECT ${hw_sources})
set_target_properties(common_hw_cxx17 PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON
                                                 CXX_EXTENSIONS OFF)
target_include_directories(common_hw_cxx17 PRIVATE "${hw_include_root}")
target_compile_options(common_hw_cxx17 PRIVATE -pedantic-errors)
target_link_libraries(common_hw_cxx17 PRIVATE dco::warnings dco::build dco::restricted)
