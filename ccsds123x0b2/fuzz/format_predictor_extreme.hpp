// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_predictor_extreme: one dimension up to its maximum, the others small.
// Described once for the harness (parse) and the case generator (serialize).
//
//   prefix   4 bytes, little endian
//     0      which    value % 3: the large dimension, 0 NX, 1 NY, 2 NZ
//     1-2    length   the large dimension is 1 + value, so 1 to 65536
//     3      others   bits 0-1: the first other dimension is 1 + value; bits 2-3: the second.
//                     "First" and "second" follow the order NX, NY, NZ. They are reduced to 1,
//                     the second one first, to keep NX * NY * NZ within 2^17.
//   rest              an input of format_predictor.hpp; its three dimension fields are not used.
#ifndef CCSDS123X0B2_FUZZ_FORMAT_PREDICTOR_EXTREME_HPP
#define CCSDS123X0B2_FUZZ_FORMAT_PREDICTOR_EXTREME_HPP

#include "format_predictor.hpp"
#include "predictor_case.hpp"

namespace inputfmt::predictor_extreme {

inline constexpr Field kWhich{.offset = 0, .size = 1};
inline constexpr Field kLength{.offset = 1, .size = 2};
inline constexpr Field kOthers{.offset = 3, .size = 1};
inline constexpr std::size_t kPrefixSize = 4;
static_assert(tiles(std::array{kWhich, kLength, kOthers}, kPrefixSize));

inline constexpr std::uint64_t kBudget = 1U << 17U;

struct Input {
    std::uint8_t which = 0;
    std::uint16_t length = 0;
    std::uint8_t others = 0;
    inputfmt::predictor::Input rest;
    bool operator==(const Input &) const = default;
};

/// @return the dimensions that the prefix stands for.
[[nodiscard]] inline testing123::Dimensions dimensions(const Input &in) {
    const std::uint32_t large = 1U + in.length;
    std::uint32_t first = 1U + (in.others & 3U);
    std::uint32_t second = 1U + ((in.others >> 2U) & 3U);
    if (std::uint64_t{large} * first * second > kBudget) {
        second = 1U;
    }
    if (std::uint64_t{large} * first * second > kBudget) {
        first = 1U;
    }
    switch (in.which % 3U) {
    case 0:
        return {.nx = large, .ny = first, .nz = second};
    case 1:
        return {.nx = first, .ny = large, .nz = second};
    default:
        return {.nx = first, .ny = second, .nz = large};
    }
}

/// Parses any byte string.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.which = static_cast<std::uint8_t>(get(data, 0, kWhich));
    in.length = static_cast<std::uint16_t>(get(data, 0, kLength));
    in.others = static_cast<std::uint8_t>(get(data, 0, kOthers));
    const Region rest = tail_region(data.size(), kPrefixSize);
    in.rest = inputfmt::predictor::parse(data.subspan(rest.start, rest.size));
    return in;
}

/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out;
    put(out, 0, kWhich, in.which);
    put(out, 0, kLength, in.length);
    put(out, 0, kOthers, in.others);
    const std::vector<std::uint8_t> rest = inputfmt::predictor::serialize(in.rest);
    out.insert(out.end(), rest.begin(), rest.end());
    return out;
}

} // namespace inputfmt::predictor_extreme

#endif // CCSDS123X0B2_FUZZ_FORMAT_PREDICTOR_EXTREME_HPP
