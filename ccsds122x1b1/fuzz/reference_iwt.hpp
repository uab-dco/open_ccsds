// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The reference of the IWT of 4.4: the single-level decomposition and its inverse written
// literally from equations 18 to 26 over int64_t vectors that keep L and H apart, the five-level
// decomposition built by the recursion of 4.4.4.1 with the concatenation of equation 27, and the
// single-expression form of G120.3 5.3. Nothing is in place and nothing is shared with the core.
// The floor of a division is the one of its own helper, `floor_over`. Test code.
#ifndef CCSDS122X1B1_FUZZ_REFERENCE_IWT_HPP
#define CCSDS122X1B1_FUZZ_REFERENCE_IWT_HPP

#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace testing122x1 {

using Sequence = std::vector<std::int64_t>;

/// The two outputs of a single-level decomposition.
struct Split {
    Sequence low;  ///< L, p = ceil(N / 2) values
    Sequence high; ///< H, q = floor(N / 2) values
};

/// @param[in] a any value.
/// @param[in] divisor 1 or more.
/// @return the largest integer not above a / divisor.
[[nodiscard]] inline std::int64_t floor_over(std::int64_t a, std::int64_t divisor) {
    std::int64_t q = a / divisor;
    if (a % divisor != 0 && a < 0) {
        --q;
    }
    return q;
}

/// @req 4.4.3.1 Equations 18 to 23.
/// @param[in] x X, N >= 1 values.
/// @return L and H.
[[nodiscard]] inline Split reference_split(const Sequence &x) {
    const std::size_t n = x.size();
    require(n >= 1);
    Split out;
    if (n == 1) {
        out.low = {x[0]};
        return out;
    }
    const std::size_t q = n / 2;
    const std::size_t p = n - q;
    for (std::size_t k = 0; k < q; ++k) {
        if (k == q - 1 && n % 2 == 0) {
            out.high.push_back(x[(2 * k) + 1] - x[2 * k]);
        } else {
            out.high.push_back(x[(2 * k) + 1] - floor_over(x[2 * k] + x[(2 * k) + 2], 2));
        }
    }
    for (std::size_t k = 0; k < p; ++k) {
        if (k == 0) {
            out.low.push_back(x[0] + floor_over(out.high[0] + 1, 2));
        } else if (k == p - 1 && n % 2 == 1) {
            out.low.push_back(x[2 * k] + floor_over(out.high[k - 1] + 1, 2));
        } else {
            out.low.push_back(x[2 * k] + floor_over(out.high[k - 1] + out.high[k] + 2, 4));
        }
    }
    return out;
}

/// @req 4.4.3.2 Equations 24 to 26.
/// @param[in] split L (p values) and H (q values, p = q or p = q + 1), at least one value in all.
/// @return X.
[[nodiscard]] inline Sequence reference_merge(const Split &split) {
    const std::size_t p = split.low.size();
    const std::size_t q = split.high.size();
    const std::size_t n = p + q;
    require(p >= 1 && (p == q || p == q + 1));
    Sequence x(n, 0);
    if (n == 1) {
        x[0] = split.low[0];
        return x;
    }
    for (std::size_t k = 0; k < p; ++k) {
        if (k == 0) {
            x[0] = split.low[0] - floor_over(split.high[0] + 1, 2);
        } else if (k == p - 1 && n % 2 == 1) {
            x[2 * k] = split.low[k] - floor_over(split.high[k - 1] + 1, 2);
        } else {
            x[2 * k] = split.low[k] - floor_over(split.high[k - 1] + split.high[k] + 2, 4);
        }
    }
    for (std::size_t k = 0; k < q; ++k) {
        if (k == q - 1 && n % 2 == 0) {
            x[(2 * k) + 1] = split.high[k] + x[2 * k];
        } else {
            x[(2 * k) + 1] = split.high[k] + floor_over(x[2 * k] + x[(2 * k) + 2], 2);
        }
    }
    return x;
}

/// @req 4.4.4.1 Equation 27.
/// @param[in] x X, N >= 1 values.
/// @return L5, H5, H4, H3, H2, H1 in one sequence of N values.
[[nodiscard]] inline Sequence reference_five(const Sequence &x) {
    Sequence current = x;
    std::vector<Sequence> highs; // H1, H2, ..., H5
    for (int level = 1; level <= 5; ++level) {
        const Split split = reference_split(current);
        highs.push_back(split.high);
        current = split.low;
    }
    Sequence out = current; // L5
    for (std::size_t level = highs.size(); level > 0; --level) {
        out.insert(out.end(), highs[level - 1].begin(), highs[level - 1].end());
    }
    return out;
}

/// @req 4.4.4.2
/// @param[in] y IWT5(X) of N >= 1 values.
/// @return X.
[[nodiscard]] inline Sequence reference_five_inverse(const Sequence &y) {
    // The sizes of L1 ... L5: p_1 = ceil(N / 2), p_n = ceil(p_(n-1) / 2).
    std::vector<std::size_t> low_sizes;
    std::size_t size = y.size();
    for (int level = 1; level <= 5; ++level) {
        size = (size + 1) / 2;
        low_sizes.push_back(size);
    }
    // y = L5 H5 H4 H3 H2 H1: H_n has floor(len(L_(n-1)) / 2) values.
    std::vector<std::size_t> high_sizes(5, 0); // H1 ... H5
    for (std::size_t level = 1; level <= 5; ++level) {
        const std::size_t before = level == 1 ? y.size() : low_sizes[level - 2];
        high_sizes[level - 1] = before / 2;
    }
    std::size_t at = low_sizes[4];
    Sequence current(y.begin(), y.begin() + static_cast<std::ptrdiff_t>(at));
    for (std::size_t level = 5; level > 0; --level) {
        Split split;
        split.low = current;
        split.high.assign(y.begin() + static_cast<std::ptrdiff_t>(at),
                          y.begin() + static_cast<std::ptrdiff_t>(at + high_sizes[level - 1]));
        at += high_sizes[level - 1];
        current = reference_merge(split);
    }
    return current;
}

/// @req G120.3 5.3 (informative): the single-expression form. The read of x(N) as x(N-2), of
/// h(-1) as h(0) and of h(p-1) as h(p-2) removes the special cases of equations 22 and 23.
/// @param[in] x X, N >= 2 values.
/// @return L and H.
[[nodiscard]] inline Split reference_single_expression(const Sequence &x) {
    const std::size_t n = x.size();
    require(n >= 2);
    const std::size_t q = n / 2;
    const std::size_t p = n - q;
    Split out;
    for (std::size_t k = 0; k < q; ++k) {
        const std::size_t after = (2 * k) + 2 < n ? (2 * k) + 2 : n - 2;
        out.high.push_back(x[(2 * k) + 1] - floor_over(x[2 * k] + x[after], 2));
    }
    for (std::size_t k = 0; k < p; ++k) {
        const std::size_t before = k == 0 ? 0 : k - 1;
        const std::size_t at = k < q ? k : p - 2;
        out.low.push_back(x[2 * k] + floor_over(out.high[before] + out.high[at] + 2, 4));
    }
    return out;
}

} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_REFERENCE_IWT_HPP
