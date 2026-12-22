# CCSDS 122.0-B-2 overview

<div class="downloads" data-standard="ccsds122x0b2"><a href="https://github.com/uab-dco/open_ccsds/releases/latest">Download the latest release</a></div>

CCSDS 122.0-B-2 (September 2017, EC1), Image Data Compression, compresses images with a
three-level 2-D wavelet transform followed by a bit-plane coder. It works from lossless coding to
a fixed rate, and it cuts an image into segments that are coded on their own.

This implementation gives the integer and float wavelet transforms, the segment encoder and
decoder, a C++23 library over a hardware-ready C++17 core, the band interface that CCSDS 122.1
uses, and command-line tools. It lives in the namespace `ccsds122`.

To compress images, start with the [command-line tools](tools.md). To use it from your own code,
start with `src/ccsds122.hpp`. The rest of this page is for developers: the layout of the
directory (section 1), the layers (2), the files (3), the harnesses (4), how to run the tests (5),
the shared code (6) and a note on the published test data (7).

## Use in your project

- Link the target `dco::ccsds122x0b2` from a CMake project that includes the repository
- The full setup, and the examples of the other standards, are in "Reuse and extend" on the documentation site
- This program compresses synthetic data, decompresses it and compares

`CMakeLists.txt`, after the `add_executable(my_app main.cpp)` of your project:

```cmake
add_subdirectory(${OPENCCSDS_DIR} open_ccsds EXCLUDE_FROM_ALL)
target_link_libraries(my_app PRIVATE dco::ccsds122x0b2)
```

`main.cpp`:

```cpp
#include <ccsds122x0b2/ccsds122.hpp>

#include <cstdint>
#include <cstdio>
#include <vector>

int main() {
    ccsds122::FrameParams frame;
    frame.image = {.width = 32, .height = 32, .bit_depth = 8};
    const ccsds122::UniformPolicy policy{ccsds122::lossless_policy(1)};

    std::vector<std::int32_t> image(32 * 32);
    for (std::size_t i = 0; i < image.size(); ++i) {
        image[i] = static_cast<std::int32_t>(i % 256);
    }

    // Working memory (integer DWT)
    const auto sizes = ccsds122::workspace_sizes(frame.image, frame.segment_blocks);
    std::vector<std::int32_t> coefficients(sizes.coefficients);
    std::vector<std::int32_t> scratch(sizes.scratch);
    std::vector<std::int32_t> segment(sizes.segment);
    std::vector<ccsds122::BlockHistory> history(sizes.blocks);    // compressor
    std::vector<ccsds122::DecodeBlockState> blocks(sizes.blocks); // decompressor
    std::vector<std::uint8_t> unknown(sizes.segment);             // decompressor
    ccsds122::FrameWorkspace workspace;
    workspace.coefficients = coefficients;
    workspace.scratch = scratch;
    workspace.segment = segment;
    workspace.history = history;
    workspace.blocks = blocks;
    workspace.unknown = unknown;

    std::vector<std::uint8_t> stream(4 * image.size() + 65536); // generous
    std::vector<ccsds122::SegmentInfo> table(ccsds122::segment_count(
        ccsds122::image_geometry(frame.image).block_count, frame.segment_blocks));
    const auto done =
        ccsds122::compress_frame(frame, image, policy, workspace, stream, table);
    if (!done) {
        return 1;
    }
    stream.resize(done->bytes);

    std::vector<std::int32_t> decoded(image.size());
    const auto summary = ccsds122::decompress_frame(
        frame, policy.policy, stream, ccsds122::Reconstruction::Informative, workspace, decoded);
    if (!summary || !summary->exact || decoded != image) {
        return 1;
    }
    std::printf("122: %zu pixels, %zu bytes, OK\n", image.size(), stream.size());
}
```

## 1. Layout

```
src/core/       hardware-ready core                                                   C++17
src/            software library (ccsds122.hpp and helpers)                           C++23
main/           tools, case generators, expected-output check, the C++17 check,
                verification over external vectors
fuzz/           harnesses, input formats (format_*.hpp), outputs (output_*.hpp), references
sample/in/      cases, one directory per harness;  sample/out/  expected outputs
doc/            this page, the tools, case inventories (vectors-*.md)
```

The root `CMakeLists.txt` registers the directory with one line
(`dco_add_project(ccsds122x0b2 DEPENDS common)`).

## 2. Layers

`src/core/` includes only its own headers and C++17 standard headers that need no heap. No heap,
recursion, exceptions, virtual calls, files or system calls; every loop is bounded by a limit of
the standard or by a size passed in; every array is passed in through a view (`ArrayView`,
`StridedView`). Errors are plain `Status` values (`core/status.hpp`). The coefficients are
`std::int32_t`; the transform computes in `std::int64_t` and stores 32-bit results, which the
limits of table 3-1 assure (checked by the harnesses on the extreme patterns of the largest
depths). The software layer in `src/` is C++23 and returns `std::expected` errors.

