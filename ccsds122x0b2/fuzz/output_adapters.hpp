// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_adapters defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): the raw image files of the tools
// (src/raw_image.hpp). Input format: format_adapters.hpp.
//
// Properties: the samples written and read again are the same, and the bytes read and written
// again are the same; the layout is the one that was asked (sample size, byte order: the big
// endian file of an image is the little endian one with the bytes of each sample reversed; two's
// complement for signed pixels); a sample size that is not 1, 2 or 4 bytes or that cannot hold the
// bit depth, a file that is one byte short, a sample that is not a pixel of the image and an array
// that is too small are refused with the error that says which.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_ADAPTERS_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_ADAPTERS_HPP

#include <ccsds122x0b2/raw_image.hpp>

#include "format_adapters.hpp"
#include "pixel_support.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

/// @param[in] input the bytes of a case of fuzz_adapters.
/// @return the output of the case.
inline std::string adapters_output(std::span<const std::uint8_t> input) {
    using namespace ccsds122;
    const inputfmt::adapters::Input in = inputfmt::adapters::parse(input);
    ImageParams image{.width = in.width,
                      .height = in.height,
                      .bit_depth = in.depth,
                      .signed_pixels = in.is_signed,
                      .integer_dwt = true};
    constexpr std::array<unsigned, 4> kSizes = {1U, 2U, 4U, 3U};
    const RawFormat format{.sample_bytes = kSizes[in.size_code], .big_endian = in.big_endian};
    const std::size_t count = std::size_t{in.width} * in.height;
    std::vector<std::int32_t> samples = make_pixels(ImageParams{.width = in.width,
                                                                .height = in.height,
                                                                .bit_depth = in.depth,
                                                                .signed_pixels = in.is_signed,
                                                                .integer_dwt = true},
                                                    0, in.seed);
    std::vector<std::int32_t> back(count);
    require(default_sample_bytes(in.depth) == (in.depth <= 8 ? 1U : (in.depth <= 16 ? 2U : 4U)));
    if (!is_valid_raw_format(format, image)) {
        std::vector<std::uint8_t> bytes(count * 4);
        require(write_raw_samples(samples, image, format, bytes).error() ==
                RawError::InvalidFormat);
        require(read_raw_samples(bytes, image, format, back).error() == RawError::InvalidFormat);
        return "refused: layout\n";
    }
    std::vector<std::uint8_t> bytes(raw_file_bytes(image, format));
    require(write_raw_samples(samples, image, format, bytes).has_value());
    require(read_raw_samples(bytes, image, format, back).has_value() && back == samples);
    // The other byte order is the same bytes reversed in each sample.
    const RawFormat other{.sample_bytes = format.sample_bytes, .big_endian = !format.big_endian};
    std::vector<std::uint8_t> flipped(bytes.size());
    require(write_raw_samples(samples, image, other, flipped).has_value());
    for (std::size_t i = 0; i < count; ++i) {
        for (unsigned b = 0; b < format.sample_bytes; ++b) {
            require(flipped[i * format.sample_bytes + b] ==
                    bytes[i * format.sample_bytes + format.sample_bytes - 1U - b]);
        }
    }
    // Two's complement: the sign bit of a negative sample is the top bit of its first byte (big
    // endian) or last byte (little endian).
    if (in.is_signed) {
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t top =
                format.big_endian ? i * format.sample_bytes : (i + 1) * format.sample_bytes - 1U;
            require((samples[i] < 0) == ((bytes[top] & 0x80U) != 0U));
        }
    }
    if (in.cut) {
        const std::span<const std::uint8_t> shorter(bytes.data(), bytes.size() - 1);
        require(read_raw_samples(shorter, image, format, back).error() == RawError::WrongSize);
        require(read_raw_samples({}, image, format, back).error() == RawError::WrongSize);
        return "refused: size\n";
    }
    std::vector<std::uint8_t> short_bytes(bytes.size() - 1);
    require(write_raw_samples(samples, image, format, short_bytes).error() ==
            RawError::OutputTooSmall);
    require(write_raw_samples(std::span<const std::int32_t>(samples).first(count - 1U), image,
                              format, bytes)
                .error() == RawError::OutputTooSmall);
    std::vector<std::int32_t> small(count - 1);
    require(read_raw_samples(bytes, image, format, small).error() == RawError::OutputTooSmall);
    if (in.bad_sample && !in.is_signed && format.sample_bytes == 4U) {
        // A sample above the largest int32: refused before it is converted.
        std::vector<std::uint8_t> huge = bytes;
        const unsigned top = format.big_endian ? 0U : 3U;
        huge[top] = 0x80U;
        require(read_raw_samples(huge, image, format, back).error() == RawError::SampleOutOfRange);
    }
    if (in.bad_sample && in.depth < 8U * format.sample_bytes) {
        // The first sample set to the first value above the range of the depth, in the layout.
        const std::uint64_t raw = std::uint64_t{1} << (in.is_signed ? in.depth - 1U : in.depth);
        std::vector<std::uint8_t> wrong = bytes;
        for (unsigned b = 0; b < format.sample_bytes; ++b) {
            const unsigned to = format.big_endian ? b : format.sample_bytes - 1U - b;
            wrong[to] = static_cast<std::uint8_t>(raw >> (8U * (format.sample_bytes - 1U - b)));
        }
        require(read_raw_samples(wrong, image, format, back).error() == RawError::SampleOutOfRange);
        samples[0] = static_cast<std::int32_t>(raw);
        require(write_raw_samples(samples, image, format, wrong).error() ==
                RawError::SampleOutOfRange);
        return "refused: sample\n";
    }
    return "raw image consistent\n";
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_ADAPTERS_HPP
