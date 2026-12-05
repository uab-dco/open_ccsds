// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_shift, described once for the harness (parse) and for the case generator
// (serialize). Little endian; parsing never fails (bytes past the end read as zero).
//
//   0      mode        0xFF: every pair (U, D); any other value: samples
//   samples
//   1      upshift     U, value % 16
//   2      downshift   D, value % 16
//   3      depth       n, 1 + value % 16
//   4      signed      0 or not
//   5      count       number of samples, value % 33
//   6...   sample      10 bytes each:
//                      0-1 input        the low n bits, as an unsigned or as a signed integer
//                      2-9 transformed  the low (30 + D) bits as a signed integer, so that the
//                                       downshifted value always fits 32 bits
#ifndef CCSDS122X1B1_FUZZ_FORMAT_SHIFT_HPP
#define CCSDS122X1B1_FUZZ_FORMAT_SHIFT_HPP

#include "../../common/fuzz/format_field.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::shift {

inline constexpr std::uint8_t kEveryPairMode = 0xFF;
inline constexpr std::size_t kSampleBytes = 10;
inline constexpr std::size_t kMaxSamples = 32;

inline constexpr Field kMode{.offset = 0, .size = 1};
inline constexpr Field kUpshift{.offset = 1, .size = 1};
inline constexpr Field kDownshift{.offset = 2, .size = 1};
inline constexpr Field kDepth{.offset = 3, .size = 1};
inline constexpr Field kSigned{.offset = 4, .size = 1};
inline constexpr Field kCount{.offset = 5, .size = 1};
inline constexpr Field kInput{.offset = 0, .size = 2};
inline constexpr Field kTransformed{.offset = 2, .size = 8};
inline constexpr std::size_t kHeaderBytes = 6;

struct Sample {
    std::int64_t input = 0;       ///< a sample of an image of n bits
    std::int64_t transformed = 0; ///< a transformed sample, |.| below 2^(29 + D)
};

struct Input {
    bool every_pair = false;
    unsigned upshift = 0;   ///< U, 0 to 15
    unsigned downshift = 0; ///< D, 0 to 15
    unsigned depth = 1;     ///< n, 1 to 16
    bool is_signed = false;
    std::vector<Sample> samples;
};

/// @param[in] raw an unsigned value.
/// @param[in] bits 1 to 63.
/// @return the low `bits` bits of the value read as a two's complement integer.
[[nodiscard]] inline std::int64_t sign_extended(std::uint64_t raw, unsigned bits) {
    const std::uint64_t mask = (std::uint64_t{1} << bits) - 1U;
    const std::uint64_t low = raw & mask;
    const std::uint64_t sign = std::uint64_t{1} << (bits - 1U);
    return static_cast<std::int64_t>(low) -
           ((low & sign) != 0U ? static_cast<std::int64_t>(mask) + 1 : 0);
}

/// @param[in] data any input.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.every_pair = get(data, 0, kMode) == kEveryPairMode;
    if (in.every_pair) {
        return in;
    }
    in.upshift = static_cast<unsigned>(get(data, 0, kUpshift) % 16U);
    in.downshift = static_cast<unsigned>(get(data, 0, kDownshift) % 16U);
    in.depth = 1U + static_cast<unsigned>(get(data, 0, kDepth) % 16U);
    in.is_signed = get(data, 0, kSigned) != 0U;
    const std::size_t count = get(data, 0, kCount) % (kMaxSamples + 1U);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t base = kHeaderBytes + (i * kSampleBytes);
        Sample sample;
        const std::uint64_t input = get(data, base, kInput);
        sample.input =
            in.is_signed ? sign_extended(input, in.depth)
                         : static_cast<std::int64_t>(input & ((std::uint64_t{1} << in.depth) - 1U));
        sample.transformed = sign_extended(get(data, base, kTransformed), 30U + in.downshift);
        in.samples.push_back(sample);
    }
    return in;
}

/// @param[in] in the input; the samples must be in the ranges that parse() gives them.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out;
    if (in.every_pair) {
        put(out, 0, kMode, kEveryPairMode);
        return out;
    }
    require(in.samples.size() <= kMaxSamples && in.upshift < 16 && in.downshift < 16 &&
            in.depth >= 1 && in.depth <= 16);
    put(out, 0, kMode, 0);
    put(out, 0, kUpshift, in.upshift);
    put(out, 0, kDownshift, in.downshift);
    put(out, 0, kDepth, in.depth - 1U);
    put(out, 0, kSigned, in.is_signed ? 1U : 0U);
    put(out, 0, kCount, in.samples.size());
    for (std::size_t i = 0; i < in.samples.size(); ++i) {
        const std::size_t base = kHeaderBytes + (i * kSampleBytes);
        require(sign_extended(static_cast<std::uint64_t>(in.samples[i].transformed),
                              30U + in.downshift) == in.samples[i].transformed);
        put(out, base, kInput, static_cast<std::uint64_t>(in.samples[i].input) & 0xFFFFU);
        put(out, base, kTransformed, static_cast<std::uint64_t>(in.samples[i].transformed));
    }
    return out;
}

} // namespace inputfmt::shift

#endif // CCSDS122X1B1_FUZZ_FORMAT_SHIFT_HPP