## 3. Core files

| File | Contents | Clauses |
|---|---|---|
| `limits.hpp`, `status.hpp`, `contracts.hpp` | ranges, status values, contract checks | 3.2, 4.1, 4.2 |
| `array_view.hpp`, `strided_view.hpp` | views of caller memory: a block, and a row or column of an image | |
| `integer_math.hpp` | the floor of the equations, `floor_div_pow2`; `power_of_two` | 3.3.2 |
| `image_params.hpp` | `ImageParams`, `ImageGeometry`: limits, padded size, block count, the height a decoder infers | 3.2 |
| `padding.hpp` | padding to a multiple of eight and its removal | 3.2.5, 3.2.6 |
| `weights.hpp` | `Subband`, `SubbandWeights`, standard weights, BitShift, apply and remove a weight | 3.9, 4.1 |
| `dwt_int_1d.hpp` | forward and inverse 1-D integer DWT, boundary forms as written | 3.3.2, 3.4.2 |
| `dwt_2d.hpp` | one level (rows, then columns), three levels, and the inverses, in place | 3.5 to 3.8 |
| `dwt_bounds.hpp` | bounds of the coefficients of the integer DWT, used by the decoder to refuse | 3.3, 3.5, 3.7, 3.9 |
| `subbands.hpp` | place of the ten subbands, scaling by the weights, the 64 positions of a block | 3.7, 3.9, 4.1 |
| `frame_transform.hpp` | integer decorrelation of a frame and its inverse | 3.2 to 3.9 |
| `segment_buffer.hpp` | `SegmentBuffer`, segments of an image, gather and scatter of blocks | 4.1 |
| `header.hpp` | the segment header: Parts 1A, 1B, 2, 3 and 4, writer and reader | 4.2 |
| `bit_depths.hpp`, `dc_coder.hpp`, `ac_depth_coder.hpp`, `gaggle_coder.hpp` | bit depths, coding of the DC coefficients and of the AC bit depths | 4.1, 4.3, 4.4 |
| `bpe_words.hpp`, `bpe_encoder.hpp` | the words of the bit-plane coder and their entropy coding | 4.5 |
| `code_word.hpp` | a code word of at most 8 bits and a reader of the printed form | |
| `dc_tables.hpp` | tables 4-8, 4-9, 4-10 (q', option identifiers, heuristic selection) | 4.3, 4.4 |
| `bpe_tables.hpp` | tables 4-11 to 4-18 (word lengths, symbols, codes, identifiers) | 4.5.3 |
| `segment_encoder.hpp` | the coded segment and the ways to end it | 4.1 to 4.5 |
| `segment_decoder.hpp` | the decoder of a coded segment (derived) | 4.1 to 4.5 |
| `bit_sink.hpp`, `bit_packer.hpp`, `bit_reader.hpp` | the bit sink of the coders, a sink into caller memory, the bit source of the decoder | |

The software layer (C++23, `src/`):

| File | Contents | Clauses |
|---|---|---|
| `dwt_float.hpp` | 9/7 float DWT in `double`, rounding with the tie rule at one named point | 3.1, 3.3.1, 3.4.1, 3.5 to 3.8 |
| `reconstruction.hpp` | the informative reconstruction of G120.1 4.4 | informative |
| `ccsds122.hpp` | frame API: policies, `compress_frame`, `BandEncoder`, `decode_band_segment`, `decompress_frame` | 4.1, 4.2 |
| `raw_image.hpp` | raw sample files of the tools | |

The tools are `main/compress.cpp` and `main/decompress.cpp` ([tools](tools.md)).

The 2-D transform is frame based: the whole padded image is held in a caller array of
`padded_width * padded_height` coefficients by rows (pitch = padded width) and transformed in
place, with one scratch line of `max(padded_width, padded_height)` coefficients
(`dwt_scratch_size`). A level on a region of `w x h` coefficients does the 1-D DWT of each row
(low-pass half to the left, high-pass half to the right) and then of each column of the region
(low-pass half to the top, high-pass half to the bottom); the next level takes the top-left
quarter. The ten subbands end where figure 3-2 puts them (`subband_region`).

A block (4.1) is the 64 coefficients named by tables 4-1 and 4-2. In this implementation they are
numbered 0 to 63 in the order of the standard: 0 is the DC coefficient; 1 to 3 are p0, p1, p2; 4
to 15 are the members of C0, C1 and C2; 16 to 63 are the members of H00, H01, H02, H03, H10, ...,
H23. A `SegmentBuffer` holds S blocks one after another in caller memory. Blocks are taken in the
raster scan of their DC coefficients in LL3.

## 4. Harnesses

Each harness has an input format (`fuzz/format_<name>.hpp`, parse and serialize), an output
function (`fuzz/output_<name>.hpp`, which checks the properties and returns text, shared by the
harness and by `main/check_expected.cpp`) and a generator of hand-made cases
(`main/gen_*_samples.cpp`). Expected outputs in `sample/out/` are worked out by hand from the
equations and tables and typed into the generator; the printed tables and the Green Book headers
are typed twice, once in the core and once in `fuzz/literal_*.hpp`.

| Harness | Module | Properties |
|---|---|---|
| `fuzz_tables` | `dc_tables`, `bpe_tables` | equal to the literal tables; prefix-free codes, Kraft sums, permutations, derived columns, monotone heuristic; exhaustive |
| `fuzz_params` | `image_params`, `padding`, `weights`, `integer_math` | limits of table 3-1, padded geometry, height inferred from blocks, padding and its removal, table 3-4, floor |
| `fuzz_dwt_int` | `dwt_int_1d` | equals two references (general form on the extended signal; lifting scheme of annex D of the Green Book); perfect reconstruction both ways; every small signal |
| `fuzz_dwt2d` | `dwt_2d`, `subbands`, `weights` | equals the 2-D reference built from the 1-D one; subbands tile the image; weights; reconstruction; extremes of depth 25 fit 32 bits |
| `fuzz_blocks` | `subbands`, `segment_buffer` | every coefficient of a block is the one tables 4-1 and 4-2 name; blocks cover each position once; any segmentation rebuilds the image |
| `fuzz_header` | `header` | equals a literal bit-string writer and reader; truncation, reserved bits, uniqueness; the six Green Book headers |
| `fuzz_depths` | `bit_depths`, `ac_depth_coder` | the bit depths equal their definitions; the coded AC bit depths decode to them |
| `fuzz_dc` | `dc_coder` | quantization by table 4-8 and equations 15 to 17; the bits decode to the quantized coefficients and their added planes |
| `fuzz_gaggle` | `gaggle_coder` | the mapping of equation 19; the option of every gaggle is the one of the selection rules; the bits decode to the sequence |
| `fuzz_bpe_words` | `bpe_words` | the words of every plane equal those of a literal model |
| `fuzz_bpe` | `bpe_encoder` | the bits equal those of the literal model; a limit gives a prefix of the unlimited stream |
| `fuzz_segment` | `segment_encoder` | a whole segment equals, bit for bit, the one of the reference model |
| `fuzz_decode` | `segment_decoder` | decode first: arbitrary bytes; deterministic; end position exact; re-encoded without loss gives the same coefficients |
| `fuzz_truncate` | `segment_decoder` | every prefix of a coded segment decodes; the known part of each coefficient only grows |
| `fuzz_roundtrip` | decoder, `frame_transform` | lossless round trip of whole images through segments and consumed bytes |
| `fuzz_dwt_float` | `dwt_float` | the float DWT and the rounding against a `long double` model, within a tolerance; every tie rule on exact halves |
| `fuzz_band_interface` | `ccsds122` | whole band equals rows in pieces; contiguous table; each segment decodes alone and chains by consumed bytes |
| `fuzz_frame` | `ccsds122`, `reconstruction` | the frame under every policy, the examples of G120.1 4.4, cut streams, arbitrary bytes |
| `fuzz_adapters` | `raw_image` | raw files: sample sizes, byte orders, signs, refusals |
| `fuzz_extremes` | whole segment | the extreme sizes of the standard, built from a few seed bytes |
| `fuzz_reference_selftest` | `reference/` | the reference model against hand-worked cases |

The reference model of `fuzz/reference/` is a literal transcription of the text that shares no
code with the core.

## 5. Running the tests

```sh
devtool/bin/dco-run check bin-dev
```

configures, builds and runs the tests. A harness can also be run by hand with
`ccsds122x0b2_fuzz_<name> ccsds122x0b2/sample/in/fuzz_<name>/manual`.

## 6. Shared code

Nothing here includes another standard. Some small helpers are local copies of those of
`ccsds124x0b1`, unchanged but for the namespace:

- `src/core/array_view.hpp`
- `fuzz/test_support.hpp` (`require`)
- `main/gen_support.hpp`, `main/gen_expected.hpp`
- `main/check_expected.cpp` (adapted)
- `main/tool_support.hpp` (generic parts)

`main/verify_report.hpp` is a copy of the one of `ccsds121x0b3`, with `info()`. `contracts.hpp`,
`status.hpp` and `limits.hpp` follow the pattern of the `ccsds124x0b1` ones with their own content.

## 7. Published test data

Some images of the published test data come in a one-octet and a two-octet version. For three of
them, the expected outputs were corrected in the one-octet version only. The outputs of this
implementation match the corrected ones.
