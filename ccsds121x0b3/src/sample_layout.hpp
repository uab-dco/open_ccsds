// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_SAMPLE_LAYOUT_HPP
#define CCSDS121X0B3_SAMPLE_LAYOUT_HPP

// Software library (C++23). How samples of n bits are held in octets.
//
// NOT FROM THE STANDARD, which does not say it (2.2 speaks of "samples"): a sample takes
// ceil(n / 8) octets, in either byte order. An unsigned sample is its
// value, with zeros above bit n - 1 in the octets; a signed sample is its two's complement in
// the whole ceil(n / 8) octets, so the bits above bit n - 1 repeat the sign. Octets that hold a
// value outside the range of n bits are refused. This is the one place to change.

#include <ccsds121x0b3/core/params.hpp>
#include <ccsds121x0b3/error.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace ccsds121 {

/// The order of the octets of a sample.
enum class ByteOrder : std::uint8_t {
    Big,    ///< the most significant octet first
    Little, ///< the least significant octet first
};

/// @param[in] resolution n, 1 to 32.
/// @return the octets of a sample, ceil(n / 8).
[[nodiscard]] constexpr std::size_t sample_bytes(std::uint32_t resolution) noexcept {
    return (std::size_t{resolution} + 7U) / 8U;
}

/// Reads samples from octets.
///
/// @param[in] octets samples.size() * sample_bytes(resolution) octets.
/// @param[in] resolution n, 1 to 32.
/// @param[in] sense unsigned or two's complement.
/// @param[in] order the order of the octets of a sample.
/// @param[out] samples receives the samples; their content is not meaningful after an error.
/// @return nothing, or Error::InvalidSamples when the octets are not exactly that many, or when a
///         sample is outside 0 to 2^n - 1 (unsigned) or -2^(n-1) to 2^(n-1) - 1 (signed).
[[nodiscard]] inline std::expected<void, Error>
read_samples(std::span<const std::uint8_t> octets, std::uint32_t resolution, Sense sense,
             ByteOrder order, std::span<std::int64_t> samples) noexcept {
    const std::size_t width = sample_bytes(resolution);
    if (octets.size() / width != samples.size() || octets.size() % width != 0U) {
        return std::unexpected(Error::InvalidSamples);
    }
    const std::uint64_t half = std::uint64_t{1} << (resolution - 1U); // 2^(n-1)
    const std::int64_t low = sense == Sense::Signed ? -static_cast<std::int64_t>(half) : 0;
    const auto high =
        static_cast<std::int64_t>(sense == Sense::Signed ? half - 1U : 2U * half - 1U);
    const std::uint64_t sign_bit = std::uint64_t{1} << (8U * width - 1U);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        std::uint64_t value = 0U;
        for (std::size_t j = 0; j < width; ++j) {
            const std::uint8_t octet =
                octets[i * width + (order == ByteOrder::Big ? j : width - 1U - j)];
            value = (value << 8U) | octet;
        }
        auto sample = static_cast<std::int64_t>(value);
        if (sense == Sense::Signed) {
            sample =
                static_cast<std::int64_t>(value ^ sign_bit) - static_cast<std::int64_t>(sign_bit);
        }
        if (sample < low || sample > high) {
            return std::unexpected(Error::InvalidSamples);
        }
        samples[i] = sample;
    }
    return {};
}

/// Writes samples as octets.
///
/// @param[in] samples samples in the range of n bits and the sense (a contract, asserted by the
///            callers that produce them).
/// @param[in] resolution n, 1 to 32.
/// @param[in] order the order of the octets of a sample.
/// @param[out] octets samples.size() * sample_bytes(resolution) octets, all written.
inline void write_samples(std::span<const std::int64_t> samples, std::uint32_t resolution,
                          ByteOrder order, std::span<std::uint8_t> octets) noexcept {
    const std::size_t width = sample_bytes(resolution);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto value = static_cast<std::uint64_t>(samples[i]);
        for (std::size_t j = 0; j < width; ++j) {
            const std::size_t shift = 8U * (order == ByteOrder::Big ? width - 1U - j : j);
            octets[i * width + j] = static_cast<std::uint8_t>(value >> shift);
        }
    }
}

} // namespace ccsds121

#endif // CCSDS121X0B3_SAMPLE_LAYOUT_HPP
