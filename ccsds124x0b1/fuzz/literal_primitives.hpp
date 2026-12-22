// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The coding functions of 5.2 and the mask transform of equation 21 written out as the standard
// words them, on strings of the characters '0' and '1' in transmission order (the first
// character is bit N-1). Slow on purpose, and sharing no code or representation with the core.
// This is not the reference model of the compressor: it only states
// what each primitive must do. Test code, not library code.
#ifndef CCSDS124X0B1_FUZZ_LITERAL_PRIMITIVES_HPP
#define CCSDS124X0B1_FUZZ_LITERAL_PRIMITIVES_HPP

#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace literal124 {

/// BIT_K(X) (1.6.1): the K-bit unsigned binary representation of X.
///
/// @param[in] value X, below 2^width.
/// @param[in] width K.
/// @return K characters.
[[nodiscard]] inline std::string bit_k(std::uint64_t value, unsigned width) {
    testing124::require(width >= 64 || (value >> width) == 0);
    std::string text(width, '0');
    for (unsigned i = 0; i < width; ++i) {
        if (((value >> i) & 1U) != 0) {
            text[width - 1 - i] = '1';
        }
    }
    return text;
}

/// COUNT(A) (5.2.2, table 5-1).
///
/// @param[in] value A, 1 to 65535.
/// @return the codeword.
[[nodiscard]] inline std::string count(std::uint32_t value) {
    testing124::require(value >= 1 && value <= 65535);
    if (value == 1) {
        return "0";
    }
    if (value <= 33) {
        return "110" + bit_k(value - 2, 5);
    }
    // Equation 9: E = 2 floor(log2(A - 2) + 1) - 6, which is 2 (floor(log2(A - 2)) + 1) - 6.
    unsigned floor_log2 = 0;
    while ((std::uint64_t{2} << floor_log2) <= value - 2) {
        ++floor_log2;
    }
    return "111" + bit_k(value - 2, 2 * (floor_log2 + 1) - 6);
}

/// <a> (1.6.1): the bits in the other order.
///
/// @param[in] a a vector.
/// @return the reversed vector.
[[nodiscard]] inline std::string reversed(std::string_view a) { return {a.rbegin(), a.rend()}; }

/// ~a (1.6.1).
///
/// @param[in] a a vector.
/// @return the inverse of every bit.
[[nodiscard]] inline std::string inverted(std::string_view a) {
    std::string out(a);
    std::ranges::transform(a, out.begin(), [](char bit) { return bit == '1' ? '0' : '1'; });
    return out;
}

/// RLE(a) (5.2.3, equation 10).
///
/// @param[in] a a vector.
/// @return the code.
[[nodiscard]] inline std::string run_length(std::string_view a) {
    std::string out;
    std::uint32_t zeros = 0;
    for (const char bit : a) { // from the most significant bit down
        if (bit == '1') {
            out += count(zeros + 1);
            zeros = 0;
        } else {
            ++zeros;
        }
    }
    return out + "10";
}

/// BE(a, b) (5.2.4, equation 11).
///
/// @param[in] a a vector.
/// @param[in] b a vector of the same length.
/// @return the extracted bits.
[[nodiscard]] inline std::string extract(std::string_view a, std::string_view b) {
    testing124::require(a.size() == b.size());
    const std::size_t n = b.size();
    std::vector<std::size_t> g; // positions of the '1' bits of b, starting from the MSB
    for (std::size_t k = 0; k < n; ++k) {
        if (b[k] == '1') {
            g.push_back(n - 1 - k);
        }
    }
    std::string out;
    for (std::size_t i = g.size(); i != 0; --i) { // a at g_(H(b)-1) first, a at g_0 last
        out.push_back(a[n - 1 - g[i - 1]]);
    }
    return out;
}

/// a XOR (a<<) (equations 1, 3 and 21).
///
/// @param[in] a a vector.
/// @return the vector of the same length.
[[nodiscard]] inline std::string xor_with_left_shift(std::string_view a) {
    testing124::require(!a.empty());
    const std::string shifted = std::string(a.substr(1)) + "0"; // equation 1
    std::string out(a.size(), '0');
    for (std::size_t k = 0; k < a.size(); ++k) {
        out[k] = a[k] != shifted[k] ? '1' : '0';
    }
    return out;
}

/// What the next bits of a stream are.
enum class Kind : std::uint8_t {
    Count,      ///< a codeword of COUNT
    Terminator, ///< the '10' that ends RLE
    Truncated,  ///< the stream ends inside a codeword or '10', or before it
    Invalid,    ///< no codeword and no beginning of one
};

struct Word {
    Kind kind = Kind::Invalid;
    std::uint32_t value = 0; ///< A, for Kind::Count
    std::size_t length = 0;  ///< bits of the codeword or of '10'
};

/// Finds the codeword at the start of a string by looking it up among all of them.
///
/// @param[in] text the rest of a stream.
/// @return what it starts with.
[[nodiscard]] inline Word next_word(std::string_view text) {
    static const std::map<std::string, std::uint32_t, std::less<>> codewords = [] {
        std::map<std::string, std::uint32_t, std::less<>> all;
        all.emplace("10", 0U);
        for (std::uint32_t a = 1; a <= 65535; ++a) {
            all.emplace(count(a), a);
        }
        testing124::require(all.size() == 65536); // one codeword per value
        return all;
    }();
    constexpr std::size_t kLongest = 29;
    for (std::size_t length = 1; length <= std::min(text.size(), kLongest); ++length) {
        const auto found = codewords.find(text.substr(0, length));
        if (found != codewords.end()) {
            return Word{.kind = found->second == 0 ? Kind::Terminator : Kind::Count,
                        .value = found->second,
                        .length = length};
        }
    }
    // Nothing matches. Is the whole rest the beginning of a codeword?
    const auto after = codewords.lower_bound(text);
    const bool begins = after != codewords.end() && after->first.starts_with(text);
    return Word{.kind = begins ? Kind::Truncated : Kind::Invalid, .value = 0, .length = 0};
}

} // namespace literal124

#endif // CCSDS124X0B1_FUZZ_LITERAL_PRIMITIVES_HPP
