// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// Reference model of CCSDS 122.0-B-2: the discrete wavelet transform (section 3). The Float DWT is
// equations 3 and 4 (analysis) and 8 and 9 (synthesis) in long double. The Integer DWT is written
// twice: literally as equations 5 and 6 (analysis) and 10 and 11 (synthesis) with their boundary
// forms, and in plain lifting form (a prediction step on the odd samples, an update step on the
// even ones, with the symmetric extension of equation 4 at the boundaries); the self-test shows
// that the two agree. In one dimension a transformed signal holds the low-pass values C_0 to
// C_(N-1) in its first half and the high-pass values D_0 to D_(N-1) in its second half.
#ifndef CCSDS122X0B2_FUZZ_REFMODEL_DWT_HPP
#define CCSDS122X0B2_FUZZ_REFMODEL_DWT_HPP

#include "bits.hpp"
#include "reading_switches.hpp"
#include "tables.hpp"

#include <array>
#include <cmath>
#include <vector>

namespace testing122::reference {

using Real = long double;

// ---- One dimension, Float DWT -----------------------------------------------------------------

/// Equation 4: the mirror symmetric extension of a signal of len samples, x_m = x_-m for m < 0 and
/// x_(len-1+m) = x_(len-1-m) for m > 0 (applied repeatedly, which only matters for short signals).
///
/// @param[in] m an index, possibly outside 0 to len - 1.
/// @param[in] len the number of samples, at least 2.
/// @return the index of the sample that has the value of x_m.
inline Size mirror_index(Int m, Int len) {
    while (m < 0 || m > len - 1) {
        m = m < 0 ? -m : 2 * (len - 1) - m;
    }
    return to_size(m);
}

/// @param[in] table a symmetric filter, given for i = 0 to size - 1.
/// @param[in] i the index, negative or positive.
/// @return the coefficient of index i.
template <Size N> Real tap(const std::array<Real, N> &table, Int i) {
    const Size k = to_size(absolute(i));
    if (k >= N) {
        fail("tap: index outside the filter");
    }
    return table[k];
}

/// Equation 3 with the extension of equation 4: one level of the 9/7 Float DWT of a signal.
///
/// @param[in] x the signal x_0 to x_(2N-1) of equation 2; N >= 3 (the text states N > 2).
/// @return the 2N values C_0 to C_(N-1), then D_0 to D_(N-1).
inline std::vector<Real> float_forward_1d(const std::vector<Real> &x) {
    const Int len = static_cast<Int>(x.size());
    if (len < 6 || len % 2 != 0) {
        fail("float_forward_1d: need an even length of at least 6");
    }
    const Int n = len / 2;
    std::vector<Real> out(x.size(), 0.0L);
    for (Int j = 0; j < n; ++j) {
        Real c = 0.0L;
        for (Int k = -4; k <= 4; ++k) {
            c += tap(kAnalysisLow, k) * x[mirror_index(2 * j + k, len)];
        }
        Real d = 0.0L;
        for (Int k = -3; k <= 3; ++k) {
            d += tap(kAnalysisHigh, k) * x[mirror_index(2 * j + 1 + k, len)];
        }
        out[to_size(j)] = c;
        out[to_size(n + j)] = d;
    }
    return out;
}

/// Equation 9 for the low-pass coefficients: C_m = C_-m for m < 0 and C_(N-1+m) = C_(N-m) for
/// m > 0.
///
/// @param[in] m an index.
/// @param[in] n the number N of coefficients.
/// @return the index of the coefficient that has the value of C_m.
inline Size low_extension_index(Int m, Int n) {
    while (m < 0 || m > n - 1) {
        m = m < 0 ? -m : 2 * n - 1 - m;
    }
    return to_size(m);
}

/// Equation 9 for the high-pass coefficients: D_m = D_(-m-1) for m < 0 and D_(N-1+m) = D_(N-1-m)
/// for m > 0.
///
/// @param[in] m an index.
/// @param[in] n the number N of coefficients.
/// @return the index of the coefficient that has the value of D_m.
inline Size high_extension_index(Int m, Int n) {
    while (m < 0 || m > n - 1) {
        m = m < 0 ? -m - 1 : 2 * (n - 1) - m;
    }
    return to_size(m);
}

/// Equation 8 with the extension of equation 9: one level of the inverse 9/7 Float DWT.
///
/// @param[in] t the 2N values C_0 to C_(N-1), then D_0 to D_(N-1); N >= 3.
/// @return the signal x_0 to x_(2N-1).
inline std::vector<Real> float_inverse_1d(const std::vector<Real> &t) {
    const Int len = static_cast<Int>(t.size());
    if (len < 6 || len % 2 != 0) {
        fail("float_inverse_1d: need an even length of at least 6");
    }
    const Int n = len / 2;
    const auto c = [&](Int m) { return t[low_extension_index(m, n)]; };
    const auto d = [&](Int m) { return t[to_size(n) + high_extension_index(m, n)]; };
    std::vector<Real> x(t.size(), 0.0L);
    for (Int j = 0; j < n; ++j) {
        Real even = 0.0L;
        for (Int k = -1; k <= 1; ++k) {
            even += tap(kSynthesisLow, 2 * k) * c(j + k);
        }
        for (Int k = -2; k <= 1; ++k) {
            even += tap(kSynthesisHigh, 2 * k + 1) * d(j + k);
        }
        Real odd = 0.0L;
        for (Int k = -1; k <= 2; ++k) {
            odd += tap(kSynthesisLow, 2 * k - 1) * c(j + k);
        }
        for (Int k = -2; k <= 2; ++k) {
            odd += tap(kSynthesisHigh, 2 * k) * d(j + k);
        }
        x[to_size(2 * j)] = even;
        x[to_size(2 * j + 1)] = odd;
    }
    return x;
}

// ---- One dimension, Integer DWT ---------------------------------------------------------------

/// @param[in] x the signal, 2N values, N >= 3 (equation 5 needs the samples x_0 to x_4 and the
///            three special positions j = 0, N-2, N-1 are distinct from N = 3 on).
/// @return its length 2N.
inline Int checked_length(const std::vector<Int> &x) {
    const Int len = static_cast<Int>(x.size());
    if (len < 6 || len % 2 != 0) {
        fail("integer DWT: need an even length of at least 6");
    }
    return len;
}

/// Equations 5 and 6, written as they are, with the boundary forms of j = 0, N-2 and N-1.
/// floor(a/16 + 1/2) is written floor_div(a + 8, 16); floor(a/4 + 1/2) as floor_div(a + 2, 4),
/// and so on, which is exact.
///
/// @param[in] x the signal x_0 to x_(2N-1), N >= 3.
/// @return the 2N values C_0 to C_(N-1), then D_0 to D_(N-1).
inline std::vector<Int> int_forward_1d_literal(const std::vector<Int> &x) {
    const Int len = checked_length(x);
    const Int n = len / 2;
    const auto s = [&](Int i) { return x[to_size(i)]; };
    std::vector<Int> dd(to_size(n), 0);
    std::vector<Int> cc(to_size(n), 0);
    // Equation 5.
    dd[0] = s(1) - floor_div(9 * (s(0) + s(2)) - (s(2) + s(4)) + 8, 16);
    for (Int j = 1; j <= n - 3; ++j) {
        dd[to_size(j)] =
            s(2 * j + 1) -
            floor_div(9 * (s(2 * j) + s(2 * j + 2)) - (s(2 * j - 2) + s(2 * j + 4)) + 8, 16);
    }
    dd[to_size(n - 2)] =
        s(2 * n - 3) -
        floor_div(9 * (s(2 * n - 4) + s(2 * n - 2)) - (s(2 * n - 6) + s(2 * n - 2)) + 8, 16);
    dd[to_size(n - 1)] = s(2 * n - 1) - floor_div(9 * s(2 * n - 2) - s(2 * n - 4) + 4, 8);
    // Equation 6.
    cc[0] = s(0) - floor_div(-dd[0] + 1, 2);
    for (Int j = 1; j <= n - 1; ++j) {
        cc[to_size(j)] = s(2 * j) - floor_div(-(dd[to_size(j - 1)] + dd[to_size(j)]) + 2, 4);
    }
    std::vector<Int> out(cc);
    out.insert(out.end(), dd.begin(), dd.end());
    return out;
}

/// The prediction value of equation 5 for the odd sample 2j+1, general form: floor(9/16 (x_2j +
/// x_2j+2) - 1/16 (x_2j-2 + x_2j+4) + 1/2), reading the even samples through the extension of
/// equation 4.
///
/// @param[in] even a signal whose even-indexed samples are valid.
/// @param[in] j the index of the odd sample 2j+1.
/// @return the value that is subtracted from (analysis) or added to (synthesis) the odd sample.
inline Int lifting_prediction(const std::vector<Int> &even, Int j) {
    const Int len = static_cast<Int>(even.size());
    const auto e = [&](Int i) { return even[mirror_index(i, len)]; };
    return floor_div(9 * (e(2 * j) + e(2 * j + 2)) - (e(2 * j - 2) + e(2 * j + 4)) + 8, 16);
}

/// The update value of equation 6 for the even sample 2j: floor(-(D_j-1 + D_j)/4 + 1/2), with D_-1
/// equal to D_0 (the extension of equation 9 for D, which makes the first form of equation 6 the
/// case j = 0 of the second).
///
/// @param[in] d the high-pass values D_0 to D_(N-1).
/// @param[in] j the index j of the even sample.
/// @return the value that is subtracted from (analysis) or added to (synthesis) the even sample.
inline Int lifting_update(const std::vector<Int> &d, Int j) {
    const Int n = static_cast<Int>(d.size());
    const Int previous = d[high_extension_index(j - 1, n)];
    return floor_div(-(previous + d[to_size(j)]) + 2, 4);
}

/// The Integer DWT in lifting form: step 1 predicts the odd samples (equation 5 in its general
/// form), step 2 updates the even samples (equation 6 in its general form).
///
/// @param[in] x the signal x_0 to x_(2N-1), N >= 3.
/// @return the 2N values C_0 to C_(N-1), then D_0 to D_(N-1).
inline std::vector<Int> int_forward_1d_lifting(const std::vector<Int> &x) {
    const Int len = checked_length(x);
    const Int n = len / 2;
    std::vector<Int> d(to_size(n), 0);
    std::vector<Int> c(to_size(n), 0);
    for (Int j = 0; j < n; ++j) {
        d[to_size(j)] = x[to_size(2 * j + 1)] - lifting_prediction(x, j);
    }
    for (Int j = 0; j < n; ++j) {
        c[to_size(j)] = x[to_size(2 * j)] - lifting_update(d, j);
    }
    std::vector<Int> out(c);
    out.insert(out.end(), d.begin(), d.end());
    return out;
}

/// Equations 10 and 11, written as they are: the even samples first, then the odd ones.
///
/// @param[in] t the 2N values C_0 to C_(N-1), then D_0 to D_(N-1); N >= 3.
/// @return the signal x_0 to x_(2N-1).
inline std::vector<Int> int_inverse_1d_literal(const std::vector<Int> &t) {
    const Int len = checked_length(t);
    const Int n = len / 2;
    const auto c = [&](Int j) { return t[to_size(j)]; };
    const auto d = [&](Int j) { return t[to_size(n + j)]; };
    std::vector<Int> x(t.size(), 0);
    const auto s = [&](Int i) -> Int & { return x[to_size(i)]; };
    // Equation 10.
    s(0) = c(0) + floor_div(-d(0) + 1, 2);
    for (Int j = 1; j <= n - 1; ++j) {
        s(2 * j) = c(j) + floor_div(-(d(j - 1) + d(j)) + 2, 4);
    }
    // Equation 11.
    s(1) = d(0) + floor_div(9 * (s(0) + s(2)) - (s(2) + s(4)) + 8, 16);
    for (Int j = 1; j <= n - 3; ++j) {
        s(2 * j + 1) =
            d(j) + floor_div(9 * (s(2 * j) + s(2 * j + 2)) - (s(2 * j - 2) + s(2 * j + 4)) + 8, 16);
    }
    s(2 * n - 3) =
        d(n - 2) +
        floor_div(9 * (s(2 * n - 4) + s(2 * n - 2)) - (s(2 * n - 6) + s(2 * n - 2)) + 8, 16);
    s(2 * n - 1) = d(n - 1) + floor_div(9 * s(2 * n - 2) - s(2 * n - 4) + 4, 8);
    return x;
}

/// The inverse Integer DWT in lifting form: undo the update step on the even samples, then undo
/// the prediction step on the odd ones.
///
/// @param[in] t the 2N values C_0 to C_(N-1), then D_0 to D_(N-1); N >= 3.
/// @return the signal x_0 to x_(2N-1).
inline std::vector<Int> int_inverse_1d_lifting(const std::vector<Int> &t) {
    const Int len = checked_length(t);
    const Int n = len / 2;
    const std::vector<Int> c(t.begin(), t.begin() + n);
    const std::vector<Int> d(t.begin() + n, t.end());
    std::vector<Int> x(t.size(), 0);
    for (Int j = 0; j < n; ++j) {
        x[to_size(2 * j)] = c[to_size(j)] + lifting_update(d, j);
    }
    for (Int j = 0; j < n; ++j) {
        x[to_size(2 * j + 1)] = d[to_size(j)] + lifting_prediction(x, j);
    }
    return x;
}

// ---- Two dimensions ----------------------------------------------------------------------------

/// A matrix of rows x cols values, row by row.
template <class T> struct Grid {
    Size rows = 0;
    Size cols = 0;
    std::vector<T> v;

    Grid() = default;
    /// @param[in] r number of rows.
    /// @param[in] c number of columns.
    Grid(Size r, Size c) : rows(r), cols(c), v(r * c) {}

    /// @param[in] r row.
    /// @param[in] c column.
    /// @return the value at (r, c).
    T &at(Size r, Size c) { return v[r * cols + c]; }
    /// @param[in] r row.
    /// @param[in] c column.
    /// @return the value at (r, c).
    const T &at(Size r, Size c) const { return v[r * cols + c]; }
};

/// 3.5: a one-dimensional transform applied to every row of the region of the first r rows and c
/// columns, in place.
///
/// @param[in,out] g the matrix.
/// @param[in] r number of rows of the region.
/// @param[in] c number of columns of the region.
/// @param[in] f the one-dimensional transform.
template <class T, class F> void transform_rows(Grid<T> &g, Size r, Size c, F f) {
    for (Size i = 0; i < r; ++i) {
        std::vector<T> line(c);
        for (Size j = 0; j < c; ++j) {
            line[j] = g.at(i, j);
        }
        line = f(line);
        for (Size j = 0; j < c; ++j) {
            g.at(i, j) = line[j];
        }
    }
}

/// A one-dimensional transform applied to every column of the region, in place.
///
/// @param[in,out] g the matrix.
/// @param[in] r number of rows of the region.
/// @param[in] c number of columns of the region.
/// @param[in] f the one-dimensional transform.
template <class T, class F> void transform_columns(Grid<T> &g, Size r, Size c, F f) {
    for (Size j = 0; j < c; ++j) {
        std::vector<T> line(r);
        for (Size i = 0; i < r; ++i) {
            line[i] = g.at(i, j);
        }
        line = f(line);
        for (Size i = 0; i < r; ++i) {
            g.at(i, j) = line[i];
        }
    }
}

/// 3.5, 3.7: the three-level two-dimensional transform. Each level transforms the rows, then the
/// columns, of the LL subband of the previous level (the top left corner), giving the layout of
/// figures 3-1(c) and 3-2: LL at the top left, HL at the top right, LH at the bottom left, HH at
/// the bottom right.
///
/// @param[in,out] g the image, whose sizes are multiples of 8 (3.2.5), at least 24 so that the
///                  one-dimensional signals of the third level have N >= 3.
/// @param[in] f the one-dimensional forward transform.
template <class T, class F> void forward_3_levels(Grid<T> &g, F f) {
    if (g.rows % 8 != 0 || g.cols % 8 != 0 || g.rows < 24 || g.cols < 24) {
        fail("forward_3_levels: sizes must be multiples of 8 and at least 24");
    }
    for (Size level = 0; level < 3; ++level) {
        const Size r = g.rows >> level;
        const Size c = g.cols >> level;
        transform_rows(g, r, c, f);
        transform_columns(g, r, c, f);
    }
}

/// 3.6, 3.8: the inverse of forward_3_levels: level 3 first; each level inverts the columns, then
/// the rows.
///
/// @param[in,out] g the transformed image.
/// @param[in] f the one-dimensional inverse transform.
template <class T, class F> void inverse_3_levels(Grid<T> &g, F f) {
    if (g.rows % 8 != 0 || g.cols % 8 != 0 || g.rows < 24 || g.cols < 24) {
        fail("inverse_3_levels: sizes must be multiples of 8 and at least 24");
    }
    for (Size level = 3; level > 0; --level) {
        const Size r = g.rows >> (level - 1);
        const Size c = g.cols >> (level - 1);
        transform_columns(g, r, c, f);
        transform_rows(g, r, c, f);
    }
}

/// 3.2.5: padding to sizes that are multiples of eight: columns are appended at the right, copies
/// of the right-most column; then rows at the bottom, copies of the last row.
///
/// @param[in] image the image.
/// @return the padded image.
inline Grid<Int> pad_image(const Grid<Int> &image) {
    const Size pr = (image.rows + 7) / 8 * 8;
    const Size pc = (image.cols + 7) / 8 * 8;
    Grid<Int> out(pr, pc);
    for (Size r = 0; r < pr; ++r) {
        for (Size c = 0; c < pc; ++c) {
            out.at(r, c) =
                image.at(r < image.rows ? r : image.rows - 1, c < image.cols ? c : image.cols - 1);
        }
    }
    return out;
}

/// The subband that holds the coefficient at (r, c) of a transformed image of rows x cols.
///
/// @param[in] r row.
/// @param[in] c column.
/// @param[in] rows rows of the image.
/// @param[in] cols columns of the image.
/// @return the subband.
inline Subband subband_of(Size r, Size c, Size rows, Size cols) {
    for (Size level = 1; level <= 3; ++level) {
        const Size hr = rows >> level;
        const Size hc = cols >> level;
        const bool low_r = r < hr;
        const bool low_c = c < hc;
        if (low_r && low_c) {
            if (level == 3) {
                return kLL3;
            }
            continue;
        }
        if (low_r) { // horizontally high-pass, vertically low-pass
            return level == 1 ? kHL1 : (level == 2 ? kHL2 : kHL3);
        }
        if (low_c) { // horizontally low-pass, vertically high-pass
            return level == 1 ? kLH1 : (level == 2 ? kLH2 : kLH3);
        }
        return level == 1 ? kHH1 : (level == 2 ? kHH2 : kHH3);
    }
    fail("subband_of: unreachable");
}

/// 3.9.2: multiplies every coefficient of the Integer DWT by the weight 2^e of its subband.
///
/// @param[in,out] g the transformed image.
/// @param[in] exponent the exponent e of each subband, in the order of Subband.
inline void apply_weights(Grid<Int> &g, const std::array<int, 10> &exponent) {
    for (Size r = 0; r < g.rows; ++r) {
        for (Size c = 0; c < g.cols; ++c) {
            const Size sb = static_cast<Size>(subband_of(r, c, g.rows, g.cols));
            g.at(r, c) *= pow2(exponent[sb]);
        }
    }
}

/// 3.1: rounds a coefficient of the Float DWT to an integer.
///
/// @param[in] v the value.
/// @param[in] rule how a value exactly half way is rounded (the text only says
///                 "rounded to the respective nearest integers").
/// @return the nearest integer.
inline Int round_to_integer(Real v, TieRule rule) {
    switch (rule) {
    case TieRule::AwayFromZero:
        return static_cast<Int>(v < 0 ? -std::floor(-v + 0.5L) : std::floor(v + 0.5L));
    case TieRule::ToEven:
        return static_cast<Int>(std::nearbyint(v));
    case TieRule::TowardPositive:
        return static_cast<Int>(std::floor(v + 0.5L));
    }
    fail("round_to_integer: unknown rule");
}

/// 3.1: the coefficients of the Float DWT rounded to integers.
///
/// @param[in] g the transformed image.
/// @param[in] rule the tie rule.
/// @return the integer coefficients.
inline Grid<Int> round_coefficients(const Grid<Real> &g, TieRule rule) {
    Grid<Int> out(g.rows, g.cols);
    for (Size i = 0; i < g.v.size(); ++i) {
        out.v[i] = round_to_integer(g.v[i], rule);
    }
    return out;
}

} // namespace testing122::reference

#endif // CCSDS122X0B2_FUZZ_REFMODEL_DWT_HPP
