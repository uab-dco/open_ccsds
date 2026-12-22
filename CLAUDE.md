# CLAUDE.md

Standing instructions for the agents that develop, test and maintain this repository. The code,
the tests and the documentation were developed agentically (see the README); this file and the
`CLAUDE.md` of each directory are the instructions that the agents follow.

## What this is

`open_ccsds` is an open-source C++ reimplementation of CCSDS compression standards,
a child project of the DCO (Data Compression Observatory). One directory per standard
(`ccsds121x0b3/`, `ccsds122x0b2/`, `ccsds122x1b1/`, `ccsds123x0b2/`, `ccsds124x0b1/`).
`devtool/` holds the common development tools (build options, test framework, fuzz driver) and
`common/` the code that every standard shares.

Made by the Data Compression Observatory (https://dco.uab.cat/). License: `Apache-2.0 OR BSD-3-Clause`, at the user's option.

## Rules

- The standard is the requirement. Nothing is invented about what it says; where the text is unclear or incomplete and only one clear and logical solution exists, it is implemented and documented.
- No features, presets, tools, dependencies or checks beyond what was asked.
- English, US spelling. No em dash, en dash or single-character ellipsis in any file or commit
  message.


## Language subset (library code)

Priorities, in order: clear logic, verifiability, then performance. A human must be able to
review any path of the code and understand it. Performance work comes after the logic is clear
and tested, and must not obscure it. C++ features are used very selectively: only the ones we
actually need; when in doubt, the plain construct.

Aviation-style restriction (JSF AV / MISRA C++ spirit), C++23:

- No exceptions, no RTTI (enforced by `dco::restricted`: `-fno-exceptions -fno-rtti`).
- No heap after initialization, preferably none at all; static or caller-provided memory
  with sizes known at compile time. Documented exceptions only.
- No `goto`. No recursion. No `volatile` tricks, no `reinterpret_cast` outside I/O edges.
- Replace the STL containers with in-house fixed-capacity types; allowed: `std::array`,
  `std::span`, `<cstdint>`, `<bit>`, `<utility>`, `<limits>`, `constexpr`/`consteval` tables.
  Errors are values, never thrown. Interfaces come at three levels: (1) the public interface of
  a library, minimal in general (for example compress and decompress a file, with a few
  overloads); (2) methods inside classes, protected or internal, used within a module; (3) the
  calls between modules (reading something, verifying something else). DECIDED: between modules
  errors are returned as `std::expected<T, E>` (C++23, `<expected>`, `E` a small `enum class`;
  check with `has_value()`, `*` and `error()`, never `value()`, which aborts under
  `-fno-exceptions`). Performance was checked (Clang 19, `-O2`, `expected<uint32_t, enum>`): same
  code as a plain struct, returned in registers. Nothing here is to be certified, so we do not
  need to be purist: further uses are decided case by case. Hot paths that cannot afford a
  returned error use a sticky state checked once at the end, as the bit reader does (its bit
  counter goes negative past the end and reads return zeros; `overrun()` is derived from the
  position). That pattern is tightly scoped: only inside an object on a measured hot path,
  queried at one point, never global state, and not leaving the object unless absolutely
  necessary. How the public interface (level 1) reports errors is not decided.
- Defensive programming against external input (parsers return errors, never assert). Asserts
  for caller-contract violations, live in all tested builds. Do not mask contract violations
  with runtime checks.
- Headers (`.hpp`) where they make sense: small units, `constexpr`/`consteval` tables, and
  templates for concrete, well-bounded purposes; larger non-template blocks in `.cpp`.
  Coverage and MC/DC must cover header code, per template instantiation.
- Choices fixed at compile time (bit order, byte order, sample type) use `if constexpr`, not a
  `?:` on a constant: the dead arm of a ternary is compiled in every instantiation and llvm-cov
  reports it as an uncovered region.
- Documentation convention: every parameter and every return value of every function is
  documented (Doxygen `@param[in]`, `@param[out]`, `@param[in,out]`, `@return`), including
  preconditions, valid ranges and what each error return means. Enforced once Doxygen is set up
  (undocumented-parameter warnings as errors).
- Dynamic memory, where it is an exception to the static-memory rule: the contract is explicit in
  the documentation (who allocates, who frees, size and its bound, lifetime, what happens on
  failure) and ownership is managed by the language: an RAII owning type, never a naked
  `new`/`delete`/`malloc`/`free` and never a raw owning pointer. Allocate once at initialization,
  never in a hot path. Allocation failure is a returned error (`std::nothrow` or an allocator that
  returns a `std::expected`), not an exception. clang-tidy enforces this (`cppcoreguidelines-owning-memory`,
  `cppcoreguidelines-no-malloc`); ASAN, valgrind and libfiu (allocation-failure paths) test it.
- Tools, CLI edges and tests may use the STL; they are not library code.
- No endianness assumption. Warnings are errors (`dco::warnings`).


## Layout

The root holds one directory per standard, `common/` and `devtool/`, plus the files CMake and git need. Directory
names are singular (`doc`, `sample`, `preset`, `devtool`). Projects have no CMakeLists.txt: the
root CMakeLists.txt registers each with `dco_add_project` and the targets come from the layout
(`src/` is the library, included as `<project>/x.hpp` through a link that configure creates in
`build/<preset>/include/<project>` (a copy, with a warning, where links are impossible); `main/<x>.cpp` an executable, `fuzz/fuzz_<x>.cpp` a harness whose corpus
is `sample/in/fuzz_<x>/manual`); a project may add its own CMakeLists.txt for special cases.

| Path | Contents |
|---|---|
| `ccsds123x0b2/` (and each other standard) | `src/` (headers only, included as `<project>/x.hpp`; internal ones in namespace `<project>::internal`), `main/` (one file per executable), `fuzz/` (harnesses, `dict/`), `sample/` (`in/<harness>/{manual,auto}` inputs, `out/<harness>/` expected outputs, `private/` gitignored), `container/`, `doc/` |
| `common/` | Header-only library shared by every standard: `src/` (bit streams, sample I/O; internal headers `bits.hpp`, `byte_order.hpp`, `contracts.hpp`), `fuzz/` (harnesses and the simple reference models), `sample/in/<harness>/manual/`, `doc/` |
| `devtool/` | Common development tools, shared by every standard: `cmake/` (options, sanitizers, coverage, hardening, test registration), `container/` (base toolchain image), `bin/dco-run`, `preset/`, `src/` (`fuzz.hpp`, replay driver), `doc/` for methodology |
| `.clang-tidy` | static analysis profile |


## Build

All builds and tests run inside containers, so the toolchain versions are known exactly.
`devtool/container/Containerfile` is the toolchain (Debian 13 by digest, apt from a fixed
snapshot, Clang 19, GCC 14, CMake, Ninja, valgrind, cppcheck, AFL++, libfiu; versions are
listed in `/etc/dco-toolchain.txt`). One image, built once, serves every project for building and
testing; a project that one day needs extra tools may add its own Containerfile on top of it.
`devtool/bin/dco-run` is the entry point and uses podman if present, else docker ).

