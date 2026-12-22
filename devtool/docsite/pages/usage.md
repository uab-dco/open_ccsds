# Use in your project

- Header-only C++23 libraries, one CMake target per standard
- Add the repository with `add_subdirectory` and link the target you need
- In this section: [examples per standard](examples.md), [shared bit I/O](reuse-bitio.md),
  [an HLS core on its own](reuse-core.md) and [a new project](new-project.md)

## CMake

`CMakeLists.txt` of your project:

```cmake
cmake_minimum_required(VERSION 3.25)
project(my_app LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# A clone or submodule of openCCSDS. EXCLUDE_FROM_ALL: build only what you link.
add_subdirectory(${OPENCCSDS_DIR} open_ccsds EXCLUDE_FROM_ALL)

add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE dco::ccsds121x0b3)
```

Build and run:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release -DOPENCCSDS_DIR=/path/to/open_ccsds
cmake --build build
./build/my_app
```

## Targets

| Target | Header | Namespace |
|---|---|---|
| `dco::ccsds121x0b3` | `<ccsds121x0b3/ccsds121.hpp>` | `ccsds121` |
| `dco::ccsds122x0b2` | `<ccsds122x0b2/ccsds122.hpp>` | `ccsds122` |
| `dco::ccsds122x1b1` | `<ccsds122x1b1/ccsds122x1.hpp>` | `ccsds122x1` |
| `dco::ccsds123x0b2` | `<ccsds123x0b2/ccsds123.hpp>` | `ccsds123` |
| `dco::ccsds124x0b1` | `<ccsds124x0b1/ccsds124.hpp>` | `ccsds124` |

## What your code must accept

- C++23 (tested with Clang 19 and GCC 14)
- The targets add `-fno-exceptions -fno-rtti` to whatever links them: no `throw`, `try`,
  `dynamic_cast` or `typeid` there
- If you need those, call the codec from a small library of your own that links the target
  `PRIVATE`
- Errors are returned as `std::expected`: test it, then use `*` and `->`
- The libraries do not allocate: you provide every buffer (`std::vector` below)
