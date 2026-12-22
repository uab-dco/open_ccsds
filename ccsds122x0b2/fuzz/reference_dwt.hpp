// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Reference models of the integer DWT of CCSDS 122.0-B-2, written for the harnesses and sharing
// no code with the core. They use no boundary forms: the general interior formulas of equations 5
// and 6 (and 10 and 11) are applied to a signal extended by the symmetry of equation 4 (x[-m] =
// x[m] and x[2N-1+m] = x[2N-1-m]), with D[-1] = D[0] for equation 6. Two forms are given: on the
// interleaved signal, and as the lifting scheme of annex D of 120.1-G-3 (a prediction step on the
// odd samples, an update step on the even ones) on the even and odd sequences separately, each
// extended by its own symmetry. Test code, not library code: the STL is used freely.
#ifndef CCSDS122X0B2_FUZZ_REFERENCE_DWT_HPP
#define CCSDS122X0B2_FUZZ_REFERENCE_DWT_HPP

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace reference122 {

using Vec = std::vector<std::int64_t>;

/// The two sets of coefficients of a 1-D transform.
struct Coefficients {
    Vec low;  ///< C[0] to C[N - 1]
    Vec high; ///< D[0] to D[N - 1]
};

/// @param[in] a any integer.
/// @param[in] b a positive integer.
/// @return floor(a / b), the largest integer not above the quotient.
inline std::int64_t floor_div(std::int64_t a, std::int64_t b) {
    std::int64_t quotient = a / b;
    if (a % b != 0 && ((a < 0) != (b < 0))) {
        --quotient;
    }
    return quotient;
}

/// Equation 4: the symmetric extension of a signal of `length` samples.
///
/// @param[in] index any index, at most length - 1 + length - 1 away.
/// @param[in] length the number of samples.
/// @return the index of the sample that stands there.
inline std::size_t mirror_index(std::int64_t index, std::int64_t length) {
    if (index < 0) {
        index = -index;
    }
    if (index > length - 1) {
        index = 2 * (length - 1) - index;
    }
    if (index < 0 || index > length - 1) {
        std::abort();
    }
    return static_cast<std::size_t>(index);
}

/// Forward transform on the interleaved signal extended by equation 4.
///
/// @param[in] x the 2N samples, N at least 3.
/// @return C and D.
inline Coefficients forward_mirrored(const Vec &x) {
    const auto n = static_cast<std::int64_t>(x.size() / 2);
    const auto at = [&x](std::int64_t i) {
        return x[mirror_index(i, static_cast<std::int64_t>(x.size()))];
    };
    Coefficients out;
    out.high.resize(static_cast<std::size_t>(n));
    out.low.resize(static_cast<std::size_t>(n));
    for (std::int64_t j = 0; j < n; ++j) {
        // D_j = x_{2j+1} - floor(9/16 (x_{2j} + x_{2j+2}) - 1/16 (x_{2j-2} + x_{2j+4}) + 1/2)
        out.high[static_cast<std::size_t>(j)] =
            at(2 * j + 1) -
            floor_div(9 * (at(2 * j) + at(2 * j + 2)) - (at(2 * j - 2) + at(2 * j + 4)) + 8, 16);
    }
    for (std::int64_t j = 0; j < n; ++j) {
        // C_j = x_{2j} - floor(-(D_{j-1} + D_j) / 4 + 1/2), with D_{-1} = D_0
        const std::int64_t d_before = out.high[static_cast<std::size_t>(j == 0 ? 0 : j - 1)];
        out.low[static_cast<std::size_t>(j)] =
            at(2 * j) - floor_div(2 - (d_before + out.high[static_cast<std::size_t>(j)]), 4);
    }
    return out;
}

/// Inverse transform: equations 10 and 11 on the extended signal.
///
/// @param[in] c the coefficients C and D, N each, N at least 3.
/// @return the 2N samples.
inline Vec inverse_mirrored(const Coefficients &c) {
    const auto n = static_cast<std::int64_t>(c.low.size());
    const std::int64_t length = 2 * n;
    Vec x(static_cast<std::size_t>(length), 0);
    for (std::int64_t j = 0; j < n; ++j) {
        const std::int64_t d_before = c.high[static_cast<std::size_t>(j == 0 ? 0 : j - 1)];
        x[static_cast<std::size_t>(2 * j)] =
            c.low[static_cast<std::size_t>(j)] +
            floor_div(2 - (d_before + c.high[static_cast<std::size_t>(j)]), 4);
    }
    for (std::int64_t j = 0; j < n; ++j) {
        const auto even = [&x, length](std::int64_t i) { return x[mirror_index(i, length)]; };
        x[static_cast<std::size_t>(2 * j + 1)] =
            c.high[static_cast<std::size_t>(j)] +
            floor_div(9 * (even(2 * j) + even(2 * j + 2)) - (even(2 * j - 2) + even(2 * j + 4)) + 8,
                      16);
    }
    return x;
}

/// Forward transform as lifting steps on the even sequence s and the odd sequence d (annex D of
/// 120.1-G-3): d = d - floor(P(s) + 1/2), then s = s - floor(U(d) + 1/2), with
/// P(s)_l = 9/16 (s_l + s_{l+1}) - 1/16 (s_{l-1} + s_{l+2}) and U(d)_l = -1/4 (d_{l-1} + d_l).
/// Extensions: s_{-1} = s_1, s_N = s_{N-1}, s_{N+1} = s_{N-2}; d_{-1} = d_0.
///
/// @param[in] x the 2N samples, N at least 3.
/// @return C and D.
inline Coefficients forward_lifting(const Vec &x) {
    const std::size_t n = x.size() / 2;
    Vec s(n);
    Vec d(n);
    for (std::size_t l = 0; l < n; ++l) {
        s[l] = x[2 * l];
        d[l] = x[2 * l + 1];
    }
    const auto sx = [&s, n](std::int64_t l) {
        if (l < 0) {
            l = -l; // s_{-1} = s_1
        }
        if (l > static_cast<std::int64_t>(n) - 1) {
            l = 2 * (static_cast<std::int64_t>(n) - 1) + 1 - l; // s_N = s_{N-1}, s_{N+1} = s_{N-2}
        }
        return s[static_cast<std::size_t>(l)];
    };
    for (std::size_t l = 0; l < n; ++l) {
        const auto i = static_cast<std::int64_t>(l);
        d[l] -= floor_div(9 * (sx(i) + sx(i + 1)) - (sx(i - 1) + sx(i + 2)) + 8, 16);
    }
    for (std::size_t l = 0; l < n; ++l) {
        const std::int64_t d_before = d[l == 0 ? 0 : l - 1];
        s[l] -= floor_div(2 - (d_before + d[l]), 4);
    }
    return Coefficients{.low = s, .high = d};
}

} // namespace reference122

#endif // CCSDS122X0B2_FUZZ_REFERENCE_DWT_HPP