```sh
devtool/bin/dco-run build-base            # once, or after changing the base
devtool/bin/dco-run versions              # exact toolchain versions
devtool/bin/dco-run check bin-dev         # configure + build + test one preset
devtool/bin/dco-run coverage [project...]  # coverage report of <project>/src (devtool/bin/dco-coverage)
devtool/bin/dco-run <cmd>                  # any command in /work
devtool/bin/dco-run shell
```

CMake 3.25+, generator Ninja. Host builds are not supported: the toolchain is the container.
LLVM tools are on the container PATH.

Presets live one per file under `devtool/preset/<group>/<name>.json`, composed from the
hidden `devtool/preset/base.json`; the root `CMakePresets.json` only includes them. Four
groups, named by prefix (`cmake --list-presets` shows them):

| Prefix | Group | Presets |
|---|---|---|
| `bin-` | binaries to use, test or evaluate | `bin-dev` (ASAN+UBSAN), `bin-fast`, `bin-hardened`, `bin-coverage` (Clang MC/DC, `-O0`, replay driver), `bin-valgrind` (`-O0`, no sanitizers; `-O3 -flto` gives false positives) |
| `fuzz-` | fuzzing builds | `fuzz-asan`, `fuzz-msan`, `fuzz-afl` |
| `analysis-` | static analysis, diagnostics are the product | `analysis-clang`, `analysis-gcc`, `analysis-scan` |
| `profile-` | profiling and performance measurement | `profile-default` (optimized, symbols, frame pointers, no sanitizers; for perf and callgrind) |

