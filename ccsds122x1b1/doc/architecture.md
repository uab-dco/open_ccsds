# CCSDS 122.1-B-1 overview

<div class="downloads" data-standard="ccsds122x1b1"><a href="https://github.com/uab-dco/open_ccsds/releases/latest">Download the latest release</a></div>

CCSDS 122.1-B-1 (September 2017, EC1), Spectral Preprocessing Transform for Multispectral and
Hyperspectral Image Compression, applies a transform along the bands of a cube before each band is
coded by the 2D image coder of CCSDS 122.0-B-2. It defines four transforms: identity, integer
wavelet, pairwise orthogonal (POT) and arbitrary affine (AAT).

This implementation gives the four transforms, a cube encoder and decoder coupled to the 2D coder
of CCSDS 122.0-B-2, a C++23 library over a hardware-ready C++17
core, and command-line tools. It lives in the namespace `ccsds122x1`.

To compress cubes, start with the [command-line tools](tools.md). To use it from your own code,
start with `src/ccsds122x1.hpp`. The rest of this page is for developers: the layout of the
directory (section 1), the layers (2), the files (3), the test infrastructure (4), the commands (5)
and the shared code (6).

## Use in your project

- Link the target `dco::ccsds122x1b1` from a CMake project that includes the repository
- The full setup, and the examples of the other standards, are in "Reuse and extend" on the documentation site
- This program compresses synthetic data, decompresses it and compares

`CMakeLists.txt`, after the `add_executable(my_app main.cpp)` of your project:

```cmake
add_subdirectory(${OPENCCSDS_DIR} open_ccsds EXCLUDE_FROM_ALL)
target_link_libraries(my_app PRIVATE dco::ccsds122x1b1)
```

`main.cpp`:

```cpp
#include <ccsds122x1b1/ccsds122x1.hpp>

#include <cstdint>
#include <cstdio>
#include <vector>

// Working memory for the integer wavelet (IWT). POT also needs mem.pot, AAT mem.aat_q and aat_v.
struct Memory {
    std::vector<std::int32_t> bands, work32, coefficients, scratch, segment;
    std::vector<std::int64_t> work64;
    std::vector<ccsds122::SegmentInfo> table;
    std::vector<ccsds122x1::CollectionInfo> collections;
    std::vector<std::size_t> band_offsets;
    std::vector<ccsds122x1::BandState> band_states;
    std::vector<ccsds122::BlockHistory> history;
    std::vector<ccsds122::DecodeBlockState> blocks;
    std::vector<std::uint8_t> unknown, stage;

    Memory(const ccsds122x1::CubeSizes &n, std::size_t stage_bytes)
        : bands(n.bands), work32(n.work32), coefficients(n.coefficients), scratch(n.band.scratch),
          segment(n.band.segment), work64(n.work64), table(n.table), collections(n.collections),
          band_offsets(n.band_offsets), band_states(n.band_states), history(n.band.blocks),
          blocks(n.band.blocks), unknown(n.band.segment), stage(stage_bytes) {}

    ccsds122x1::CubeMemory view() {
        ccsds122x1::CubeMemory mem;
        mem.bands = bands;
        mem.work32 = work32;
        mem.work64 = work64;
        mem.table = table;
        mem.collections = collections;
        mem.band_offsets = band_offsets;
        mem.stage = stage;
        mem.band_states = band_states;
        mem.band.coefficients = coefficients;
        mem.band.scratch = scratch;
        mem.band.segment = segment;
        mem.band.history = history;
        mem.band.blocks = blocks;
        mem.band.unknown = unknown;
        return mem;
    }
};

int main() {
    ccsds122x1::CubeCoding coding;
    coding.cube = {.width = 32,
                   .height = 32,
                   .bands = 4,
                   .transformed_bands = 4,
                   .bit_depth = 12,
                   .transform = ccsds122x1::SpectralTransform::Iwt,
                   .blocks_per_segment = 16,
                   .segments_per_collection = 1,
                   .word_size = 1};
    coding.band = ccsds122x1::lossless_band_coding(1);
    const ccsds122x1::RawFormat format{.sample_bytes = 2}; // BSQ, little endian

    std::vector<std::uint8_t> raw(32 * 32 * 4 * 2);
    for (std::size_t i = 0; i < raw.size(); i += 2) {
        raw[i] = static_cast<std::uint8_t>(i / 2 % 200);
    }

    const std::size_t bound = ccsds122x1::max_compressed_bytes(coding);
    Memory encoder(ccsds122x1::cube_sizes(coding, false), bound);
    std::vector<std::int32_t> cube(ccsds122x1::volume_samples(coding, false));
    std::vector<std::uint8_t> stream(bound);
    const auto done =
        ccsds122x1::compress_cube(coding, format, raw, encoder.view(), cube, stream);
    if (!done) {
        return 1;
    }
    stream.resize(done->bytes);

    Memory decoder(ccsds122x1::cube_sizes(coding, true), 0);
    std::vector<std::int32_t> volume(ccsds122x1::volume_samples(coding, true));
    std::vector<std::uint8_t> decoded(raw.size());
    const auto summary = ccsds122x1::decompress_cube(coding, format, stream, decoder.view(),
                                                     volume, {}, decoded);
    if (!summary || !summary->exact || decoded != raw) {
        return 1;
    }
    std::printf("122.1: %zu bytes to %zu bytes, OK\n", raw.size(), stream.size());
}
```

