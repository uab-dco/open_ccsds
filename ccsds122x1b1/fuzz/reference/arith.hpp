// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// Reference model of CCSDS 122.1-B-1: exact integer arithmetic and bit lists. The
// model is a literal, simple and slow transcription of the text of the standard, sharing no code
// with the production core, so that the two can be compared. Every value is an exact integer:
// the floors, ceilings, roundings and square roots of the equations are evaluated on integers,
// never on floating point, so no tie can be lost. Bit streams are strings of '0' and '1'; the first
// character is the first bit of the stream (bit 0 of 1.7.3). Test code: the STL is used freely,
// clarity comes before speed.
#ifndef CCSDS122X1B1_FUZZ_REFMODEL_ARITH_HPP
#define CCSDS122X1B1_FUZZ_REFMODEL_ARITH_HPP

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace testing122x1::reference {

using Int = std::int64_t;            ///< every sample, parameter and small intermediate value
using Size = std::size_t;            ///< sizes and indices
__extension__ typedef __int128 Wide; ///< exact intermediate values (equations 36 to 49, 86)
using Seq = std::vector<Int>;        ///< a sequence of integers
using Bits = std::string;            ///< a bit stream, one character '0' or '1' per bit

/// Ends the program: the model was used outside what it defines (a defect of the caller or of the
/// model, never an input to refuse; inputs that a decoder can meet are refused with an error
/// value).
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
/// @return it as the integer type of the model; the value must fit.
inline Int to_int(Wide v) {
    if (v > static_cast<Wide>(INT64_MAX) || v < static_cast<Wide>(INT64_MIN)) {
        fail("to_int: the value does not fit in 64 bits");
    }
    return static_cast<Int>(v);
}

/// @param[in] v a value.
/// @return its absolute value.
inline Wide absolute(Wide v) { return v < 0 ? -v : v; }

/// @param[in] e exponent, 0 to 120.
/// @return 2 to the power e.
inline Wide pow2(int e) {
    if (e < 0 || e > 120) {
        fail("pow2: exponent out of range");
    }
    return Wide{1} << e;
}

/// Equation 5 for a quotient: the largest integer n with n <= a / b. The annex G helpers
/// iDivPowTwoFloor and iDivFloor1 compute the same value.
///
/// @param[in] a numerator, any sign.
/// @param[in] b denominator, any sign except zero.
/// @return floor(a / b).
inline Wide floor_div(Wide a, Wide b) {
    if (b == 0) {
        fail("floor_div: zero denominator");
    }
    if (b < 0) {
        a = -a;
        b = -b;
    }
    Wide q = a / b;
    if (a % b != 0 && a < 0) {
        --q;
    }
    return q;
}

/// Equation 6 for a quotient: the smallest integer n with n >= a / b.
///
/// @param[in] a numerator, any sign.
/// @param[in] b denominator, any sign except zero.
/// @return ceil(a / b).
inline Wide ceil_div(Wide a, Wide b) { return -floor_div(-a, b); }

/// The expression floor(a / b + 0.5) of the equations 41, 44 to 49, 50 and 55 (ties go up), as the
/// iDivHalfFloor1 helper of annex G: floor((2 a + b) / (2 b)) for b > 0.
///
/// @param[in] a numerator, any sign.
/// @param[in] b denominator, any sign except zero.
/// @return floor(a / b + 0.5).
inline Wide floor_half(Wide a, Wide b) {
    if (b < 0) {
        a = -a;
        b = -b;
    }
    return floor_div(2 * a + b, 2 * b);
}

/// Equation 7: rounding to a nearest integer, [x], where a tie goes to the integer closest to
/// zero; here for x = a / b: ceil(x - 0.5) when x > 0 and floor(x + 0.5) otherwise.
///
/// @param[in] a numerator, any sign.
/// @param[in] b denominator, positive.
/// @return [a / b].
inline Wide nearest_div(Wide a, Wide b) {
    if (b <= 0) {
        fail("nearest_div: denominator not positive");
    }
    if (a > 0) {
        return ceil_div(2 * a - b, 2 * b);
    }
    return floor_div(2 * a + b, 2 * b);
}

/// @param[in] n a non-negative integer.
/// @return the largest r with r * r <= n (a floating-point estimate is only the starting point and
/// is corrected with exact integer comparisons).
inline Wide isqrt(Wide n) {
    if (n < 0) {
        fail("isqrt: negative argument");
    }
    Wide r = static_cast<Wide>(std::sqrt(static_cast<long double>(n)));
    while (r * r > n) {
        --r;
    }
    while ((r + 1) * (r + 1) <= n) {
        ++r;
    }
    return r;
}

/// The expression floor(sqrt(a) + 0.5) of the equations 41 to 43 (annex G, iSqrtHalfFloor1): the
/// integer k with k - 1/2 <= sqrt(a) < k + 1/2, that is (2k - 1)^2 <= 4a < (2k + 1)^2.
///
/// @param[in] a a non-negative integer.
/// @return floor(sqrt(a) + 0.5).
inline Wide sqrt_half(Wide a) {
    if (a < 0) {
        fail("sqrt_half: negative argument");
    }
    Wide k = isqrt(a);
    while ((2 * k + 1) * (2 * k + 1) <= 4 * a) {
        ++k;
    }
    while (k > 0 && (2 * k - 1) * (2 * k - 1) > 4 * a) {
        --k;
    }
    return k;
}

/// @param[in] n a positive integer.
/// @return the ceiling of log2(n): the smallest e with 2^e >= n.
inline int ceil_log2(Size n) {
    if (n == 0) {
        fail("ceil_log2: zero");
    }
    int e = 0;
    Size p = 1;
    while (p < n) {
        p *= 2;
        ++e;
    }
    return e;
}

/// @param[in] n a non-negative integer.
/// @param[in] d a positive integer.
/// @return ceil(n / d).
inline Size ceil_div_size(Size n, Size d) { return (n + d - 1) / d; }

// ---- Bit lists --------------------------------------------------------------------------------

/// Appends a field read as an unsigned binary integer, most significant bit first (1.7.3). Values
/// that do not fit are reduced modulo 2^width (equation 8), as the tables say "encoded mod 2^n".
///
/// @param[in,out] out the bit stream.
/// @param[in] value the value, any sign.
/// @param[in] width the number of bits, 1 to 64.
inline void put_unsigned(Bits &out, Wide value, int width) {
    const Wide modulus = pow2(width);
    const Wide reduced = value - modulus * floor_div(value, modulus);
    for (int bit = width - 1; bit >= 0; --bit) {
        out += ((reduced / pow2(bit)) % 2 == 1) ? '1' : '0';
    }
}

/// Appends a field read as a two's complement integer.
///
/// @param[in,out] out the bit stream.
/// @param[in] value the value; must fit in width bits.
/// @param[in] width the number of bits, 1 to 64.
inline void put_signed(Bits &out, Wide value, int width) {
    if (value < -pow2(width - 1) || value > pow2(width - 1) - 1) {
        fail("put_signed: the value does not fit in the width");
    }
    put_unsigned(out, value, width);
}

/// Appends zero bits.
///
/// @param[in,out] out the bit stream.
/// @param[in] count the number of bits.
inline void put_zeros(Bits &out, int count) { out.append(to_size(count), '0'); }

/// A reader of a bit stream.
struct BitReader {
    const Bits &bits;     ///< the stream
    Size pos = 0;         ///< the next bit to read
    bool overrun = false; ///< set when more bits were asked for than the stream holds

    /// @param[in] width the number of bits, 1 to 64.
    /// @return the next width bits as an unsigned integer (zero past the end, and overrun is set).
    Wide unsigned_field(int width) {
        Wide v = 0;
        for (int i = 0; i < width; ++i) {
            if (pos >= bits.size()) {
                overrun = true;
                v *= 2;
            } else {
                v = v * 2 + (bits[pos] == '1' ? 1 : 0);
            }
            ++pos;
        }
        return v;
    }

    /// @param[in] width the number of bits, 1 to 64.
    /// @return the next width bits as a two's complement integer.
    Wide signed_field(int width) {
        const Wide u = unsigned_field(width);
        return u >= pow2(width - 1) ? u - pow2(width) : u;
    }
};

} // namespace testing122x1::reference

#endif // CCSDS122X1B1_FUZZ_REFMODEL_ARITH_HPP