The `bin-` prefix is provisional. A new preset is one new file in its group plus one line in the
root `include` list.

Static analysis battery (provisional: the tools and the profile are a starting point, to be studied, evaluated and trimmed over time):
`analysis-clang` runs clang-tidy (profile in `.clang-tidy`: bugprone, cert,
analyzer, selected hicpp and cppcoreguidelines, misc, modernize, performance, portability,
readability; every finding is an error) and cppcheck on every compile; `analysis-gcc` builds with GCC `-fanalyzer`;
`analysis-scan` is run as `devtool/bin/dco-run scan` (Clang static analyzer through scan-build, reports in `build/scan-reports`). Waive inline with
`NOLINT` / `cppcheck-suppress` and a reason; for GCC `-fanalyzer` false positives wrap the statement in
`COMMON_ANALYZER_IGNORE_BEGIN("-Wanalyzer-...")` / `COMMON_ANALYZER_IGNORE_END`
(`common/src/analyzer.hpp`, empty for other compilers) with a comment saying why it is false. Tests live in an anonymous namespace.


## Binaries of a standard

A standard builds one library plus any number of separate binaries (compressor, decompressor,
and whatever else it needs), one source file each under `<standard>/main/` (a subdirectory only if one needs several files), registered with
`dco_add_tool` (`devtool/cmake/DcoTesting.cmake`). Tools may use the STL; the library keeps the
restricted subset.

## Single-header export

Library code is all headers (`.hpp`): no `.cpp` in `src/`, so no implementation macro. Every
non-template, non-`constexpr` function is `inline` (clang-tidy `misc-definitions-in-headers`
guards this). `.cpp` files exist only for executables (`main/`), harnesses (`fuzz/`) and
`devtool` tools. There is no technical limit on header size; the cost is compile time of whoever
includes it, kept down by using the modular headers internally and by offering precompiled
binaries (the executables in `main/`) to users who do not want to compile the library.

Each standard is exportable as one generated `.hpp` containing everything (compressor and
decompressor together; the compiler keeps only what is used). Generated by a script, never
edited by hand, and tested (compile and replay vectors against the generated header). The
exported file has no directory structure; the `src/` layout is a repository
convention. Work at the level of one standard for now; combining several standards is a later
discussion.

## Testing

Methodology (draft): `devtool/doc/methodology/testing.md`. In short:

- Cases are input files for a fuzz harness, optionally with an expected result. The same files
  are the hand-made and regression tests (replay driver under ctest), fuzz seeds, and coverage and
  valgrind workloads. Crashes found by fuzzers are minimized into `sample/in/<harness>/manual/`.
- Harness input format is explicit and documented per harness (header, compressed stream, input
  data, or parameters with fixed data). Where a harness takes parameters and data, a symmetric
  reader and writer in `devtool` serve both the harness and the tests that build inputs.
- Corpus per harness: `manual/` (hand-made, boundary, crash regressions; never minimized;
  subfolders free) and `auto/` (fuzzer-generated, minimized, kept in the repo). Fuzzers write only
  to `auto/`. Files are named by hash of their content (provenance-independent, no collisions).
- Running a libFuzzer binary: the FIRST corpus directory receives the new cases, so pass `auto/`
  first and `manual/` second (`<binary> sample/in/<h>/auto sample/in/<h>/manual`). Never `manual/` alone:
  that pollutes the hand-made cases. Fuzzer-generated files are named by sha1; ours by sha256.
