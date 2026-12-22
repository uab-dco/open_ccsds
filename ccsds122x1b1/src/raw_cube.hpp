// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_RAW_CUBE_HPP
#define CCSDS122X1B1_RAW_CUBE_HPP

// How a cube is held in a raw file or in memory (C++23). NOT in the standard: 122.1-B-1 starts at
// the samples of the cube and ends at the compressed image, and does not say how the samples reach
// the compressor. A raw cube is the NX x NY x NZ samples one after
// another and nothing else (no header, no padding), each sample in 1, 2 or 4 bytes, little or big
// endian, unsigned or two's complement over all its bytes (sign extended), in one of three orders:
//
//   BSQ  band sequential:           z, then y, then x     (x changes fastest)
//   BIP  band interleaved by pixel: y, then x, then z     (z changes fastest)
//   BIL  band interleaved by line:  y, then z, then x     (x changes fastest)
//
// The library works on cubes of std::int32_t in BSQ order (the order of the cube encoder and
// decoder); this header converts between that and a raw cube.
//
// Local copy of the idea of ccsds122x0b2/src/raw_image.hpp and of the layouts of
// the raw images of 123.0.

#include <ccsds122x1b1/core/contracts.hpp>
#include <ccsds122x1b1/cube_error.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace ccsds122x1 {

/// The order of the samples of a raw cube.
enum class SampleLayout : std::uint8_t {
    Bsq, ///< band sequential
    Bip, ///< band interleaved by pixel
    Bil, ///< band interleaved by line
};

/// How the samples of a raw cube are stored.
struct RawFormat {
    SampleLayout layout = SampleLayout::Bsq; ///< the order of the samples
    unsigned sample_bytes = 1U;              ///< 1, 2 or 4
    bool big_endian = false;                 ///< most significant byte first
};

/// The three sizes of a cube.
struct CubeShape {
    std::uint32_t width = 0;  ///< NX
    std::uint32_t height = 0; ///< NY
    std::uint32_t bands = 0;  ///< NZ, or NTZ for a transformed cube
};

/// The range of the samples of a cube: n bits, unsigned or two's complement.
struct SampleKind {
    unsigned bit_depth = 1U; ///< n, 1 to 31
    bool is_signed = false;  ///< whether the samples are signed
};

/// @param[in] bit_depth the bit depth n of the samples, at least 1.
/// @return the smallest sample size in bytes that holds it: 1 up to 8 bits, 2 up to 16, 4 above.
[[nodiscard]] constexpr unsigned default_sample_bytes(unsigned bit_depth) noexcept {
    return bit_depth <= 8U ? 1U : (bit_depth <= 16U ? 2U : 4U);
}

/// @param[in] format a layout, with any values.
/// @param[in] bit_depth the bit depth n of the samples.
/// @return whether it can hold samples of n bits: a layout that exists, 1, 2 or 4 bytes of at
/// least n bits.
[[nodiscard]] constexpr bool is_valid_raw_format(const RawFormat &format,
                                                 unsigned bit_depth) noexcept {
    const bool layout = format.layout == SampleLayout::Bsq || format.layout == SampleLayout::Bip ||
                        format.layout == SampleLayout::Bil;
    const bool size =
        format.sample_bytes == 1U || format.sample_bytes == 2U || format.sample_bytes == 4U;
    return layout && size && bit_depth <= 8U * format.sample_bytes;
}

/// @param[in] shape the sizes of a cube.
/// @return the number of samples.
[[nodiscard]] constexpr std::uint64_t raw_sample_count(const CubeShape &shape) noexcept {
    return std::uint64_t{shape.width} * shape.height * shape.bands;
}

/// @param[in] shape the sizes of a cube.
/// @param[in] format a valid format.
/// @return the size of the raw cube in bytes.
[[nodiscard]] constexpr std::uint64_t raw_cube_bytes(const CubeShape &shape,
                                                     const RawFormat &format) noexcept {
    return raw_sample_count(shape) * format.sample_bytes;
}

namespace internal {

/// Asserts the bit depth of the samples of a raw cube.
///
/// @param[in] bit_depth n; must be 1 to 31.
constexpr void assert_raw_bit_depth([[maybe_unused]] unsigned bit_depth) noexcept {
    assert(bit_depth >= 1U && bit_depth <= 31U);
}

/// @param[in] shape the sizes of a cube.
/// @param[in] layout a layout.
/// @param[in] x column, below NX.
/// @param[in] y line, below NY.
/// @param[in] z band, below NZ.
/// @return the number of samples that precede the sample (x, y, z) in a raw cube of that layout.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the three coordinates of a sample
[[nodiscard]] constexpr std::uint64_t raw_sample_index(const CubeShape &shape, SampleLayout layout,
                                                       std::uint32_t x, std::uint32_t y,
                                                       std::uint32_t z) noexcept {
    switch (layout) {
    case SampleLayout::Bip:
        return ((std::uint64_t{y} * shape.width + x) * shape.bands) + z;
    case SampleLayout::Bil:
        return ((std::uint64_t{y} * shape.bands + z) * shape.width) + x;
    default: // SampleLayout::Bsq
        break;
    }
    return ((std::uint64_t{z} * shape.height + y) * shape.width) + x;
}

} // namespace internal

