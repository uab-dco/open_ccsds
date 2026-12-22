# CCSDS 121.0-B-3 overview

<div class="downloads" data-standard="ccsds121x0b3"><a href="https://github.com/uab-dco/open_ccsds/releases/latest">Download the latest release</a></div>

CCSDS 121.0-B-3 (August 2020), Lossless Data Compression, is the general-purpose lossless coder of
CCSDS. A preprocessor turns a sequence of samples into non-negative values that are usually small,
and an adaptive entropy coder (Rice coding with a choice of code options per block) writes them.

This implementation gives a C++23 library over a hardware-ready C++17 core, and command-line tools
that compress and decompress files. It lives in the namespace `ccsds121`.

To compress files, start with the [command-line tools](tools.md). To use it from your own code,
start with `src/ccsds121.hpp`. The rest of this page is for developers: the layout of the
directory (section 1), the layers (2), how values are represented (3), the files and their
interfaces (4), the data flow (5), the shared code (6) and the tests (7).

## Use in your project

- Link the target `dco::ccsds121x0b3` from a CMake project that includes the repository
- The full setup, and the examples of the other standards, are in "Reuse and extend" on the documentation site
- This program compresses synthetic data, decompresses it and compares

`CMakeLists.txt`, after the `add_executable(my_app main.cpp)` of your project:

```cmake
add_subdirectory(${OPENCCSDS_DIR} open_ccsds EXCLUDE_FROM_ALL)
target_link_libraries(my_app PRIVATE dco::ccsds121x0b3)
```

`main.cpp`:

```cpp
#include <ccsds121x0b3/ccsds121.hpp>

#include <cstdint>
#include <cstdio>
#include <vector>

int main() {
    const ccsds121::Params params{.resolution = 12}; // 12-bit unsigned samples
    constexpr std::uint32_t word_size = 1;           // output word, in bytes

    std::vector<std::int64_t> samples(1000);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        samples[i] = static_cast<std::int64_t>(2000 + i % 50);
    }

    std::vector<std::uint8_t> file(ccsds121::max_file_bytes(params, samples.size(), word_size));
    const auto size = ccsds121::compress_file(params, word_size, samples, file);
    if (!size) {
        return 1;
    }
    file.resize(*size);

    std::vector<std::int64_t> decoded(samples.size());
    if (!ccsds121::decompress_file(file, decoded) || decoded != samples) {
        return 1;
    }
    std::printf("121: %zu samples, %zu bytes, OK\n", samples.size(), file.size());
}
```

## 1. Layout

```
src/core/       hardware-ready core                                                   C++17
src/            software library: file, packets, CIP, sample layout, adapters         C++23
main/           tools (compress, decompress), case generators, the C++17 check, the
                expected-output check, verification over external vectors
fuzz/           harnesses, input formats (format_*.hpp), outputs (output_*.hpp), literal
                transcriptions of the text, reference model (reference/)
sample/in/      cases, one directory per harness;  sample/out/  expected outputs
doc/            this page, the tools, case inventories (vectors-*.md)
```

The root `CMakeLists.txt` registers the directory with one line
(`dco_add_project(ccsds121x0b3 DEPENDS common)`).

## 2. Layers

```
main/            thin tools                                                           C++23
   |
src/*.hpp        library: std::expected, caller memory, sample layouts, file format   C++23
   |
src/core/        parameters, code tables, primitives, preprocessor, block coder       C++17
```

Dependencies point downwards only. The core includes only its own headers and C++17 standard
headers that need no heap. It has no bit packer: every piece that writes or reads bits is a
template over a bit sink or a bit source (`core/stream_interface.hpp`), and it knows no bytes.
Rules of the core: no heap, recursion, exceptions, virtual calls, files or system calls; loops
bounded by the parameter limits; memory whose size is not fixed is passed in by the caller. Errors
are plain `Status` values (`core/status.hpp`); the library returns `std::expected` values.

The packaging (file header, CIP fields, packets) is in the core too, as strings of bits; the bytes
are the library's (`src/ccsds121.hpp`, `src/sample_layout.hpp`).

## 3. Representation

- A sample is a signed 64-bit integer in the core (`std::int64_t`): it holds an n-bit sample of
  either sense for every n up to 32, and the difference of two. A preprocessed sample is an
  unsigned 32-bit integer (0 to 2^n - 1).
- A block is passed as an `ArrayView<const std::uint32_t>` of J preprocessed samples. For a block
  with a reference sample, the first element is the place of that sample, whose preprocessed value
  is 0 (2.2, 3.4.1, 3.5.1).
- Bit order is that of 1.5.2: the first bit written is the first bit transmitted and the most
  significant bit of a field.