## 1. Layout

```
src/core/       hardware-ready core                                                   C++17
src/*.hpp       library: cube encoder and decoder, band coder adapter                  C++23
main/           tools, case generators, comparison of expected outputs, the C++17 check,
                verification over external tables
fuzz/           harnesses, input formats (format_*.hpp), outputs (output_*.hpp),
                reference models and oracles, test support
sample/in/      cases, one directory per harness;  sample/out/  expected outputs
doc/            this page, the tools, case inventories (vectors-*.md)
```

The root `CMakeLists.txt` registers the directory with one line
(`dco_add_project(ccsds122x1b1 DEPENDS common ccsds122x0b2)`). The 2D coder of 122.0 is used only
through `src/band_coder.hpp`.

## 2. Layers

```
main/            tools, generators, check_expected                                    C++23
   |
src/*.hpp        cube encoder and decoder, collection assembler and parser,           C++23
   |             band adapter (the only include of 122.0)
src/core/        parameters, 128-bit integers, rounding, shifts, IWT, POT, AAT        C++17
```

The core includes only its own headers and C++17 standard headers that need no heap. Rules of the
core: no heap, recursion, exceptions, virtual calls, files or system calls; loops bounded by the
parameter limits; every array whose size depends on a parameter is passed in by the caller
(`ArrayView`). Errors are plain `Status` values (`core/status.hpp`); a caller-contract violation
is an assert (`core/contracts.hpp`, and `assert_*` functions next to the types they check).

## 3. Core files

| File | Contents | Clauses |
|---|---|---|
| `limits.hpp`, `status.hpp`, `contracts.hpp` | ranges, status values, contract checks | 1.7.2.3, 3.2.1, 5.2.2.3 |
| `array_view.hpp` | a view of caller memory (local copy, section 6) | |
| `sample_types.hpp` | the sample types of the transformed image (`int32_t`, `int64_t`), `power_of_two` | |
| `cube_params.hpp` | `CubeParams`; validation of every limit; blocks, segments, collections, regions (equations 91, 94 to 97); equations 92 and 93; the range of a sample (equations 9, 10) | 1.7.2.3, 3.2.1, 4.2, 5.2.2, 5.3.2, 5.4.4.2 |
| `wide_int.hpp` | `Wide`, a 128-bit two's complement integer with modular arithmetic: add, subtract, negate, multiply, shifts, floor division, magnitude | eq 36, 86 |
| `rounding.hpp` | floor shift, floor division, half-up quotient, half-up integer square root, [x] of equation 7 as a shift; each on `int64_t` and `Wide` | 1.7.1.3, annex G |
| `shift_stage.hpp` | upshift and downshift of a sample or a vector, and their informative inverses | 3.2 |
| `identity_transform.hpp` | T = I-up | 4.3 |
| `iwt_1d.hpp` | single-level IWT and inverse, five levels and inverse, in place on a sequence of N = 1 to 2^16 samples | 4.4 |
| `pairwise_weights.hpp` | s, t, p, sqrt(2), w1, w2, w3 of a balanced or unbalanced pairwise operation, from Omega, B, C | 4.5.4.4 |
| `pairwise_op.hpp` | the lifting of the pairwise operation and its inverse, on a pair and on two sequences in place | 4.5.4.5, 4.5.4.6 |
| `pairwise_training.hpp` | exact scaled variances and covariance, B and C as the standard says they should be | 4.5.4.3 |
| `mean_subtract.hpp` | nominal mean, subtraction, addition | 4.5.3 |
| `pot_plan.hpp` | the multilevel structure of NZ sequences as a table of NZ - 1 operations and a map of the output sequences | 4.5.5 |
| `pot_region.hpp` | the POT of one region, forward and inverse, flip modes, side information of the region | 4.5.6, 4.5.7, 4.5.9 |
| `aat.hpp` | the affine operation of one vector (equation 86) | 4.6.3 |
| `bit_io.hpp` | bit writer and reader of exact length (most significant bit first), two's complement field helpers | 5.4 |
| `collection_plan.hpp` | segments, blocks, regions and rows of each collection; where a coded segment sits; the limit on K | 5.2.2, 5.3, equations 91 to 97 |
| `collection_header.hpp` | Mandatory Metadata, Setup Metadata, padding | 5.4.2, 5.4.3, 5.4.5 |
| `side_info_pot.hpp` | the POT side information of a collection | 5.4.4.3 |
| `side_info_aat.hpp` | the AAT side information of a collection | 5.4.4.4 |
| `pot_flips.hpp` | the flips of the regions of a collection from its header | 4.5.7.5, 5.4.4.3.5 |

