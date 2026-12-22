# CCSDS 123.0-B-2 overview

<div class="downloads" data-standard="ccsds123x0b2"><a href="https://github.com/uab-dco/open_ccsds/releases/latest">Download the latest release</a></div>

CCSDS 123.0-B-2, Low-Complexity Lossless and Near-Lossless Multispectral and Hyperspectral Image
Compression, predicts each sample of a cube from its neighbors in the same and in previous bands
and codes the prediction errors with one of three entropy coders.

This implementation covers the standard with its corrigenda 1 to 3: compressor and decompressor,
the three entropy coders, lossless and near-lossless compression and every header option. It gives
a C++23 library over a hardware-ready C++17 core, and command-line tools. It lives in the namespace
`ccsds123`.

To compress images or to use the library, start with
[the library interface and the tools](tools.md). The rest of this page is for developers: it
follows the layers (section 1) and the map of the standard to the code (2), then the predictor and
its memory (3 to 5), the processing order and the two directions (6 to 8), bit streams, parameters
and build options (9 to 11), the module interfaces (12) and the tests (13). The headers under
`src/core/` are the exact form of the interfaces between modules.

## Use in your project

- Link the target `dco::ccsds123x0b2` from a CMake project that includes the repository
- The full setup, and the examples of the other standards, are in "Reuse and extend" on the documentation site
- This program compresses synthetic data, decompresses it and compares

`CMakeLists.txt`, after the `add_executable(my_app main.cpp)` of your project:

```cmake
add_subdirectory(${OPENCCSDS_DIR} open_ccsds EXCLUDE_FROM_ALL)
target_link_libraries(my_app PRIVATE dco::ccsds123x0b2)
```

`main.cpp`:

```cpp
#include <ccsds123x0b2/ccsds123.hpp>

#include <cstdint>
#include <cstdio>
#include <vector>

// Working memory for the default, sample-adaptive coder. The hybrid coder needs more arrays.
struct Memory {
    std::vector<ccsds123::Sample> representatives, central_differences;
    std::vector<ccsds123::WeightVector> weights;
    std::vector<ccsds123::ErrorLimitPair> error_limits;
    std::vector<ccsds123::SampleAdaptiveBandState> states;

    explicit Memory(const ccsds123::WorkspaceSizes &n)
        : representatives(n.representatives), central_differences(n.central_differences),
          weights(n.weights), error_limits(n.error_limits), states(n.sample_adaptive_states) {}

    ccsds123::Workspace view() {
        ccsds123::Workspace workspace;
        workspace.representatives = representatives;
        workspace.central_differences = central_differences;
        workspace.weights = weights;
        workspace.error_limits = error_limits;
        workspace.sample_adaptive_states = states;
        return workspace;
    }
};

int main() {
    constexpr std::uint32_t nx = 32, ny = 32, nz = 4;
    std::vector<ccsds123::BandParams> bands(nz); // per-band parameters, all defaults
    ccsds123::Parameters params;                 // defaults: lossless
    params.image = {.nx = nx, .ny = ny, .nz = nz, .dynamic_range = 12};
    params.predictor.bands = {bands.data(), bands.size()};
    const ccsds123::RawFormat format; // BSQ, big endian, 2 bytes per sample

    std::vector<std::uint8_t> raw(ccsds123::raw_image_size(params.image, format));
    for (std::size_t i = 0; i < raw.size(); i += 2) {
        raw[i + 1] = static_cast<std::uint8_t>(i / 2 % 200);
    }

    const auto sizes = ccsds123::compression_sizes(params);
    if (!sizes) {
        return 1;
    }
    Memory encoder(sizes->workspace);
    std::vector<std::uint8_t> stream(sizes->compressed_bytes);
    const auto size = ccsds123::compress(params, raw, format, encoder.view(), stream);
    if (!size) {
        return 1;
    }
    stream.resize(*size);

    // The decompressor takes every parameter from the header. A stream with supplementary
    // tables also needs memory.tables and memory.table_elements.
    const auto header = ccsds123::read_sizes(stream);
    if (!header) {
        return 1;
    }
    std::vector<ccsds123::BandParams> read_bands(header->image.nz);
    ccsds123::HeaderMemory memory;
    memory.bands = {read_bands.data(), read_bands.size()};
    ccsds123::Parameters read;
    if (!ccsds123::read_parameters(stream, memory, read)) {
        return 1;
    }
    const auto needed = ccsds123::decompression_sizes(read);
    if (!needed) {
        return 1;
    }
    Memory decoder(needed->workspace);
    std::vector<std::uint8_t> decoded(ccsds123::raw_image_size(read.image, format));
    if (!ccsds123::decompress(stream, memory, format, decoder.view(), decoded) || decoded != raw) {
        return 1;
    }
    std::printf("123: %zu bytes to %zu bytes, OK\n", raw.size(), stream.size());
}
```