- The number of zeros of an FS codeword is a 64-bit integer. The longest codeword of a sample
  (n = 32, k = 0) has 2^32 - 1 zeros; the second-extension codeword of a pair can have up to about
  2^65 zeros, which no encoder chooses (a block that costs so much is coded with the no-compression
  option) and which the core handles by saturation (`core/second_extension.hpp`).

## 4. Core files

Parameters, tables and primitives:

| File | Contents | Clauses |
|---|---|---|
| `limits.hpp`, `status.hpp`, `contracts.hpp` | ranges, status values, contract checks | 3.1.6, 4.3, table 3-2, table 5-1 |
| `array_view.hpp`, `stream_interface.hpp` | a view of caller memory; what a bit sink and a bit source are, with traits (local copies, section 6) | |
| `params.hpp` | `Params` (n, J, r, set, sense, preprocessor mode) and `validate_params`; where the sense and the preprocessor must agree, one function (`is_sense_allowed`) | 3.1.6, 4.3, 5.2.1.1, 6.3.3.5.2.2 |
| `id_table.hpp` | table 5-1 as constant data, `column_of`, `id_code`, `read_id` | 5.2.1 |
| `fs_code.hpp` | FS codewords of any length, written and read in pieces of 32 bits | 3.2 |
| `mapper.hpp` | the prediction error mapper, theta, its inverse (Green Book 5.4) | 4.4 |
| `second_extension.hpp` | gamma of a pair, its inverse (Green Book 5.4 and table 5-1) | 3.4 |
| `zero_block.hpp` | segments of an interval, the codeword of a run (ROS), its inverse, the all-zeros test of a block | 3.5, table 3-2 |
| `predictor.hpp` | `SampleSchedule` (place of a sample in its block and interval), `Preprocessor`, `Postprocessor` | 4.2, 4.3, 5.2.2 |

Block coder and decoder:

| File | Contents | Clauses |
|---|---|---|
| `block_lengths.hpp` | length of the coded data set of each single-block option, 64-bit, saturating | 3.2 to 3.4, 3.6, 5.2 |
| `option_select.hpp` | the choice of 3.7, with the tie order in one function | 3.7 |
| `block_encoder.hpp` | `BlockEncoder`: preprocessor, blocks, runs of all-zeros blocks in segments, selection, writing | 3.5, 5.2 |
| `block_decoder.hpp` | `BlockDecoder`: the inverse, with its refusals | G120 5.4 |

Headers and packets:

| File | Contents | Clauses |
|---|---|---|
| `header_fields.hpp` | the preprocessor codes both headers carry, block size codes, `write_field`, `read_field` | 6.3.3.5.2, 7.2.2 |
| `file_header.hpp` | `FileHeader`, 96 bits written and read, reserved fields checked, `file_size_bytes` | 7.2 |
| `cip_fields.hpp` | the Source Data Field of the CIP: Grouping Data Length, CTI, interval, Preprocessor, Entropy Coder and Extended Parameters subfields, sequence flags | 6 |
| `packetizer.hpp` | `encode_packet`, `decode_packet`: l CDSes, reference sample first | 5.3 |

Library (C++23, `src/`): `ccsds121.hpp` (`compress_file`, `decompress_file`, `parse_file_header`,
`compress_packet`, `decompress_packet`, `write_cip`, `read_cip`, `max_file_bytes`,
`max_decodable_samples`), `sample_layout.hpp` (ceil(n/8) octets, both byte orders), `error.hpp`,
`bit_stream_adapters.hpp` (a local copy, section 6). Tools: `main/compress.cpp`,
`main/decompress.cpp` ([tools](tools.md)).

### Interfaces

The public interface is that of the library, `ccsds121.hpp`. Inside the core, modules call each
other through free functions or templates that return values or a `Status`, and classes have their
own methods (`SampleSchedule::advance`, the private predicted-value choice of `Preprocessor`). A
reader returns `Status::TruncatedData` when the stream ends inside the item and
`Status::InvalidCodedData` when what it read is something no encoder writes; both leave the decoder
to stop. A preprocessor or mapper call has no error: its inputs are contracts (asserted), because
the caller has already validated the parameters and the sample ranges.

## 5. Data flow (compression)

```
samples x (n bits)
   -> Preprocessor (predictor.hpp): predicted value, error, mapper     -> delta, reference flag
   -> block assembler (J samples; padding by the caller)
   -> block coder (block_encoder.hpp): lengths of all options, zero-run tracker,
      selection (tie order) -> CDS writer: ID (id_table), [reference], FS codewords (fs_code),
      split bits, second extension (second_extension), zero-block run (zero_block)
   -> sink
```

The decoder reads the same pieces: `read_id`, `read_fs` with a limit, `decode_zero_run`,
`pair_of_gamma`, `Postprocessor`.