### Samples

An upshifted sample has at most n + U <= 31 bits and is held in `int32_t`. A transformed sample
before the downshift can have n + U + 2 = 33 bits, so the transform stages take
`Sample` = `int32_t` (n + U up to 29) or `int64_t`; the downshift takes `int64_t` and returns
`int32_t`, asserting that the result fits (the bit depth drops by at least D - 1 bits).

### 128-bit arithmetic

`Wide` is two words, `high` and `low`; every operation is modular (the low 128 bits of the exact
result), like a 128-bit adder or multiplier, so every operation is total and can be checked
against a bignum for every pair of operands. The caller proves that its results fit.
The only contract violations are a zero divisor and a shift count out of range.

### IWT in place

The lifting runs on the interleaved sequence (h at the odd places, then l at the even ones), and a
permutation through `floor(N / 2)` samples of caller scratch (`iwt_scratch_size`) turns it into L
then H. The next level works on the prefix L of the same array, so five levels need no more memory
and the result is L5 H5 H4 H3 H2 H1 (equation 27) without further copies. There is no state
between sequences.

### Library files

| File | Contents | Clauses |
|---|---|---|
| `band_coder.hpp` | the parameters of the 2D coder that 5.3.2 fixes, a band to coded segments, a coded segment to coefficients, the inverse DWT of a band | 5.3.1, 5.3.2 |
| `cube_error.hpp` | `Error`, `to_error` | |
| `cube_coding.hpp` | `CubeCoding`, `CubeMemory`, `cube_sizes`, `validate_coding`, `AatOutput` | 5.2.2 |
| `spectral_stage.hpp` | upshift, transform, downshift over a cube; and back | 3.2, 4 |
| `collection_io.hpp` | the header of a collection written from the side information and read into it | 5.4 |
| `cube_encoder.hpp` | `encode_cube`: transform, 2D coders, collections | 5.2, 5.3.3 |
| `cube_decoder.hpp` | `decode_bands`, `decode_cube`: collections, segments by consumed bytes, inverse transform | derived |
| `raw_cube.hpp` | raw cubes: BSQ, BIP, BIL, 1, 2 or 4 bytes per sample, both byte orders | a format of this library |
| `ccsds122x1.hpp` | the public interface: `compress_cube`, `decompress_cube` over raw cubes in caller memory | 5.2, derived |

## 4. Test infrastructure

The testing methodology is common to the repository (`devtool/doc/methodology/testing.md`). Cases
are input files of a fuzz harness; the replay driver runs them under ctest, fuzzers use them as
seeds, coverage and valgrind use them as workloads.

