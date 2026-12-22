# CLAUDE.md (ccsds123x0b2)

Read the root `CLAUDE.md` first, then `doc/architecture.md`. This directory implements CCSDS
123.0-B-2 (Blue Book with corrigenda 1 to 3) and uses CCSDS 121.0-B-2 for the block-adaptive
coder. Namespace `ccsds123`; `PascalCase` types, `snake_case` functions.

Rules for this directory:

- Layers (`doc/architecture.md`, section 1): `src/core/` and `src/block_adaptive/` are the
  hardware-ready core in C++17 (no heap, recursion, exceptions, virtual calls, files or system
  calls; bounded loops; caller-provided memory; plain `Status` values). `src/*.hpp` is the C++23
  software library. `main/` holds thin tools, case generators and the C++17 checks. This is the
  one project with subfolders under `src/`: they show which headers are core.
- C++17 in the core means: no `std::span`, `<bit>`, `std::expected`, concepts or designated
  initializers. Each core module has a `main/cxx17_check_<module>.cpp`.
- Every behavior carries an `@req <clause>` tag with the clause of the standard.
- The only source of behavior is the text of the two standards. A choice that the words do not force is documented where it is made.
- Calculations are separate from the processing order and from the storage of neighbors.
- Speed optimizations beyond what is clean and direct are not made: they are described for the maintainer to decide.
- The shared headers that `doc/architecture.md` section 12 marks as architecture are not edited
  in module branches.