- Fuzzers are guided: one dictionary directory per standard, `<standard>/fuzz/dict/`, any number of files, used by whichever harness wants them; CMPLOG and value profile to be
  evaluated; custom mutators deferred (none for now, added only if worth it).
- Oracles: most checks are internal properties (compress then decompress, differential against a
  simple reference model). The independent oracle for correctness is vectors verified by third
  parties, compared byte for byte with an expected output; record in the origin tag who verified
  them. Every harness defines an output for each input (one function both entry points call).
  Expected outputs are required for third-party vectors and optional for hand-made cases; an
  expected output produced by our own implementation is a regression snapshot, labelled as such
  and updated only by a deliberate review of the difference. Decided layout: `sample/in/<harness>/{manual,auto}` holds inputs and
  `sample/out/<harness>/` holds the expected outputs, with the same relative path and name as the
  input they belong to, so that libFuzzer's corpus directories hold only inputs.
- Workflow for testing a new piece: write the harness, describe its input format once in C++
  (shared by the harness and the generator), write the generator of its hand-made cases, run the
  generator, review the diff of the sample files and commit them. The generator is kept in the
  repository (`main/gen_samples.cpp` in `common`); cases are named by sha256 so a change is a new
  file. Generators erase and rebuild only their generated subfolders; `regression/` is never
  touched.
- Convention: every compressor has a decode-first fuzzer. It decompresses an arbitrary input; if
  that succeeds, it compresses the result (parameters taken from the decoded stream) and
  decompresses again. For lossless compressors the decoded images must coincide exactly; which
  other parts must coincide (for example the recompressed stream equal to the original, or a
  second recompression equal to the first) depends on the standard and is decided per
  compressor. Lossy compressors check their error bound instead. The harness limits the declared
  output size before decoding, so a hostile header cannot make one execution huge.
- Convention: extreme sizes are tested systematically, each dimension at its maximum (spatial
  and spectral separately) with the others minimal; maxima of all dimensions at once are not
  feasible and not attempted, combinations are bounded by a sample budget. Limits come from the
  standard. PROPOSED: the data of such cases is synthesized by the harness from a few seed bytes,
  so the case file stays tiny; they carry their own ctest label (not part of the quick replay) and
  run in optimized builds, with sanitizers when time allows.
- Volume comparison is a shared, reusable check: equality of volumes (also across layouts and byte
  orders, compared by sample position), lossless conversion (exact equality) and near-lossless
  conversion (error bounds). The modes are defined later and must be tied down well. A failed
  comparison reports where it differs (first mismatch and counts), not just false. The
  comparators are simple and are themselves verified, including cases that must be reported as
  different, so that a comparator that always says "equal" cannot go unnoticed. PROPOSED, not
  decided: they live in `common` next to the volume, as a separate header.
- Three layers: properties by fuzzing (end-to-end compress/decompress included), concrete
  cases, and integration tests of the command-line tools against reference files. Decided: layer 2
  cases are hand-made, expected results only from the standard or hand-vetted vectors (never
  from a fuzzer). Layer 3 is pinned: only if layers 1 and 2 are not enough end to end.
- There are no unit tests: hand-made cases are vectors, split into subfolders by intent. Fuzz
  harnesses: `LLVMFuzzerTestOneInput` (declared in `devtool/fuzz.hpp`),
  registered with `dco_add_fuzzer`; the same source runs under libFuzzer, AFL++
  (`afl-clang-fast++`) and the replay driver.
- Goal: MC/DC and full line coverage in one merged report, valgrind clean, comprehensive
  fuzzing, libfiu fault injection (not wired yet), a cohort of fuzzing modes and sanitizers
  measured over time.
- Fuzzing is incremental: each block gets its harness while it is built, not at the end.
- Contract checks: each is a function named `assert_<what is asserted>` that contains nothing
  but its `assert`, called as a statement (`common/src/contracts.hpp`). The coverage
  preset compiles with `NDEBUG`, so the body is empty but the call is still an executed line:
  nothing shows up as uncovered, and once optimized it costs nothing. Asserts and the arguments of
  such calls must have no side effects. Contract violations are exercised by the sanitizer builds,
  not by the coverage build.