| Harness | Input format | Output (`output_*.hpp`) | Properties |
|---|---|---|---|
| `fuzz_params` | `format_params.hpp` | valid or invalid, then the derived values | every limit and relation, derived values equal a simulation that counts blocks, segments, collections and regions one by one |
| `fuzz_wide` | `format_wide.hpp` | one line per operation | every operation equals the bignum modulo 2^128, for operands of every size and sign |
| `fuzz_rounding` | `format_wide.hpp` | one line per operation | floor shift, floor division, half-up quotient, half-up root, [x] equal the definitions over the bignum; equal the helpers of annex G; an exhaustive mode |
| `fuzz_shift` | `format_shift.hpp` | grid of the 256 pairs, or one line per sample | upshift exact, downshift is [2^-D T] with the ties toward zero and the error bound, bit depth property, 201 valid pairs, identity transform |
| `fuzz_iwt` | `format_iwt.hpp` | single-level and five-level results | equals the reference (equations 18 to 27, vectors that keep L and H apart); inverses exact; equals the single-expression form of G120.3 5.3; range property of G120.3 table 5-1; an exhaustive mode |
| `fuzz_pot_weights` | `format_pairwise.hpp` | t, p, sqrt(2), s, w1, w2, w3 | equals the reference over annex G helpers and over the bignum; at most Omega + 2 bits; refusals; every C of Omega 9 to 13 and every fifth for 14 to 16 |
| `fuzz_pairwise` | `format_pairwise.hpp` | the weights and each pair | forward equals the reference; inverse exact, in 32 and 64 bits; extremes of 35 bits |
| `fuzz_pot_train` | `format_pairwise.hpp` | scaled moments, B, C; the mean | equals the exact bignum evaluation; zero covariance, equal variances, clips; floor mean |
| `fuzz_pot_plan` | `format_pot_region.hpp` | the operations and the output slots | equals the reference structure (new identity per output), for NZ up to 65536; weights equal annex F3 and table F-2 |
| `fuzz_pot_region` | `format_pot_region.hpp` | side information and output sequences of 1 to 4 regions | equals the reference composition; inverse exact; flips of equation 81; table 5-2 range; refusals |
| `fuzz_aat` | `format_aat.hpp` | the NTZ outputs of each vector | equals equation 86 over the bignum; error bounds; Psi above 31 refused |
| `fuzz_collection_plan` | `format_params.hpp` | the segments, blocks, regions and rows of each collection | equals counting; maps agree; K above 65535 refused |
| `fuzz_collection_header` | `format_header.hpp` | the bytes of a header and what the reader makes of it | equals the reference built from tables 5-1 and 5-2; padding W = 1 to 8; every inverted bit and every cut |
| `fuzz_side_pot` | `format_pot_region.hpp` | the side information of each collection | equals the reference built from tables 5-3 to 5-5 (pairs ordered by output); read back; flips derived; refusals |
| `fuzz_side_aat` | `format_header.hpp` | the side information of each collection | equals the reference built from tables 5-6 and 5-7; read back; refusals |
| `fuzz_pot_decor` | own (16 bytes) | none | the training decorrelates, with measured tolerances |
| `fuzz_reference_selftest` | `format_reference_selftest.hpp` | the hand-worked cases | the reference model against cases worked out by hand |
| `fuzz_core_vs_reference` | `format_cube.hpp` | what was compared (`output_cube.hpp`) | the core (`core_cube.hpp` puts the pieces of `src/core/` into the chain of 3.2 and section 4) and the reference model (`reference/`) give the same I-up, T, T-down, POT side information and inverse for every transform and parameter set |
| `fuzz_header_vs_reference` | `format_cube.hpp` | what was compared | the same headers bit by bit; each side reads the headers of the other; decoding through the headers; the layout of sizes no cube could hold; a header with one bit inverted or cut is read alike (the core may refuse more) |
| `fuzz_cube_roundtrip` | `format_cube.hpp`, byte 23 = options of the 2D coder | what was compared and the first bytes of each header | identity and IWT through the library (2D coder of 122.0 included): T-down and header bits equal the model; decoder exact; inverse equals the model's; D = 0 gives the input |
| `fuzz_cube_pot_roundtrip` | the same | the same | the same for the POT and the AAT (side information read back; refusal only for the range of the 2D coder) |
| `fuzz_cube_decode` | the 40 bytes of the parameters, then the bytes to decode | what was found | decode first: arbitrary bytes, cut streams, deterministic, only `InvalidCodedData` and `TruncatedData`, coded again decodes to itself |
| `fuzz_adapters` | `format_adapters.hpp` (a prefix, then an input of `format_cube.hpp`) | one line | the library layer against the cube coder and a model of the raw layouts, and its refusals (`output_adapters.hpp`) |
| `fuzz_tools_roundtrip` | the same | none | the code of the tools (`main/tool_cube.hpp`): command line read as the input, compressed image and decompressed cube equal the library's, refusals of the command line |
| `fuzz_cube_refusals` | the 40 bytes of the parameters and one byte, the case | what was checked | the error of each refusal (small memory, bad parameters, AAT range, cut or damaged streams) and the checked inverse POT of the core |

