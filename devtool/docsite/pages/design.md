# Design

openCCSDS is written for high-level synthesis (HLS), and also for people: to be read, and to be
extended in your own projects and research. Each standard has a C++17 core for hardware, under a
C++23 software library. See [Reuse and extend](usage.md).

## A core for high-level synthesis

| Layer | Language | Contents |
|---|---|---|
| Software library | C++23 | A small interface that returns errors as values; thin command-line tools |
| HLS core | C++17 | No heap, recursion, exceptions, virtual calls or system calls; bounded loops; memory provided by the caller |

The restrictions keep the core close to what a hardware description or an HLS flow can take.
Every function that implements a behavior of a standard carries a tag with its clause.

## Based on the published standards

- Each implementation is based on the Blue Book of its standard and, where used, its Green Book.
- The published test vectors are added once the implementation is complete.

## Reproducible builds

Builds and tests run in a container whose toolchain (Debian, Clang, GCC, CMake, Valgrind, cppcheck,
AFL++) is pinned to fixed package snapshots. Warnings are errors.

## Experience and development

openCCSDS is based on a decade of experience developing implementations of these standards by hand.
Its code, tests and documentation have been written by artificial intelligence agents under human
direction, following the instructions on development, testing and hardware compatibility that are
part of the repository.
