# Examples per standard

- Each one compresses synthetic data, decompresses it and compares
- One `main.cpp` each
- Change the target in `target_link_libraries` to match

## CCSDS 121.0-B-3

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

## CCSDS 122.0-B-2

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

## CCSDS 122.1-B-1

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

## CCSDS 123.0-B-2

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

## CCSDS 124.0-B-1

```cpp
#include <ccsds124x0b1/ccsds124.hpp>

#include <array>
#include <cstdint>
#include <cstdio>
#include <vector>

int main() {
    constexpr std::uint32_t length = 64; // F, bits per input vector
    constexpr std::size_t bytes = ccsds124::vector_bytes(length);

    std::vector<std::uint32_t> encoder_memory(ccsds124::compressor_memory_words(length));
    std::vector<std::uint32_t> decoder_memory(ccsds124::decompressor_memory_words(length));
    const std::array<std::uint8_t, bytes> mask{}; // initial mask M_0

    ccsds124::Compressor compressor;
    ccsds124::Decompressor decompressor;
    if (!compressor.init(length, mask, encoder_memory) ||
        !decompressor.init(decoder_memory, length)) {
        return 1;
    }

    std::size_t total = 0;
    for (unsigned t = 0; t < 100; ++t) {
        std::array<std::uint8_t, bytes> input{0xA5};
        input[bytes - 1] = static_cast<std::uint8_t>(t);
        // Robustness level 1: the first two cycles must send the mask and the vector.
        const ccsds124::CycleParams cycle{
            .robustness = 1, .send_mask = t <= 1, .uncompressed = t <= 1};

        std::array<std::uint8_t, ccsds124::max_packet_bytes(length)> packet{};
        const auto size = compressor.compress(cycle, input, packet);
        if (!size) {
            return 1;
        }
        total += size->bytes;

        std::array<std::uint8_t, bytes> decoded{};
        const auto result = decompressor.decompress(std::span(packet).first(size->bytes),
                                                    {.known = true, .lost = 0}, decoded);
        if (!result || !result->vector_delivered || decoded != input) {
            return 1;
        }
    }
    std::printf("124: %zu bytes to %zu bytes, OK\n", 100 * bytes, total);
}
```