Every harness defines an output for every input (`output_*.hpp`, one function computed with the
core and one with the reference, both called by the harness, which requires them equal).
`main/check_expected.cpp` compares the core output with `sample/out/` (ctest name
`ccsds122x1b1_expected`).

The oracles are `fuzz/bigint.hpp` (sign and magnitude in limbs of 32 bits, another representation
and another algorithm for every operation than `wide_int.hpp`), `fuzz/reference_iwt.hpp`,
`fuzz/annex_g.hpp` (the helpers of annex G, adapted where needed) and the definitions in
`fuzz/output_rounding.hpp`. They follow the same interpretation of the standard as the core, so
they protect against slips of the code. The reference model of `fuzz/reference/` (`encode_cube`,
`decode_cube`, the headers as bit strings) shares no code with the core. All of these are test code
and are not in the coverage report.

Cases: the generators `main/gen_*_samples.cpp` write
`sample/in/<harness>/manual/<folder>/<sha256>` and the inventories `vectors-arithmetic.md`,
`vectors-params.md`, `vectors-shift.md`, `vectors-iwt.md`, `vectors-pairwise.md`,
`vectors-pot.md`, `vectors-aat.md`, `vectors-header.md`, `vectors-cube.md`,
`vectors-cube-coder.md` and `vectors-library.md`. Expected outputs worked out by hand are in
`sample/out/`.

`main/verify_tables.cpp` compares the library with external reference tables that are not part of
the repository (read from `sample/private/lut`; the test is skipped when they are absent).

## 5. Commands

```sh
devtool/bin/dco-run check bin-dev            # configure, build and test one preset
devtool/bin/dco-run coverage ccsds122x1b1    # coverage report of ccsds122x1b1/src
```

The case generators are run by hand after a change, each with the sample directory and its
inventory:

```sh
build/bin-dev/ccsds122x1b1_gen_arithmetic_samples ccsds122x1b1/sample ccsds122x1b1/doc/vectors-arithmetic.md
build/bin-dev/ccsds122x1b1_gen_params_samples ccsds122x1b1/sample ccsds122x1b1/doc/vectors-params.md
build/bin-dev/ccsds122x1b1_gen_shift_samples ccsds122x1b1/sample ccsds122x1b1/doc/vectors-shift.md
build/bin-dev/ccsds122x1b1_gen_iwt_samples ccsds122x1b1/sample ccsds122x1b1/doc/vectors-iwt.md
build/bin-dev/ccsds122x1b1_gen_pairwise_samples ccsds122x1b1/sample ccsds122x1b1/doc/vectors-pairwise.md
build/bin-dev/ccsds122x1b1_gen_pot_samples ccsds122x1b1/sample ccsds122x1b1/doc/vectors-pot.md
build/bin-dev/ccsds122x1b1_gen_aat_samples ccsds122x1b1/sample ccsds122x1b1/doc/vectors-aat.md
build/bin-dev/ccsds122x1b1_gen_header_samples ccsds122x1b1/sample ccsds122x1b1/doc/vectors-header.md
build/bin-dev/ccsds122x1b1_gen_cube_samples ccsds122x1b1/sample ccsds122x1b1/doc/vectors-cube.md
build/bin-dev/ccsds122x1b1_gen_cube_coder_samples ccsds122x1b1/sample ccsds122x1b1/doc/vectors-cube-coder.md
build/bin-dev/ccsds122x1b1_gen_library_samples ccsds122x1b1/sample ccsds122x1b1/doc/vectors-library.md
```

## 6. Shared code

Besides `common/`, `devtool/` and the 2D coder of 122.0, some helpers are local copies of files of
other standards.

| Copy | Of |
|---|---|
| `src/core/array_view.hpp` | `ccsds124x0b1/src/core/array_view.hpp` |
| `fuzz/test_support.hpp` (`require`) | `ccsds124x0b1/fuzz/test_support.hpp` |
| `main/gen_support.hpp`, `main/gen_expected.hpp` | the same files of `ccsds124x0b1/main/` |
| `main/check_expected.cpp` | the same file of `ccsds124x0b1/main/` |
| `src/raw_cube.hpp` | the idea of `ccsds122x0b2/src/raw_image.hpp` and the raw image layouts of 123.0 |
| `main/tool_support.hpp` | `ccsds122x0b2/main/tool_support.hpp` |