## 1. Layers

```
main/            thin command-line tools                                            C++23
   |
src/*.hpp        software library: the minimal public interface with caller         C++23
   |             provided memory and std::expected; raw sample files; adapters
   |             from the common bit packer to the bit streams of the core
   |
src/core/        hardware-ready core: calculation stages, state, processing         C++17
src/block_adaptive/  order, pipeline, entropy coders, header
```

Dependencies point downwards only. The core includes only its own headers, C++17 standard headers
that need no heap (`<array>`, `<cstdint>`, `<cstddef>`, `<type_traits>`, `<utility>`,
`<cassert>`) and, if it ever needs it, the hardware-ready part of `common/`. It never includes the
C++23 part of `common/` or the library layer. A hardware design goes on top of the core, next
to the library.

Rules of the core: no heap, no recursion, no exceptions, no virtual calls, no files and no system
calls; loops with bounds known from the parameter limits; fixed storage in objects, and every
array whose size depends on the image passed in by the caller as an `ArrayView`. Errors are plain
`Status` values (`core/status.hpp`). The library turns them into `std::expected<T, Status>` (or
an error enumeration of its own that contains them) at its public interface.

Each module of the core is compiled as strict C++17 by its `main/cxx17_check_<module>.cpp`
(`CMakeLists.txt` of this directory) and, through the harnesses, also as C++23.

## 2. What the standard defines and where it is

| Standard | Contents | Code |
|---|---|---|
| Section 3 | image, dynamic range, supplementary tables | `core/image_params.hpp`, `core/header_params.hpp` |
| Section 4 | predictor | `core/predictor_math.hpp` (stages), `core/predictor.hpp` (state and flow) |
| 4.2 to 4.10 | predictor parameters | `core/predictor_params.hpp` |
| 5.2, 5.4.3 | encoder parameters | `core/encoding_params.hpp` |
| 5.3 | header | `core/header_writer.hpp`, `core/header_reader.hpp` (header module) |
| 5.4.1, 5.4.2 | input sequence and its order | `core/symbol.hpp`, `core/sequence.hpp` |
| 5.4.3.2 | sample-adaptive coder | `core/sample_adaptive_coder.hpp` |
| 5.4.3.3, annex B | hybrid coder | `core/hybrid_tables.hpp`, `core/hybrid_encoder.hpp`, `core/hybrid_decoder.hpp` |
| 5.4.3.4, CCSDS 121.0-B-2 | block-adaptive coder | `block_adaptive/`, `core/block_adaptive_coder.hpp` |

Parameter ranges are named constants in `core/limits.hpp`, each with its clause. The numeric
values of the parameter enumerations are the codes of the header fields.

## 3. Calculation stages

The predictor processes one sample at a time. Each stage is a pure function of its arguments in
`core/predictor_math.hpp`, tagged with its clause; `core/predictor.hpp` calls them in this order.

| # | Stage | Clause | Needs | Gives |
|---|---|---|---|---|
| 1 | neighbor fetch | 4.4, 4.5 | memories | `Neighborhood` |
| 2 | local sum | 4.4 | neighborhood, sum type | sigma |
| 3 | local difference vector | 4.5.2, 4.5.3 | neighborhood, sigma, differences of bands z-1 to z-P* | Uz(t) |
| 4 | predicted central local difference | 4.7.1 | Wz(t), Uz(t) | d-hat |
| 5 | high-resolution prediction | 4.7.2 | d-hat, sigma, R | s-breve |
| 6 | double-resolution and predicted sample | 4.7.3, 4.7.4 | s-breve, or sz-1(0) at t = 0 | s-tilde, s-hat |
| 7 | maximum error | 4.8.2.1 | error limits, s-hat | m |
| 8 | quantizer (compression) | 4.8.1 | sz(t) - s-hat, m | q |
| 8' | inverse mapping (decompression) | 4.11 | delta, s-hat, s-tilde, m | q |
| 9 | mapping (compression) | 4.11 | q, s-hat, s-tilde, m | delta |
| 10 | clipped bin center | 4.9.2 eq. 48 | s-hat, q, m | s' |
| 11 | sample representative | 4.9 | s', q, m, s-breve | s'' |
| 12 | central local difference | 4.5.1 | s'', sigma | dz(t) |
| 13 | prediction error and weight update | 4.10 | s', s-tilde, Uz(t), t | Wz(t+1) |
| 14 | state write | | s'', dz(t) | memories |

