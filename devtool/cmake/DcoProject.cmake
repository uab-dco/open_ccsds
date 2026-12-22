# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
#
#   dco_add_project(<name> [DEPENDS <projects...>])
#
# Builds a project from its directory layout alone, so no project needs a CMakeLists.txt:
#
#   <name>/src/            header-only library (alias dco::<name>). Its headers are included as
#                          <name>/x.hpp: configure creates <build>/include/<name> as a link to
#                          <name>/src (a copy, with a warning, where links are not possible)
#   <name>/main/<x>.cpp    executable <name>_<x>
#   <name>/fuzz/fuzz_<x>.cpp   fuzz harness <name>_fuzz_<x>, corpus <name>/sample/in/fuzz_<x>/manual
#
# DEPENDS names projects added before this one. A project that needs something special may carry
# its own CMakeLists.txt, which is included last if it exists.

include_guard(GLOBAL)

function(dco_add_project name)
    cmake_parse_arguments(ARG "" "" "DEPENDS" ${ARGN})
    set(dir "${PROJECT_SOURCE_DIR}/${name}")

    add_library(${name} INTERFACE)
    add_library(dco::${name} ALIAS ${name})
    if(IS_DIRECTORY "${dir}/src")
        # In the build folder of this repository, never in that of a project that includes it: the
        # entry is replaced below, so it must be in a place that is ours.
        set(include_root "${PROJECT_BINARY_DIR}/include")
        set(link "${include_root}/${name}")
        file(MAKE_DIRECTORY "${include_root}")
        if(IS_SYMLINK "${link}")
            file(REMOVE "${link}")
        elseif(IS_DIRECTORY "${link}")
            file(REMOVE_RECURSE "${link}")
        endif()
        # Relative target, so the link also resolves outside the container that built it.
        file(RELATIVE_PATH relative_src "${include_root}" "${dir}/src")
        if(WIN32)
            # Links to directories are not reliable on Windows: the headers are copied.
            set(link_result 1)
        else()
            file(CREATE_LINK "${relative_src}" "${link}" SYMBOLIC RESULT link_result)
        endif()
        if(NOT link_result EQUAL 0)
            if(NOT WIN32)
                message(WARNING "Cannot link ${link} (${link_result}); copying the headers of "
                                "${name}. Run cmake again after editing them.")
            endif()
            file(COPY "${dir}/src/" DESTINATION "${link}")
        endif()
        target_include_directories(${name} INTERFACE "${include_root}")
    endif()
    target_link_libraries(${name} INTERFACE dco::restricted ${ARG_DEPENDS})

    file(GLOB mains CONFIGURE_DEPENDS "${dir}/main/*.cpp")
    foreach(source IN LISTS mains)
        get_filename_component(stem "${source}" NAME_WE)
        dco_add_tool(${name}_${stem} SOURCES "${source}" LINK ${name})
    endforeach()

    file(GLOB harnesses CONFIGURE_DEPENDS "${dir}/fuzz/fuzz_*.cpp")
    foreach(source IN LISTS harnesses)
        get_filename_component(stem "${source}" NAME_WE)
        dco_add_fuzzer(${name}_${stem}
            SOURCES "${source}"
            LINK ${name}
            CORPUS "${dir}/sample/in/${stem}/manual")
    endforeach()

    if(EXISTS "${dir}/CMakeLists.txt")
        add_subdirectory("${dir}")
    endif()
endfunction()
