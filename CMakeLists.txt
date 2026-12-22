# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
cmake_minimum_required(VERSION 3.25)
# The version is the first line of the file VERSION: MAJOR.MINOR.PATCH on a completed version,
# MAJOR.MINOR.PATCH-devN on the development branch. CMake takes only the numeric part.
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/VERSION" OPENCCSDS_VERSION LIMIT_COUNT 1)
string(REGEX MATCH "^[0-9]+\\.[0-9]+\\.[0-9]+" OPENCCSDS_VERSION_NUMBER "${OPENCCSDS_VERSION}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/VERSION")
project(open_ccsds VERSION ${OPENCCSDS_VERSION_NUMBER} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/devtool/cmake")
include(DcoOptions)
include(DcoTesting)
include(DcoProject)

enable_testing()

# Projects are built from their directory layout (see devtool/cmake/DcoProject.cmake). devtool
# comes first: its own CMakeLists.txt defines the replay driver the fuzz harnesses link.
dco_add_project(devtool)
dco_add_project(common)
dco_add_project(ccsds123x0b2 DEPENDS common)
dco_add_project(ccsds124x0b1 DEPENDS common)
dco_add_project(ccsds121x0b3 DEPENDS common)
dco_add_project(ccsds122x0b2 DEPENDS common)
dco_add_project(ccsds122x1b1 DEPENDS common ccsds122x0b2)