Stages 1 to 7 and 10 to 14 are the same in both directions. At t = 0 stages 2 to 5, 12 and 13 do
not exist, the maximum error is taken as 0 and the weights are
initialized (4.6.3) instead of updated.

What a stage produces for a sample is visible to the caller in `SampleValues`
(`core/sample_values.hpp`).

## 4. State, where it lives and how large it is

The predictor object holds only parameters and the shapes of its memories (fixed size). All state
that grows with the image is in four caller-owned arrays (`PredictorMemory`), with sizes given by
`make_predictor_memory_layout(image, P, order)`. Their contents need no initialization.

| Memory | Element (storage / bits needed) | BI order | BSQ order |
|---|---|---|---|
| sample representatives s'' | int64 / D | min(2, NY) x NZ x NX | min(2, NZ) x NY x NX |
| central local differences d | int64 / D + 3 | min(Pring, NZ) x NX | min(Pring, NZ) x NY x NX |
| weight vectors W | 18 x int32 / 18 x (Omega + 3) | NZ | 1 |
| error limits in force | 2 x uint16 | NZ | NZ |

Pring is the smallest power of two that is at least P + 1 (so at most 16). All ring indices are
masks, never a modulo by an arbitrary number. Example: NX = 1024, NZ = 256, P = 3, BI order
takes 4 MiB of representatives, 32 KiB of differences and 18 KiB of weights.

Outside the predictor:

- Per-band parameters: `BandParams[NZ]` (96 bytes each), read by the predictor, owned by the
  caller, unchanged while it runs.
- Queue between predictor and entropy coder: `SymbolQueue`, 4 symbols.
- Sample-adaptive coder: per band an accumulator and a counter (one band's worth is enough in
  BSQ order). A 64-bit accumulator is ample: D + gamma* is at most 43 (the coder module states
  the exact bound).
- Hybrid coder: per band a high-resolution accumulator (below 2^(D + 2 + gamma*), at most 45
  bits) and counter, plus the 16 active prefixes, which are shared by all bands (5.4.3.3.3.3.2).
- Block-adaptive coder: one block of J (at most 64) values and the counters of the zero-block run;
  no memory that grows with the image.
- Hybrid decompression only: `sequence_length()` values of 32 bits, because the body is decoded
  from its end (section 8).

Each coder defines its per-band state type and takes it as an `ArrayView` in its `init`.

## 5. Neighbor interface

`core/neighborhood.hpp` is the only place where the calculations meet the storage of neighboring
samples. `read_neighborhood()` returns a `Neighborhood` record with the representatives W, NW, N,
NE of band z, the W value of band z-1 on the first frame (used by narrow local sums), and the
edge flags. Values that do not exist at an edge are zero and are not used. The central local
differences of the previous bands are read from their window by the stage that builds Uz(t).

## 6. Processing order, kept apart from the math

`core/sequence.hpp` turns the loop nests of 5.4.2 into `SequenceCursor`, a state machine over the
slots of the entropy coder input sequence: mapped indices and, with periodic updating, the error
limit values at the start of each update period. It steps forwards and backwards.

The predictor processes samples in the order of the sequence. The standard does not require this
(5.4.2.1 note 3); it avoids reordering buffers. The order affects exactly one thing in the
predictor: the shapes of the two windows of section 4. The calculations address samples by
(z, y, x) in both orders, and the same predictor results come out of every order.

## 7. Queue between predictor and entropy coder

Compression (`compress_body` in `core/pipeline.hpp`):

```
SequenceCursor --slot--> produce_symbol (predictor)  --Symbol-->  SymbolQueue
                              ^                                       |
                        ImageSource, LimitSource                      v
                                                   encoder.encode(symbol, sink)
                          after the last slot:     encoder.finish(sink)
afterwards, by the owner of the sink:              append_fill_bits(sink, B)
```

A `Symbol` is a `Slot` (kind and coordinates) and a value. Periodic error limit values pass
through the same queue: the predictor side loads them into the predictor and forwards them to
the coder. In software the two sides take turns; in hardware the queue is a stream between two
processes. The predictor never waits for anything the entropy coder produces.

## 8. Decompression and its feedback loop

The loop that cannot be broken is inside the predictor: the prediction of a sample needs the
representatives of samples reconstructed just before it. No entropy decoder needs anything from
the predictor, since the statistics of all three coders depend only on the coded values.

Sample-adaptive and block-adaptive (`decompress_body`):

```
SequenceCursor --slot--> decoder.decode(slot, source) --Symbol--> SymbolQueue
                                                                      |
                             ImageSink <-- consume_symbol (predictor) <
                                            (error limit: set_error_limit;
                                             mapped index: decompress, feedback inside)
```

