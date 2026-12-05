// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The reference helpers of annex G of CCSDS 122.1-B-1 (informative), as oracles for the rounding
// functions. Each is the first example of its kind, written the way the annex writes it and
// adapted where needed: the shifts use 64-bit literals (the annex shifts an int by up to 31),
// and the operands are limited so that the shifts of the annex cannot overflow. The second
// examples (floating point) are not used: their `double` cannot hold the integers involved.
// Test code.
#ifndef CCSDS122X1B1_FUZZ_ANNEX_G_HPP
#define CCSDS122X1B1_FUZZ_ANNEX_G_HPP

#include <cstdint>

namespace annex_g {

/// Largest magnitude of an operand of the helpers that shift their operand left (a << 1, a << 2).
inline constexpr std::int64_t kOperandLimit = 2305843009213693952; // 2^61

/// floor(a / 2^b), b >= 0.
inline std::int64_t iDivPowTwoFloor(std::int64_t a, int b) {
    return a >> b; // arithmetic shift, as the annex assumes
}

/// floor(a / b), example 1.
inline std::int64_t iDivFloor1(std::int64_t a, std::int64_t b) {
    std::int64_t q = a / b;
    const std::int64_t r = a % b;
    if (r != 0 && (r < 0) != (b < 0)) {
        q--;
    }
    return q;
}

/// floor(a / b + 1/2), example 1. |a| must be below kOperandLimit.
inline std::int64_t iDivHalfFloor1(std::int64_t a, std::int64_t b) {
    const std::int64_t e = a * 2;
    std::int64_t q = e / b;
    const std::int64_t r = e % b;
    if (r != 0 && (r < 0) != (b < 0)) {
        q--;
    }
    return (q + 1) >> 1;
}

/// floor(sqrt(a) + 1/2), example 1. a must be below kOperandLimit.
inline std::uint64_t iSqrtHalfFloor1(std::uint64_t a) {
    std::uint64_t b = a << 2U;
    std::uint64_t root = 0;
    for (int i = 31; i >= 0; i--) {
        const std::uint64_t t = (root + (std::uint64_t{1} << i)) << i;
        if (b >= t) {
            b -= t;
            root |= std::uint64_t{2} << i;
        }
    }
    return (root + 2) >> 2U;
}

} // namespace annex_g

#endif // CCSDS122X1B1_FUZZ_ANNEX_G_HPP