- Coverage scope: only library code is measured, that is `<project>/src`. Harnesses, generators,
  format descriptions, reference models and everything in `devtool` are test code and are never
  part of a coverage report (it would be a self-referential loop: the tests of the tests). Reports
  always filter to `<project>/src`. The test code is checked by other means: static analysis,
  sanitizers, and its own failure-detection cases (for example comparators must report known
  differences).
- Coverage report: `devtool/bin/dco-run coverage [project...]` (plain bash script
  `devtool/bin/dco-coverage`, editable by hand). It builds `bin-coverage`, replays each project's own
  harnesses over their `manual/` and `auto/` samples, and prints the llvm-cov report for
  `<project>/src` (lines, functions, branches, regions, MC/DC) plus an HTML report in
  `build/bin-coverage/report/<project>/index.html`. No AI needed to produce it.
- llvm-cov paths: headers are compiled through the link in `build/<preset>/include/<project>`, so
  pass `-path-equivalence=/work/build/<preset>/include/<project>,/work/<project>/src` to map them
  back to the sources.
- Gcov-style coverage runs sequentially (profile merging).
- Vectors carry an optional origin tag in their inventory (public CCSDS, generated here,
  other). Private ones stay under `<standard>/sample/private/` (gitignored).


## Code style (partly decided)

- Decided: LLVM style via clang-format (`.clang-format`: `BasedOnStyle: LLVM`, 4 spaces, 100
  columns, K&R braces), applied automatically with clang-format 19 from the toolchain image
  (`/usr/lib/llvm-19/bin/clang-format`); one lowercase namespace per standard, named after it without the issue
  (`ccsds123` for 123.0-B-2), so standard names such as `Header` can be used inside it; `dco` for
  devtool.
- Open: naming scheme (identifier case).


## Commits

Format: `<type>(<scope>): <imperative subject, up to 72 chars>`, optional body (why, not what),
then git trailers. English, US spelling, no dashes.
One logical change per commit; changes to
`sample/.../auto/` never mixed with code.

- Types: `feat`, `fix`, `refactor`, `perf`, `test` (manual cases, vectors, harnesses), `fuzz`
  (corpus, dictionaries, campaign results), `build` (CMake, presets, container), `docs`, `style`
  (format only), `chore`.
- Scopes: `devtool`, `common`, `ccsds123x0b2` and the other standards; `common/bitio` for a module;
  `repo` for changes touching everything. `!` after the scope plus a `BREAKING CHANGE:` trailer
  for interface breaks.
- Trailers: `Tested:` presets run and passed, or `none` (an honest answer); `Req:` standard
  clauses covered (`123-5.4.3`); `Measured:` optional, points to a recorded profiling or static
  analysis measurement.

## HLS compatibility

The core of each standard (`src/core/`) is the part meant to map to hardware (C++17, no heap,
recursion, exceptions or virtual calls, bounded loops, caller-provided memory). `common_hw_cxx17`
and the `cxx17_check_*` programs compile every core header on its own as strict C++17 in the
default build. What a pipelined implementation needs, such as the order in which samples are
visited and the dependencies between them, is kept explicit in the code and separate from the
arithmetic. Software conveniences (`std::expected`, spans, the tools) stay in the C++23 layer.

## Versions, branches and workflows

- The version is the first line of `VERSION`. `main` holds completed versions only (x.y.z, the
  first is 1.0.0, tagged vX.Y.Z); development happens on `dev` with x.y.z-devN. Each batch of
  changes merges into `dev` with `--no-ff`; `main` is merged from `dev` with `--no-ff` when a
  version is complete. Pushes are made by the maintainer.
- GitHub Actions: `.github/workflows/<standard>.yml` runs the quick tests of a standard on every
  push to `main` or `dev` and on pull requests; `release.yml` runs on a tag vX.Y.Z and publishes,
  per standard, the source package (`devtool/bin/dco-package`) and the binaries per architecture
  (`devtool/bin/dco-binaries`, software builds only, no HLS builds).