/// Reads a raw cube into samples in BSQ order.
///
/// @param[in] bytes the raw cube: exactly raw_cube_bytes(shape, format) bytes.
/// @param[in] shape the sizes of the cube.
/// @param[in] kind the range of the samples; a contract: n is 1 to 31.
/// @param[in] format a layout for which is_valid_raw_format(format, kind.bit_depth) holds.
/// @param[out] volume at least raw_sample_count(shape) elements; the first that many receive the
/// cube, `(z * NY + y) * NX + x`. Their content is not meaningful after an error.
/// @return nothing; InsufficientMemory when `volume` is too small; InvalidSamples when `bytes` is
/// not exactly the samples of the cube (also an empty or cut raw cube) or a sample is outside the
/// n bits of `kind` (unsigned: above 2^n - 1; signed: outside -2^(n-1) to 2^(n-1) - 1 after sign
/// extension over the bytes of the sample).
[[nodiscard]] inline std::expected<void, Error>
read_raw_cube(std::span<const std::uint8_t> bytes, const CubeShape &shape, const SampleKind &kind,
              const RawFormat &format, std::span<std::int32_t> volume) noexcept {
    internal::assert_raw_bit_depth(kind.bit_depth);
    internal::assert_precondition(is_valid_raw_format(format, kind.bit_depth));
    const std::uint64_t count = raw_sample_count(shape);
    if (volume.size() < count) {
        return std::unexpected(Error::InsufficientMemory);
    }
    if (bytes.size() != raw_cube_bytes(shape, format)) {
        return std::unexpected(Error::InvalidSamples);
    }
    const unsigned width = 8U * format.sample_bytes;
    const auto half = static_cast<std::int64_t>(std::uint64_t{1} << (kind.bit_depth - 1U));
    const std::int64_t low = kind.is_signed ? -half : 0;
    const std::int64_t high = kind.is_signed ? half - 1 : (2 * half) - 1;
    std::size_t at = 0; // the sample in BSQ order
    for (std::uint32_t z = 0; z < shape.bands; ++z) {
        for (std::uint32_t y = 0; y < shape.height; ++y) {
            for (std::uint32_t x = 0; x < shape.width; ++x) {
                const std::size_t first = static_cast<std::size_t>(internal::raw_sample_index(
                                              shape, format.layout, x, y, z)) *
                                          format.sample_bytes;
                std::uint64_t raw = 0;
                for (unsigned b = 0; b < format.sample_bytes; ++b) {
                    const unsigned from = format.big_endian ? b : format.sample_bytes - 1U - b;
                    raw = (raw << 8U) | bytes[first + from];
                }
                auto value = static_cast<std::int64_t>(raw);
                if (kind.is_signed && (raw >> (width - 1U)) != 0U) {
                    value -= static_cast<std::int64_t>(std::uint64_t{1} << width);
                }
                if (value < low || value > high) {
                    return std::unexpected(Error::InvalidSamples);
                }
                volume[at] = static_cast<std::int32_t>(value);
                ++at;
            }
        }
    }
    return {};
}

/// Writes samples in BSQ order as a raw cube.
///
/// @param[in] volume at least raw_sample_count(shape) samples in BSQ order, each in the range of
/// its format: a contract (the decoder gives samples clipped to the n bits of its output), not
/// checked beyond an assert.
/// @param[in] shape the sizes of the cube.
/// @param[in] format a valid layout.
/// @param[out] bytes at least raw_cube_bytes(shape, format) bytes; the first that many receive
/// the raw cube.
inline void write_raw_cube(std::span<const std::int32_t> volume, const CubeShape &shape,
                           const RawFormat &format, std::span<std::uint8_t> bytes) noexcept {
    internal::assert_precondition(volume.size() >= raw_sample_count(shape));
    internal::assert_precondition(bytes.size() >= raw_cube_bytes(shape, format));
    std::size_t at = 0;
    for (std::uint32_t z = 0; z < shape.bands; ++z) {
        for (std::uint32_t y = 0; y < shape.height; ++y) {
            for (std::uint32_t x = 0; x < shape.width; ++x) {
                const std::size_t first = static_cast<std::size_t>(internal::raw_sample_index(
                                              shape, format.layout, x, y, z)) *
                                          format.sample_bytes;
                const auto raw = static_cast<std::uint64_t>(static_cast<std::int64_t>(volume[at]));
                for (unsigned b = 0; b < format.sample_bytes; ++b) {
                    const unsigned to = format.big_endian ? b : format.sample_bytes - 1U - b;
                    bytes[first + to] =
                        static_cast<std::uint8_t>(raw >> (8U * (format.sample_bytes - 1U - b)));
                }
                ++at;
            }
        }
    }
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_RAW_CUBE_HPP