## 6. Shared code

The directory depends on `common/` and `devtool/`. It includes nothing from another standard,
except in the harness `fuzz_equivalence_123`. Some small helpers are local copies of the files of
`ccsds124x0b1`, each saying so in its first comment.

| Copy | Changes in the copy |
|---|---|
| `src/core/array_view.hpp` | namespace; one sentence of the comment |
| `src/core/stream_interface.hpp` | namespace; two sentences of the comment |
| `src/bit_stream_adapters.hpp` | namespace; comment |
| `fuzz/test_support.hpp`, `fuzz/simple_bit_stream.hpp` | namespace |
| `main/gen_support.hpp`, `main/gen_expected.hpp` | names |
| `main/tool_support.hpp` | namespace; `describe()` is of this library |
| `main/verify_report.hpp` | namespace; the number of failure lines printed is limited |
| the loop in `CMakeLists.txt` | names |

## 7. Tests

Cases are harness inputs, run by the replay driver under ctest. The replay driver only checks the
properties of a harness. A harness can also define a text output for an input
(`fuzz/output_*.hpp`), and the test `ccsds121x0b3_expected` (`main/check_expected.cpp`) compares it
with `sample/out/<harness>/` for the cases that have an expected output. Those are worked out by
hand and written as text in the generators (`main/gen_*_samples.cpp`); the inventories are
`vectors-primitives.md`, `vectors-preprocessor.md`, `vectors-encoder.md`,
`vectors-container.md`, `vectors-library.md` and `vectors-equivalence.md`.

The literal coder of `fuzz/literal_encoder.hpp` follows the core's interpretation of the standard.
The reference model of `fuzz/reference/` shares no code with the core.

| Harness | Input format | Property |
|---|---|---|
| `fuzz_fs` | `format_fs.hpp` | the FS codeword of m (also 2^32 - 1 and 2^32, shape only), read back; refusals above a limit; truncation |
| `fuzz_mapper` | `format_mapper.hpp` | map equals the equation of 4.4; the inverse inverts; a bijection for n up to 8, near theta and the ends for larger n |
| `fuzz_second_ext` | `format_second_ext.hpp` | gamma equals the equation of 3.4.1 (saturation above 2^32); the inverse inverts; the rows of the Green Book table |
| `fuzz_zero_block` | `format_zero_block.hpp` | segments, runs and ROS equal a model made from the wording of 3.5; codewords of table 3-2; decoding and its refusals |
| `fuzz_ids` | `format_ids.hpp` | validation of every range of the parameters; table 5-1 against the text; prefix free and complete; reading of IDs and truncation |
| `fuzz_preprocessor` | `format_preprocessor.hpp` | places of the reference samples; deltas against a model; the postprocessor inverts |
| `fuzz_encoder` | `format_encoder.hpp` | the stream of the core equals the literal coder (every option as text, 3.7 choice, segments); the block boundary |
| `fuzz_roundtrip` | `format_encoder.hpp` | decode(encode) gives the samples and consumes the bits; every strict beginning of the stream is truncated |
| `fuzz_decode` | `format_decode.hpp` | decode first: refusals, no samples out of range, the consumed bits are a stream of their own, the samples code again and decode to themselves |
| `fuzz_cip` | `format_cip.hpp` | the CIP Source Data Field through the library: written as the literal headers give it, read back, refusals |
| `fuzz_container` | `format_container.hpp` | files and packets through the library: layout, round trips, truncation and refusals |
| `fuzz_adapters` | `format_adapters.hpp` | the bit streams over memory and the octet layout of samples against code that works one bit at a time |
| `fuzz_tools_roundtrip` | `format_tools_roundtrip.hpp` | what the tools do, as library calls: samples to octets, to a file and back |
| `fuzz_equivalence_123` | `format_encoder.hpp` | with the preprocessor absent, the same bits as the block-adaptive coder of the CCSDS 123 projects |
| `fuzz_reference_selftest` | `reference/selftest.hpp` | the reference model against itself and against hand-worked cases |

`main/verify_samples.cpp` runs the library over external vectors under `sample/private/`, which are
not part of the repository (ctest label `samples`, one test per set, skipped when the vectors are
absent). The test `ccsds121x0b3_verify_samples_selftest` runs that tool on synthetic vectors made
by `main/gen_verify_samples.cpp` with the reference model.

Contract checks (`core/contracts.hpp`) are named by what they assert (`assert_in_range`,
`assert_at_most`, `assert_not_negative`, `assert_index_in_bounds`, `assert_precondition` for a
condition that is already a single value): a condition written in the argument of a check would
add branches that no input can take and that the coverage reports as missed.

To build and run the tests: `devtool/bin/dco-run check bin-dev`.
