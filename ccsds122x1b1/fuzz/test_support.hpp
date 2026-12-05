// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Small pieces shared by the harnesses of ccsds122x1b1. Test code, not library code.
//
// Local copy of the same file of ccsds124x0b1, unchanged except for the namespace.
#ifndef CCSDS122X1B1_FUZZ_TEST_SUPPORT_HPP
#define CCSDS122X1B1_FUZZ_TEST_SUPPORT_HPP

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <source_location>

namespace testing122x1 {

/// A property of a harness. Aborts, saying where, when it does not hold.
///
/// @param[in] holds whether the property holds.
/// @param[in] where the place of the call.
inline void require(bool holds, std::source_location where = std::source_location::current()) {
    if (!holds) {
        static_cast<void>(std::fprintf(stderr, "property violated at %s:%u\n", where.file_name(),
                                       static_cast<unsigned>(where.line())));
        std::abort();
    }
}

/// @param[in] exponent 0 to 62.
/// @return 2^exponent as a signed 64-bit integer.
[[nodiscard]] constexpr std::int64_t pow2_i64(unsigned exponent) {
    return static_cast<std::int64_t>(std::uint64_t{1} << exponent);
}

} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_TEST_SUPPORT_HPP
