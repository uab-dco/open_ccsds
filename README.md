# openCCSDS

Open-source C++ reimplementations of CCSDS data compression standards, written from the published
Blue Books. A project of the Data Compression Observatory (DCO), Universitat Autònoma de Barcelona.

Author: Miguel Hernández-Cabronero.

[![121.0-B-3](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds121x0b3.yml/badge.svg)](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds121x0b3.yml) [![122.0-B-2](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds122x0b2.yml/badge.svg)](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds122x0b2.yml) [![122.1-B-1](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds122x1b1.yml/badge.svg)](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds122x1b1.yml) [![123.0-B-2](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds123x0b2.yml/badge.svg)](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds123x0b2.yml) [![124.0-B-1](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds124x0b1.yml/badge.svg)](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds124x0b1.yml)

## Standards

| Directory | Standard | Title | Issue |
|---|---|---|---|
| [`ccsds121x0b3/`](ccsds121x0b3/) | CCSDS 121.0-B-3 | Lossless Data Compression | Blue Book, August 2020 |
| [`ccsds122x0b2/`](ccsds122x0b2/) | CCSDS 122.0-B-2 | Image Data Compression | Blue Book, September 2017, with corrigendum |
| [`ccsds122x1b1/`](ccsds122x1b1/) | CCSDS 122.1-B-1 | Spectral Preprocessing Transform for Multispectral and Hyperspectral Image Compression | Blue Book, September 2017, with corrigendum |
| [`ccsds123x0b2/`](ccsds123x0b2/) | CCSDS 123.0-B-2 | Low-Complexity Lossless and Near-Lossless Multispectral and Hyperspectral Image Compression | Blue Book, February 2019, with corrigenda |
| [`ccsds124x0b1/`](ccsds124x0b1/) | CCSDS 124.0-B-1 | Robust Compression of Fixed-Length Housekeeping Data | Blue Book, February 2023 |

Each directory is one standard. It holds a header-only library (a C++17 core that is meant to map
to hardware, and a C++23 software layer around it), a compressor and a decompressor as
command-line tools, the test harnesses with their hand-made cases, and a `doc/` folder with the
architecture and how each point of the text was read.

The other directories are shared: `common/` (bit and sample input and output) and `devtool/`
(build options, fuzz replay driver, presets, toolchain container).

## Development

This project was developed fully agentically: AI agents wrote the code, the tests, the fuzz
harnesses and the documentation, working from the published standards under the direction of the
author. Each implementation is based on the published standards (the Blue Books, and the informative
Green Books where the directory says so) and is then checked against the test vectors published by
the CCSDS SLS-MHDC and SLS-DC working groups; what that showed is recorded in the `doc/` of each
standard. The standing instructions that the agents follow (language subset, layout, build, testing
and fuzzing method, the rules of the hardware-ready core, commit format) are public: see
[`CLAUDE.md`](CLAUDE.md) at the root and the `CLAUDE.md` of each standard's directory.

## Testing and fuzzing

Every interesting case is written once and used by every kind of test (method in
[`devtool/doc/methodology/testing.md`](devtool/doc/methodology/testing.md)):

- Each standard has fuzz harnesses, one property each (a decoder never crashes, compress then
  decompress returns the input, the core agrees with a reference model). The same
  source runs under libFuzzer, AFL++ and a replay driver.
- The inputs of a harness are files under `<standard>/sample/in/<harness>/`: hand-made and
  regression cases in `manual/`, minimized fuzzer output in `auto/`, expected outputs under
  `sample/out/`. Under `ctest` the replay driver runs all of them, so a crash that a fuzzer found
  stays a regression test with no code written.
- The reference models are separate readings of the standard, written without looking at the
  core, so that a disagreement points to a defect in one of the two or to a doubt about the text.
- Where external test vectors are public, the `verify_samples` tools replay them byte for byte
  (vectors are not redistributed here: place them under `<standard>/sample/private/`, the tests are
  skipped when they are absent).
- Build presets: `bin-dev` (AddressSanitizer and UBSan), `bin-fast`, `bin-hardened`,
  `bin-valgrind`, `bin-coverage` (Clang line, branch and MC/DC coverage of each `src/`),
  `fuzz-asan`, `fuzz-msan`, `fuzz-afl`, and static analysis with clang-tidy, cppcheck, GCC
  `-fanalyzer` and the Clang static analyzer (`analysis-*`). Everything runs in one pinned
  container.

## Extensibility

- A standard is one directory with `src/` (header-only library), `main/` (one file per tool),
  `fuzz/` (harnesses) and `sample/`, plus one line in the root `CMakeLists.txt`
  (`dco_add_project`). Targets, include paths and test registration come from the layout, so a new
  standard needs no build script of its own.
- Shared parts live in `common/` (MSB-first bit packing, bit readers and writers, sample input
  and output, contract checks) and are used by every standard; the build tools, the fuzz driver and
  the presets live in `devtool/`.
- Standards that build on each other are composed through a small public interface instead of
  shared internals: for example `ccsds122x1b1` (spectral transform) codes each band through the
  band interface of `ccsds122x0b2` (image coder).
