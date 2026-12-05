// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// Reference model of CCSDS 122.1-B-1: the integer wavelet transform (4.4). The single-level
// decomposition is equations 21 to 23 (forward) and 24 to 26 (inverse) with their three or two
// cases written as the text gives them; the five-level decomposition is the recursive form of
// 4.4.4: the transform of n levels of X is the transform of n - 1 levels of L1, followed by H1.
#ifndef CCSDS122X1B1_FUZZ_REFMODEL_IWT_HPP
#define CCSDS122X1B1_FUZZ_REFMODEL_IWT_HPP

#include "arith.hpp"

namespace testing122x1::reference {

/// The two outputs of a single-level decomposition (4.4.3.1.1).
struct LowHigh {
    Seq low;  ///< L, length ceil(N / 2)
    Seq high; ///< H, length floor(N / 2)
};

/// 4.4.3.1: the single-level IWT decomposition.
///
/// @param[in] x the input sequence X, N >= 1.
/// @return L and H.
inline LowHigh iwt_forward_single(const Seq &x) {
    const Int n = static_cast<Int>(x.size());
    if (n < 1) {
        fail("iwt_forward_single: empty sequence");
    }
    LowHigh out;
    const Int p = (n + 1) / 2; // ceil(N / 2)
    const Int q = n / 2;       // floor(N / 2)
    if (n == 1) {              // equation 21
        out.low = {x[0]};
        return out;
    }
    const auto xs = [&](Int i) { return Wide{x[to_size(i)]}; };
    out.high.assign(to_size(q), 0);
    for (Int k = 0; k <= q - 1; ++k) { // equation 22
        if (k == q - 1 && n % 2 == 0) {
            out.high[to_size(k)] = to_int(xs(2 * k + 1) - xs(2 * k));
        } else {
            out.high[to_size(k)] = to_int(xs(2 * k + 1) - floor_div(xs(2 * k) + xs(2 * k + 2), 2));
        }
    }
    const auto hs = [&](Int i) { return Wide{out.high[to_size(i)]}; };
    out.low.assign(to_size(p), 0);
    for (Int k = 0; k <= p - 1; ++k) { // equation 23
        if (k == 0) {
            out.low[to_size(k)] = to_int(xs(0) + floor_div(hs(0) + 1, 2));
        } else if (k == p - 1 && n % 2 == 1) {
            out.low[to_size(k)] = to_int(xs(2 * k) + floor_div(hs(k - 1) + 1, 2));
        } else {
            out.low[to_size(k)] = to_int(xs(2 * k) + floor_div(hs(k - 1) + hs(k) + 2, 4));
        }
    }
    return out;
}

/// 4.4.3.2: the inverse single-level IWT.
///
/// @param[in] low the sequence L, p >= 1 values.
/// @param[in] high the sequence H, q values with p = q or p = q + 1.
/// @return X, with N = p + q values.
inline Seq iwt_inverse_single(const Seq &low, const Seq &high) {
    const Int p = static_cast<Int>(low.size());
    const Int q = static_cast<Int>(high.size());
    if (p < 1 || (p != q && p != q + 1)) {
        fail("iwt_inverse_single: L must have ceil(N/2) and H floor(N/2) values");
    }
    const Int n = p + q;
    if (n == 1) { // equation 24
        return {low[0]};
    }
    Seq x(to_size(n), 0);
    const auto ls = [&](Int i) { return Wide{low[to_size(i)]}; };
    const auto hs = [&](Int i) { return Wide{high[to_size(i)]}; };
    for (Int k = 0; k <= p - 1; ++k) { // equation 25
        if (k == 0) {
            x[to_size(2 * k)] = to_int(ls(0) - floor_div(hs(0) + 1, 2));
        } else if (k == p - 1 && n % 2 == 1) {
            x[to_size(2 * k)] = to_int(ls(k) - floor_div(hs(k - 1) + 1, 2));
        } else {
            x[to_size(2 * k)] = to_int(ls(k) - floor_div(hs(k - 1) + hs(k) + 2, 4));
        }
    }
    for (Int k = 0; k <= q - 1; ++k) { // equation 26 (the even-indexed samples are known)
        if (k == q - 1 && n % 2 == 0) {
            x[to_size(2 * k + 1)] = to_int(hs(k) + Wide{x[to_size(2 * k)]});
        } else {
            x[to_size(2 * k + 1)] =
                to_int(hs(k) + floor_div(Wide{x[to_size(2 * k)]} + Wide{x[to_size(2 * k + 2)]}, 2));
        }
    }
    return x;
}

/// 4.4.4.1 in its recursive form: the decomposition of a given number of levels.
///
/// @param[in] x the input sequence.
/// @param[in] levels the number of single-level decompositions, 0 to 5.
/// @return L_levels, H_levels, ..., H_2, H_1 (equation 27 for five levels).
inline Seq iwt_forward_levels(const Seq &x, int levels) {
    if (levels == 0) {
        return x;
    }
    const LowHigh first = iwt_forward_single(x);
    Seq out = iwt_forward_levels(first.low, levels - 1);
    out.insert(out.end(), first.high.begin(), first.high.end());
    return out;
}

/// 4.4.4.2 in its recursive form: undoes iwt_forward_levels.
///
/// @param[in] y the decomposition, N >= 1 values.
/// @param[in] levels the number of levels, 0 to 5.
/// @return the original sequence X.
inline Seq iwt_inverse_levels(const Seq &y, int levels) {
    if (levels == 0) {
        return y;
    }
    const Size p = (y.size() + 1) / 2; // the first p values are the decomposition of L1
    const Seq inner(y.begin(), y.begin() + static_cast<std::ptrdiff_t>(p));
    const Seq high(y.begin() + static_cast<std::ptrdiff_t>(p), y.end());
    return iwt_inverse_single(iwt_inverse_levels(inner, levels - 1), high);
}

/// @param[in] x a sequence of N_Z samples.
/// @return IWT5(X), equation 27.
inline Seq iwt5_forward(const Seq &x) { return iwt_forward_levels(x, 5); }

/// @param[in] y a sequence of N_Z values.
/// @return the inverse five-level decomposition.
inline Seq iwt5_inverse(const Seq &y) { return iwt_inverse_levels(y, 5); }

/// 4.4.5, equation 28: the IWT of an image, along z for every x and y.
///
/// @param[in] image the upshifted input image.
/// @return the transformed image.
template <typename CubeType> CubeType iwt_apply(const CubeType &image) {
    CubeType out = image;
    for (Size y = 0; y < image.ny; ++y) {
        for (Size x = 0; x < image.nx; ++x) {
            Seq column(image.nz, 0);
            for (Size z = 0; z < image.nz; ++z) {
                column[z] = image.at(x, y, z);
            }
            const Seq t = iwt5_forward(column);
            for (Size z = 0; z < image.nz; ++z) {
                out.at(x, y, z) = t[z];
            }
        }
    }
    return out;
}

/// 4.4.7, equation 29: the inverse IWT of an image.
///
/// @param[in] image the transformed image.
/// @return the upshifted input image.
template <typename CubeType> CubeType iwt_unapply(const CubeType &image) {
    CubeType out = image;
    for (Size y = 0; y < image.ny; ++y) {
        for (Size x = 0; x < image.nx; ++x) {
            Seq column(image.nz, 0);
            for (Size z = 0; z < image.nz; ++z) {
                column[z] = image.at(x, y, z);
            }
            const Seq t = iwt5_inverse(column);
            for (Size z = 0; z < image.nz; ++z) {
                out.at(x, y, z) = t[z];
            }
        }
    }
    return out;
}

} // namespace testing122x1::reference

#endif // CCSDS122X1B1_FUZZ_REFMODEL_IWT_HPP