Hybrid, two passes, because the body is decoded from its end (5.4.3.3.1):

1. `decode_body_backward`: `decoder.begin` reads the tail; then the cursor runs from the last
   slot to the first one and `decoder.decode_previous` stores each value in a buffer, at the
   index of its slot.
2. `reconstruct_body`: the cursor runs forwards and the predictor consumes the buffer.

The library keeps this buffer in the caller's workspace.

## 9. Bit streams

The core has no bit packer. Coders and header are templates over the minimal streams of
`core/entropy_interface.hpp`: a bit sink (`write_bits(value, count)`, `bit_count()`), a forward
source (`peek_bits`, `skip_bits`, `overrun`) and a backward source (`peek_bits_backward`,
`skip_bits_backward`, `overrun`). At most 32 bits per call. The first bit of the compressed
image is the most significant bit of its first byte. `fuzz/simple_bit_stream.hpp` implements the
three bit by bit; every harness of a coder or of the header uses it. The library layer adapts the
hardware-ready bit packer and unpacker of `common/` to these streams
(`bit_stream_adapters.hpp`), and a harness compares the adapters with the simple streams.

Errors on the streams are sticky: a sink that overflows drops bits and remembers it; a source
returns zeros past its end and reports `overrun()`. The decompression pipeline reports
`Status::TruncatedData`.

## 10. Parameters and the header

- `ImageParams` (dimensions, D, signedness), `PredictorParams` with `FidelityParams` and one
  `BandParams` per band, `EncodingParams` with the three coder parameter sets, `HeaderParams`
  (user-defined data, supplementary tables, which optional header elements are present).
- Validation: `validate_image_params`, `validate_predictor_params`, `validate_encoding_params`
  (includes "no periodic updating with BSQ"), `validate_hybrid_initial_accumulators`
  (compression only), `validate_header_params`. Call them in this order; each assumes the ones
  before returned `Ok`. The predictor's `init` repeats the image and predictor validation.
- Values that a parameter combination does not use are ignored, not validated.
- Values the header does not carry. A table that the header may omit (weight initialization,
  weight exponent offsets, damping, offset, accumulator initialization) is side information that
  the decompressor's caller supplies. The header reader writes only the fields that the header
  carries and leaves the others as the caller set them; it returns
  `Status::MissingSideInformation` when a table is needed, absent, and the caller did not declare
  that it supplies it.
- `Sample Representative Flag = 0`: Theta is not in the header; the reader sets Theta = 0, which
  gives the same results because every damping and offset is zero.
- Periodic error limit values are not parameters: compression takes them from a `LimitSource`,
  decompression from the body. The initial hybrid accumulators are needed by compression only.

## 11. Build-time feature selection

`core/config.hpp`: a configuration type with `kMaxPredictionBands`, `kFullPredictionMode` and
`kNearLossless`; `AllFeatures` is everything. `Predictor<Config>` removes the logic of a missing
feature with `if constexpr` and rejects parameters that need it with
`Status::UnsupportedByConfiguration`. For parameters it accepts, every configuration gives the
same results. The entropy coders are separate types: a build includes the ones it uses.

## 12. Modules and interfaces

Besides the shared headers of the core (limits, status, contracts, parameters, sequence, pipeline
and the stream and symbol interfaces), each module has its own files, named after it: headers,
harnesses `fuzz/fuzz_<module>*.cpp` with formats `fuzz/format_<module>*.hpp` and reference models,
a case generator `main/gen_<module>_samples.cpp` with cases under
`sample/in/fuzz_<module>*/manual/` and the inventory `doc/vectors-<module>.md`, and a C++17 check
`main/cxx17_check_<module>.cpp`.

| Module | Headers |
|---|---|
| predictor | `core/predictor.hpp`, `predictor_memory.hpp`, `neighborhood.hpp`, `predictor_math.hpp` |
| header | `core/header_writer.hpp`, `core/header_reader.hpp` |
| sample_adaptive | `core/sample_adaptive_coder.hpp` |
| hybrid | `core/hybrid_tables.hpp`, `core/hybrid_encoder.hpp`, `core/hybrid_decoder.hpp` |
| block_adaptive | `block_adaptive/*.hpp`, `core/block_adaptive_coder.hpp` |
| tools | `src/*.hpp` (library layer), `main/compress.cpp`, `main/decompress.cpp` |

### 12.1 Header

- `write_header(image, predictor, encoding, header, sink)`: all parameters already validated.
  Each header part is a whole number of bytes (5.3.1.1 note 2); fill bits are zeros.
