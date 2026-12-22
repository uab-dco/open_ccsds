// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Small pieces shared by the harnesses of ccsds122x0b2. Test code, not library code.
//
// Local copy of `require` of ccsds124x0b1/fuzz/test_support.hpp (which copied it from
// ccsds123x0b2), with the namespace changed.
#ifndef CCSDS122X0B2_FUZZ_TEST_SUPPORT_HPP
#define CCSDS122X0B2_FUZZ_TEST_SUPPORT_HPP

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <source_location>
#include <span>
#include <string>

namespace testing122 {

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

/// @param[in] bytes any bytes.
/// @return their lowercase hexadecimal text, two digits per byte.
inline std::string hex(std::span<const std::uint8_t> bytes) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string text;
    for (const std::uint8_t b : bytes) {
        text.push_back(kDigits[b >> 4U]);
        text.push_back(kDigits[b & 15U]);
    }
    return text;
}

/// A small deterministic generator (xorshift64*) that turns the seed bytes of a case into as many
/// pseudo-random numbers as a harness needs. Test code only.
class Seeded {
  public:
    /// @param[in] seed any value; 0 is accepted.
    explicit Seeded(std::uint64_t seed) : state_(seed * 0x9E3779B97F4A7C15ULL + 0x1234567ULL) {}

    /// @return the next 64 pseudo-random bits.
    std::uint64_t next() {
        state_ ^= state_ >> 12U;
        state_ ^= state_ << 25U;
        state_ ^= state_ >> 27U;
        return state_ * 0x2545F4914F6CDD1DULL;
    }

  private:
    std::uint64_t state_;
};

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_TEST_SUPPORT_HPP
