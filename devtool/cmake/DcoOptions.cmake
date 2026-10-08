# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
#
# Build options and the interface targets every DCO target links:
#   dco::warnings      strict warnings (-Werror by default)
#   dco::build         sanitizers, coverage, hardening, fuzz instrumentation
#   dco::restricted    the library language subset: no exceptions, no RTTI

set(DCO_SANITIZERS "" CACHE STRING
    "Semicolon list of clang sanitizers: address;undefined;memory;thread")
option(DCO_COVERAGE "Clang source-based coverage with MC/DC" OFF)
option(DCO_HARDENED "Hardening flags for delivery builds" OFF)
option(DCO_LTO "Link-time optimization" OFF)
option(DCO_WERROR "Treat warnings as errors" ON)
option(DCO_CLANG_TIDY "Run clang-tidy on every compile (profile in .clang-tidy)" OFF)
option(DCO_GCC_ANALYZER "GCC -fanalyzer (needs GCC 13+)" OFF)
option(DCO_CPPCHECK "Run cppcheck on every compile" OFF)
set(DCO_FUZZ_ENGINE "replay" CACHE STRING
    "Fuzz harness driver: libfuzzer | afl | replay")
set_property(CACHE DCO_FUZZ_ENGINE PROPERTY STRINGS libfuzzer afl replay)

if(NOT DCO_FUZZ_ENGINE MATCHES "^(libfuzzer|afl|replay)$")
    message(FATAL_ERROR "DCO_FUZZ_ENGINE must be libfuzzer, afl or replay")
endif()
if((DCO_SANITIZERS OR DCO_COVERAGE) AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "Sanitizers and coverage need Clang (CMAKE_CXX_COMPILER_ID=${CMAKE_CXX_COMPILER_ID})")
endif()

# Static analysis ------------------------------------------------------------
if(DCO_CLANG_TIDY)
    find_program(DCO_CLANG_TIDY_EXE NAMES clang-tidy-19 clang-tidy REQUIRED)
    set(CMAKE_CXX_CLANG_TIDY "${DCO_CLANG_TIDY_EXE}" --quiet)
endif()
if(DCO_CPPCHECK)
    find_program(DCO_CPPCHECK_EXE NAMES cppcheck REQUIRED)
    set(CMAKE_CXX_CPPCHECK "${DCO_CPPCHECK_EXE}" --quiet --std=c++23
        --enable=warning,style,performance,portability --inline-suppr
        --suppress=missingIncludeSystem --error-exitcode=1)
endif()

if(DCO_GCC_ANALYZER)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        message(FATAL_ERROR "DCO_GCC_ANALYZER needs GCC")
    endif()
    add_compile_options(-fanalyzer -Wno-analyzer-null-dereference)
endif()

# Warnings -------------------------------------------------------------------
add_library(dco_warnings INTERFACE)
add_library(dco::warnings ALIAS dco_warnings)
target_compile_options(dco_warnings INTERFACE
    -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
    -Wcast-qual -Wold-style-cast -Wundef -Wdouble-promotion -Wformat=2
    -Wnon-virtual-dtor -Woverloaded-virtual -Wnull-dereference
    -Wimplicit-fallthrough -Wmissing-declarations)
if(DCO_WERROR)
    target_compile_options(dco_warnings INTERFACE -Werror)
endif()

# Build modes ----------------------------------------------------------------
add_library(dco_build INTERFACE)
add_library(dco::build ALIAS dco_build)

if(DCO_SANITIZERS)
    list(JOIN DCO_SANITIZERS "," _san)
    target_compile_options(dco_build INTERFACE
        -fsanitize=${_san} -fno-sanitize-recover=all -fno-omit-frame-pointer)
    target_link_options(dco_build INTERFACE -fsanitize=${_san})
    if(DCO_SANITIZERS MATCHES "memory")
        target_compile_options(dco_build INTERFACE -fsanitize-memory-track-origins=2)
    endif()
endif()

if(DCO_COVERAGE)
    # Source-based coverage with MC/DC (Clang 18+). Keep it at -O0 so the
    # coverage map stays faithful to the source.
    # By convention asserts are left out of the branch coverage: they only abort on a contract
    # violation and are checked in the sanitizer builds that run the same cases. NDEBUG removes
    # them here, so asserts must never have side effects.
    target_compile_options(dco_build INTERFACE
        -fprofile-instr-generate -fcoverage-mapping -fcoverage-mcdc -O0 -g -DNDEBUG)
    target_link_options(dco_build INTERFACE -fprofile-instr-generate)
endif()

if(DCO_HARDENED)
    target_compile_options(dco_build INTERFACE
        -D_FORTIFY_SOURCE=3 -D_GLIBCXX_ASSERTIONS -fstack-protector-strong
        -fstack-clash-protection -fcf-protection=full -fPIE)
    target_link_options(dco_build INTERFACE -pie -Wl,-z,relro,-z,now)
endif()

if(DCO_LTO)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
endif()

if(DCO_FUZZ_ENGINE STREQUAL "libfuzzer")
    target_compile_options(dco_build INTERFACE -fsanitize=fuzzer-no-link)
endif()

# Library language subset ----------------------------------------------------
add_library(dco_restricted INTERFACE)
add_library(dco::restricted ALIAS dco_restricted)
target_compile_options(dco_restricted INTERFACE -fno-exceptions -fno-rtti)
