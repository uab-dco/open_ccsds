// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_RAW_IMAGE_HPP
#define CCSDS122X0B2_RAW_IMAGE_HPP

// How an image is held in a raw file (C++23). NOT in the standard (122.0-B-2 does not say how
// the pixels reach the compressor): the file is the samples one after another, row by row, each
// in 1, 2 or 4 bytes, little or big endian, unsigned or two's complement. Nothing else: no
// header, no padding. The compressed bytes of the standard know nothing of
// it.

#include <ccsds122x0b2/core/frame_transform.hpp>
#include <ccsds122x0b2/core/image_params.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace ccsds122 {

/// How the samples of a raw file are laid out.
struct RawFormat {
    unsigned sample_bytes = 1U; ///< 1, 2 or 4
    bool big_endian = false;    ///< most significant byte first
};

/// Why a raw file or a sample was not accepted.
enum class RawError : std::uint8_t {
    InvalidFormat,    ///< a sample size that is not 1, 2 or 4 bytes, or too small for the bit depth
    WrongSize,        ///< not width * height samples
    SampleOutOfRange, ///< a sample that is not a pixel of the image (bit depth and sign)
    OutputTooSmall,   ///< the array given is too small
};

/// @param[in] bit_depth the bit depth R of an image, at least 1.
/// @return the smallest sample size in bytes that holds it: 1 up to 8 bits, 2 up to 16, 4 above.
[[nodiscard]] constexpr unsigned default_sample_bytes(unsigned bit_depth) noexcept {
    return bit_depth <= 8U ? 1U : (bit_depth <= 16U ? 2U : 4U);
}

/// @param[in] format a layout.
/// @param[in] image a valid image.
/// @return whether the layout can hold the pixels of the image: 1, 2 or 4 bytes of at least R bits.
[[nodiscard]] constexpr bool is_valid_raw_format(const RawFormat &format,
                                                 const ImageParams &image) noexcept {
    return (format.sample_bytes == 1U || format.sample_bytes == 2U || format.sample_bytes == 4U) &&
           image.bit_depth <= 8U * format.sample_bytes;
}

/// @param[in] image a valid image.
/// @param[in] format a valid layout.
/// @return the size of the raw file in bytes.
[[nodiscard]] constexpr std::size_t raw_file_bytes(const ImageParams &image,
                                                   const RawFormat &format) noexcept {
    return std::size_t{image.width} * image.height * format.sample_bytes;
}

/// Reads the samples of a raw file.
///
/// @param[in] bytes the file.
/// @param[in] image a valid image.
/// @param[in] format a layout for which is_valid_raw_format holds.
/// @param[out] samples width * height values, each a pixel of the image.
/// @return nothing; InvalidFormat, WrongSize (also for an empty or cut file), SampleOutOfRange
/// (unsigned: above 2^R - 1; signed: outside -2^(R-1) to 2^(R-1) - 1 after sign extension),
/// OutputTooSmall.
[[nodiscard]] inline std::expected<void, RawError>
read_raw_samples(std::span<const std::uint8_t> bytes, const ImageParams &image,
                 const RawFormat &format, std::span<std::int32_t> samples) noexcept {
    if (!is_valid_raw_format(format, image)) {
        return std::unexpected(RawError::InvalidFormat);
    }
    const std::size_t count = std::size_t{image.width} * image.height;
    if (bytes.size() != count * format.sample_bytes) {
        return std::unexpected(RawError::WrongSize);
    }
    if (samples.size() < count) {
        return std::unexpected(RawError::OutputTooSmall);
    }
    for (std::size_t i = 0; i < count; ++i) {
        std::uint64_t raw = 0;
        for (unsigned b = 0; b < format.sample_bytes; ++b) {
            const unsigned from = format.big_endian ? b : format.sample_bytes - 1U - b;
            raw = (raw << 8U) | bytes[i * format.sample_bytes + from];
        }
        auto value = static_cast<std::int64_t>(raw);
        const unsigned width = 8U * format.sample_bytes;
        if (image.signed_pixels && (raw >> (width - 1U)) != 0U) {
            value -= static_cast<std::int64_t>(std::uint64_t{1} << width);
        }
        // A sample has at most 32 bits, so the signed value is never below INT32_MIN; the unsigned
        // one can be above INT32_MAX and must not be converted before the check.
        if (value > INT32_MAX || !is_pixel_of_image(image, static_cast<std::int32_t>(value))) {
            return std::unexpected(RawError::SampleOutOfRange);
        }
        samples[i] = static_cast<std::int32_t>(value);
    }
    return {};
}

/// Writes the samples of an image as a raw file.
///
/// @param[in] samples width * height values, each a pixel of the image.
/// @param[in] image a valid image.
/// @param[in] format a layout for which is_valid_raw_format holds.
/// @param[out] bytes raw_file_bytes(image, format) bytes.
/// @return nothing; InvalidFormat, SampleOutOfRange, OutputTooSmall.
[[nodiscard]] inline std::expected<void, RawError>
write_raw_samples(std::span<const std::int32_t> samples, const ImageParams &image,
                  const RawFormat &format, std::span<std::uint8_t> bytes) noexcept {
    if (!is_valid_raw_format(format, image)) {
        return std::unexpected(RawError::InvalidFormat);
    }
    const std::size_t count = std::size_t{image.width} * image.height;
    if (samples.size() < count || bytes.size() < count * format.sample_bytes) {
        return std::unexpected(RawError::OutputTooSmall);
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (!is_pixel_of_image(image, samples[i])) {
            return std::unexpected(RawError::SampleOutOfRange);
        }
        const auto raw = static_cast<std::uint64_t>(static_cast<std::int64_t>(samples[i]));
        for (unsigned b = 0; b < format.sample_bytes; ++b) {
            const unsigned to = format.big_endian ? b : format.sample_bytes - 1U - b;
            bytes[i * format.sample_bytes + to] =
                static_cast<std::uint8_t>(raw >> (8U * (format.sample_bytes - 1U - b)));
        }
    }
    return {};
}

} // namespace ccsds122

#endif // CCSDS122X0B2_RAW_IMAGE_HPP