- Each library keeps the choices of the standard as explicit parameters (coder, prediction mode,
  error limits, byte order, sample layout), so an option of the text is one value, not a code path
  to copy.

## HLS compatibility

The core of each standard (`src/core/`) is the part meant to map to hardware, and it is kept in a
subset that high-level synthesis tools accept:

- strict C++17; no heap, no recursion, no exceptions, no virtual calls, no files or system calls;
- bounded loops, caller-provided memory with sizes fixed at compile time, plain status values
  instead of exceptions;
- arithmetic on explicit integer widths, and a bit-packing layer (`common/src/hw/`) with no
  dependence on the byte order of the host.

This is enforced in the build: the target `common_hw_cxx17` and the `cxx17_check_*` programs of each
standard compile every core header on its own as C++17 (`-pedantic-errors` for the shared part,
`-Wpedantic` with warnings as errors for each standard), in the default build. The C++23 library
(`std::expected`, spans, the command-line tools) wraps the core and is not meant for synthesis. No
synthesis results are claimed here. The core is structured so that what a pipelined implementation
needs is explicit in the code: for example, in `ccsds123x0b2` the order in which samples are
visited (`sequence.hpp`) and the stages of the pipeline (`pipeline.hpp`) are separate components,
and the bit packing is its own layer.

## Compliance

Results of the `verify_samples` tools (fast build) on the test vectors published by the CCSDS
SLS-DC and SLS-MHDC working groups. "Identical" means byte for byte. A compliant bitstream is any
bitstream that a compressor following the standard and its recommendations could have produced, in
particular one that codes each block with the shortest code option.

Every compressed output that the data give with its input is reproduced bit for bit, and every
header given without an image is reproduced.

| Standard | Test vectors | Result |
|---|---|---|
| CCSDS 121.0-B-3 | compressed files | 3186 of 3186 identical |
|  | headers (images not used) | 3509 of 3509 identical |
|  | files the test data require to be refused | 13707 of 13707 refused |
| CCSDS 122.0-B-2 | compressed images (test data of the earlier issue B-1) | 83 of 86 identical as distributed (see the note) |
| CCSDS 122.1-B-1 | none | no test vectors used |
| CCSDS 123.0-B-2 | compressed images | 2036 of 2038 identical (see the note) |
|  | headers | 10000 of 10000 identical |
|  | files the test data require to be refused | 9471 of 9554 refused (757 of them in a separate run, over 2^26 samples); the 83 accepted are reproduced byte for byte by the compressor, and no clause of the standard was found that they break (for 17 of them the data themselves show that the header is valid) |
| CCSDS 124.0-B-1 | encoder verification set | 7935 of 7935 identical |

Note: the two exceptions are in the published data. For 123.0-B-2, two of the 2038 images declare
lossless compression with nonzero sample representative offsets, which clause 4.9.1.2 does not
allow (with only those fields set to zero, both pass). For 122.0-B-2, the two-octet versions of
three images keep expected outputs that were corrected in their one-octet versions; ours match the
corrected ones.

To match the data that a decompressor must refuse, the decompressors also refuse a tie between code
options broken in another order than the recommended one, and padding samples that are not zero
after preprocessing.

## Build

Builds run in a container (podman or docker): `devtool/bin/dco-run build-base` once, then
`devtool/bin/dco-run check bin-dev`. Outside the container you need CMake 3.25 or later, Ninja
and Clang 19 or later. Presets are grouped by prefix: `bin-*` (binaries), `fuzz-*` (fuzzing),
`analysis-*` (static analysis); see `cmake --list-presets`.

## One standard on its own

Each standard can also be distributed alone. `devtool/bin/dco-package [standard...]`, run on this
tree, writes `build/package/openccsds-<standard>-<version>.tar.gz` for each standard (all of them
without arguments): the standard's directory, the standards it depends on, `common/`, `devtool/`
and the files of the root, with a `CMakeLists.txt` and a `README.md` of its own.
`devtool/bin/dco-binaries <build dir> <architecture>` packs the compressor and decompressor of each
standard from a build directory.

## Versions and branches

The version is the first line of `VERSION`. `main` holds completed versions only (`x.y.z`, tagged
`vX.Y.Z`; the first is 1.0.0). Development happens on `dev`, versioned `x.y.z-devN`: each batch of
changes is merged into `dev` with a merge commit that keeps the batch visible in the history, and
`main` is merged from `dev` in the same way when a version is complete. Every push to `main` or
`dev`, and every pull request, runs the quick tests of each standard (GitHub Actions, one workflow
per standard); a tag `vX.Y.Z` publishes source packages and binaries per standard.

## License

Dual licensed: you may use the software under either the Apache License 2.0
(`LICENSE-APACHE`) or the BSD 3-Clause License (`LICENSE-BSD-3-Clause`), at your option.
Both allow commercial use and do not require you to release your own code. The Apache License
2.0 also carries an explicit patent grant from the contributors; the BSD 3-Clause License does
not mention patents. Copyright notices must be kept in redistributions; see `NOTICE`.
