// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// Reference model of CCSDS 122.0-B-2: small helpers. The model is a literal,
// simple and slow transcription of the text of the standard, sharing no code with the
// production core, so that the two can be compared. Bit streams are strings of '0' and '1'; the
// first character is the first bit of the stream. Test code: the STL is used freely, clarity comes
// before speed.
#ifndef CCSDS122X0B2_FUZZ_REFMODEL_BITS_HPP
#define CCSDS122X0B2_FUZZ_REFMODEL_BITS_HPP

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace testing122::reference {

using Bits = std::string; ///< a bit stream, one character '0' or '1' per bit
using Int = std::int64_t; ///< every integer value of the model
using Size = std::size_t;

/// Ends the program: the model was used outside what it defines (a defect of the caller or of the
/// model, never an input to refuse).
///
/// @param[in] what the reason.
[[noreturn]] inline void fail(const char *what) {
    static_cast<void>(std::fprintf(stderr, "reference model: %s\n", what));
    std::abort();
}

/// @param[in] v a non-negative value.
/// @return it as an index.
inline Size to_size(Int v) {
    if (v < 0) {
        fail("negative index");
    }
    return static_cast<Size>(v);
}

/// @param[in] v a value.
/// @return its absolute value.
inline Int absolute(Int v) { return v < 0 ? -v : v; }

/// The mathematical floor of a quotient (the floor of the standard, written as the brackets of the
/// equations), also for negative numerators.
///
/// @param[in] a numerator.
/// @param[in] b denominator, positive.
/// @return floor(a / b).
inline Int floor_div(Int a, Int b) {
    if (b <= 0) {
        fail("floor_div: denominator not positive");
    }
    Int q = a / b;
    if (a % b != 0 && a < 0) {
        --q;
    }
    return q;
}

/// @param[in] e exponent, 0 to 62.
/// @return 2 to the power e.
inline Int pow2(int e) {
    if (e < 0 || e > 62) {
        fail("pow2: exponent out of range");
    }
    Int v = 1;
    for (int i = 0; i < e; ++i) {
        v *= 2;
    }
    return v;
}

/// @param[in] n a positive integer.
/// @return the ceiling of log2(n): the smallest e with 2^e >= n.
inline int ceil_log2(Int n) {
    if (n < 1) {
        fail("ceil_log2: n < 1");
    }
    int e = 0;
    while (pow2(e) < n) {
        ++e;
    }
    return e;
}

/// @param[in] v value, 0 to 2^width - 1.
/// @param[in] width number of bits.
/// @return v as an unsigned binary integer, most significant bit first.
inline Bits unsigned_bits(Int v, int width) {
    if (v < 0 || width < 0 || (width < 62 && v >= pow2(width))) {
        fail("unsigned_bits: value does not fit");
    }
    Bits out;
    for (int i = width - 1; i >= 0; --i) {
        out += (floor_div(v, pow2(i)) % 2 == 1) ? '1' : '0';
    }
    return out;
}

/// @param[in] v value, -2^(width-1) to 2^(width-1) - 1.
/// @param[in] width number of bits, at least 1.
/// @return v in two's-complement representation with width bits, most significant bit first.
inline Bits twos_bits(Int v, int width) {
    if (width < 1 || v < -pow2(width - 1) || v >= pow2(width - 1)) {
        fail("twos_bits: value does not fit");
    }
    return unsigned_bits(v < 0 ? v + pow2(width) : v, width);
}

/// @param[in] v a value.
/// @param[in] b bit index, 0 is the least significant bit.
/// @return bit b of the two's-complement representation of v (the sign for large b), 0 or 1.
inline int twos_bit(Int v, int b) { return floor_div(v, pow2(b)) % 2 == 0 ? 0 : 1; }

/// @param[in] v a value.
/// @param[in] b bit index, 0 is the least significant bit.
/// @return bit b of the binary integer representation of the magnitude |v|, 0 or 1.
inline int magnitude_bit(Int v, int b) { return (absolute(v) / pow2(b)) % 2 == 0 ? 0 : 1; }

/// @param[in] bits a word.
/// @return its value read as an unsigned binary integer, first character most significant.
inline Size word_value(const Bits &bits) {
    Size v = 0;
    for (const char c : bits) {
        v = v * 2 + (c == '1' ? 1U : 0U);
    }
    return v;
}

} // namespace testing122::reference

#endif // CCSDS122X0B2_FUZZ_REFMODEL_BITS_HPP