- `read_header(source, caller memory, image, predictor, encoding, header)` returns a `Status`.
  The sizes of the per-band tables are only known after the first fields, so `read_header_sizes()`
  reads those first and says how much memory the caller has to give. `read_header` accepts any
  input without asserting and returns `InvalidCodedData`, `TruncatedData`, `InsufficientMemory` or
  `MissingSideInformation`; reserved fields with other values than the standard sets are invalid.
  The parameters it returns pass the validate functions.
- The elements of supplementary tables can be numerous (NZ x NX): their storage is caller memory.

### 12.2 Sample-adaptive coder

- `SampleAdaptiveEncoder` and `SampleAdaptiveDecoder` (forward), as in `entropy_interface.hpp`.
- `init(image, fidelity, encoding, state memory)`: DA and DR of `FidelityParams` are the widths
  of the error limit values, which do not touch the statistics (5.4.3.2.4.1).
- `is_first_index_of_band()` marks the uncoded delta_z(0). Statistics are per band: one state
  per band in BI order, one in BSQ order is enough.

### 12.3 Hybrid coder

- `HybridEncoder` (forward) and `HybridDecoder` (backward), as in `entropy_interface.hpp`.
- The encoder takes the initial accumulators (`HybridParams::initial_accumulators`); the decoder
  does not need them.
- `finish()` writes the flush words, the final accumulators (2 + D + gamma* bits, which can
  exceed 32, so two calls) and the final '1' bit. `begin()` of the decoder starts by skipping
  the zero fill bits backwards up to that '1' bit (fewer than 8 B of them).

### 12.4 Block-adaptive coder

Self-contained: namespace
`ccsds123::block_adaptive`, files under `src/block_adaptive/`, which include nothing of this
project outside that directory (its own status enumeration, parameters and limits). Only the
configuration that 123.0-B-2 uses: preprocessor bypassed (5.4.3.4.2.2), no reference samples.

- `Params`: resolution n (here D), J, r, restricted code options flag.
- `Encoder`: `init(params)`; `encode(sample, sink)` takes one n-bit value; `finish(sink)` pads
  the last block with zeros (5.4.3.4.2.7) and writes what is pending.
- `Decoder` (forward): `init(params, number of samples)`, needed because zero-block runs and the
  padding depend on the length of the sequence; `decode(source, sample)`; `finish(source)`.
- Adapter `core/block_adaptive_coder.hpp` (outside the self-contained directory):
  `BlockAdaptiveEncoder` and `BlockAdaptiveDecoder` with the interface of
  `entropy_interface.hpp`, built from `ImageParams`, `EncodingParams` and `sequence_length()`.
  Error limit values are ordinary values of this sequence, coded with n = D bits; the predictor
  rejects a decoded limit that does not fit DA or DR.

### 12.5 Library layer and tools

- `src/*.hpp`, C++23, namespace `ccsds123`: one public header with the minimal interface
  (compress, decompress and what is needed to size the caller's memory), `std::expected`,
  caller-provided memory; sample layouts of raw files (BSQ, BIP, BIL, byte orders) with
  `common/sample_io.hpp`; adapters from the common bit packer to the streams of section 9.
- `main/compress.cpp`, `main/decompress.cpp`: thin tools over the public header. The STL is
  allowed there. The public header, the form of the command line and what a decompressor must be
  given are described in `doc/tools.md`.
- The decode-first fuzzer of the whole compressed stream belongs to this module.

## 13. Testing

The testing methodology is common to the repository (`devtool/doc/methodology/testing.md`). Cases
are input files of the fuzz harnesses, run by the replay driver under ctest. The hand-made cases
are listed in `vectors-predictor.md`, `vectors-header.md`, `vectors-sample_adaptive.md`,
`vectors-hybrid.md`, `vectors-block_adaptive.md` and `vectors-tools.md`. Helpers that harnesses
share: `fuzz/test_support.hpp`, `fuzz/simple_bit_stream.hpp`, `fuzz/predictor_case.hpp` (valid
parameter sets from bytes, with sample data) and `fuzz/raw_coder.hpp` (a coder that does not
compress, to run the pipeline).

`main/verify_samples.cpp` runs the library over external vectors under `sample/private/`, which
are not part of the repository (ctest label `samples`, one test per set, skipped when the vectors
are absent).

```sh
devtool/bin/dco-run check bin-dev     # configure, build and test
```

## 14. Published test data

Two of the 2038 images of the published test data declare lossless compression with nonzero sample
representative offsets, which clause 4.9.1.2 does not allow for it. With only those fields set to
zero, both pass the comparison.
