// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The reference of the pairwise operation of 4.5.4 and of the mean subtraction of 4.5.3, written
// from the equations of the text (read on the page renderings) and sharing nothing with the core:
//   - the weights of equations 40 to 49, once as a formula template evaluated over two arithmetics:
//     plain int64_t with the helpers of annex G (annex_g.hpp) and the bignum (bigint.hpp), so that
//     the nesting of the roundings is written once and the arithmetic is checked twice;
//   - the lifting of equations 50 to 58 over int64_t;
//   - the scaled variances and covariance of equation 36 and the training parameters of equations
//     37 to 39 over the bignum, and over `__int128` for long sequences.
// It follows the same interpretation as the core, so it protects against slips, not against
// a misreading of the standard. Test code.
// Test code: plain loops read more clearly than the algorithms that cppcheck suggests.
// cppcheck-suppress-file useStlAlgorithm
#ifndef CCSDS122X1B1_FUZZ_REFERENCE_PAIRWISE_HPP
#define CCSDS122X1B1_FUZZ_REFERENCE_PAIRWISE_HPP

#include "annex_g.hpp"
#include "bigint.hpp"
#include "output_rounding.hpp"
#include "reference_iwt.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace testing122x1 {

/// The sign and the weights, as plain numbers.
struct RefWeights {
    std::int64_t t = 0;
    std::int64_t p = 0;
    std::int64_t sqrt2 = 0;
    std::int64_t s = 1;
    std::int64_t w1 = 0;
    std::int64_t w2 = 0;
    std::int64_t w3 = 0;
};

/// Arithmetic of the weights over int64_t with the helpers of annex G.
struct AnnexGArithmetic {
    using Value = std::int64_t;
    static Value num(std::int64_t v) { return v; }
    static Value pw(unsigned e) { return pow2_i64(e); }
    /// floor(a / b + 1/2)
    static Value hu(Value a, Value b) { return annex_g::iDivHalfFloor1(a, b); }
    /// floor(sqrt(a) + 1/2)
    static Value rs(Value a) {
        return static_cast<std::int64_t>(annex_g::iSqrtHalfFloor1(static_cast<std::uint64_t>(a)));
    }
    static std::int64_t out(Value v) { return v; }
};

/// Arithmetic of the weights over the bignum, with the definitions of the text.
struct BigArithmetic {
    using Value = BigInt;
    static Value num(std::int64_t v) { return BigInt::from_int64(v); }
    static Value pw(unsigned e) { return BigInt::pow2(e); }
    static Value hu(const Value &a, const Value &b) { return reference_half_up_div(a, b); }
    static Value rs(const Value &a) { return reference_isqrt_half_up(a); }
    static std::int64_t out(const Value &v) {
        std::int64_t r = 0;
        require(v.to_int64(r));
        return r;
    }
};

/// Equations 40 to 49, written once.
///
/// @tparam A AnnexGArithmetic or BigArithmetic.
/// @param[in] omega 9 to 16.
/// @param[in] b -1 or 1.
/// @param[in] c in -2^(omega-2) to 2^(omega-2) - 1.
/// @param[in] flip the flip input.
/// @param[in] unbalanced whether the operation is unbalanced.
/// @return s, t, p, sqrt(2) and the weights.
template <typename A>
[[nodiscard]] inline RefWeights reference_weights(unsigned omega, int b, int c, bool flip,
                                                  bool unbalanced) {
    using V = typename A::Value;
    const unsigned w = omega;
    RefWeights r;
    r.s = (((c >= 0 || b == 1) && !flip) || (c < 0 && b == -1 && flip)) ? 1 : -1; // (40)
    V t;
    if (c == (1 << (w - 2)) - 1) { // (41)
        t = A::num(0);
    } else if (c == -(1 << (w - 2))) {
        t = A::num(b) * A::pw(w - 1);
    } else {
        const V cc = A::num(c);
        const V root = A::rs((A::pw(8) * cc * cc) + A::pw(2 * w));
        const V inner = A::hu(A::pw((2 * w) + 1) * cc, root);
        t = A::num(b) * A::rs(A::pw((2 * w) - 3) - inner);
    }
    const V p = A::rs(A::pw((2 * w) + 2) - (A::num(16) * t * t)); // (42)
    const V q = A::rs(A::pw((2 * w) + 5));                        // (43)
    V w1;
    V w2;
    V w3;
    if (!unbalanced) {
        if (c < 0) { // (44) to (46)
            w1 = A::hu(A::pw(w - 4) * ((A::num(2) * p) - q), t);
            w2 = A::hu(q * t, A::pw(w + 3));
            w3 = A::hu(A::pw(w - 4) * ((A::num(4) * p) - q), t);
        } else {
            w1 = A::hu(A::pw(w - 3) * (q - (A::num(16) * t)), p);
            w2 = A::hu(-(q * p), A::pw(w + 4));
            w3 = A::hu(A::pw(w - 3) * (q - (A::num(8) * t)), p);
        }
    } else if (c < 0) { // (47) to (49)
        w1 = A::hu((A::pw(w - 3) * A::hu(q * p, A::pw(w + 2))) - A::pw((2 * w) - 1), t);
        w2 = A::hu(t, A::num(2));
        w3 = A::hu((A::pw(w - 5) * A::hu(q * p, A::pw(w - 1))) - A::pw((2 * w) - 1), t);
    } else {
        w1 = A::hu(A::pw(w - 1) * A::hu(q * (A::pw(w - 2) - t), A::pw(w)), p);
        w2 = A::hu(-(q * p), A::pw(w + 4));
        w3 = A::hu(A::pw(w - 1) * A::hu(q * (A::pw(w) - t), A::pw(w + 2)), p);
    }
    r.t = A::out(t);
    r.p = A::out(p);
    r.sqrt2 = A::out(q);
    r.w1 = A::out(w1);
    r.w2 = A::out(w2);
    r.w3 = A::out(w3);
    return r;
}

/// @param[in] a an integer.
/// @param[in] w a weight.
/// @param[in] b an integer.
/// @param[in] omega 9 to 16.
/// @return equation 50.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the arguments of the text
[[nodiscard]] inline std::int64_t reference_lambda(std::int64_t a, std::int64_t w, std::int64_t b,
                                                   unsigned omega) {
    return a +
           floor_over((w * b) + (std::int64_t{1} << (omega - 2)), std::int64_t{1} << (omega - 1));
}

/// The two outputs of a pair, or the two inputs.
struct RefPair {
    std::int64_t first = 0;
    std::int64_t second = 0;
};

/// @req 4.5.4.5 Equations 51 to 54.
/// @param[in] omega 9 to 16.
/// @param[in] c the training parameter C.
/// @param[in] weights the weights and s.
/// @param[in] x the primary input.
/// @param[in] y the secondary input.
/// @return the principal output (first) and the detail output (second).
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the arguments of the text
[[nodiscard]] inline RefPair reference_pairwise_forward(unsigned omega, int c,
                                                        const RefWeights &weights, std::int64_t x,
                                                        std::int64_t y) {
    const std::int64_t k1 = reference_lambda(y, weights.w1, x, omega);
    const std::int64_t k2 = reference_lambda(x, weights.w2, k1, omega);
    const std::int64_t k3 = reference_lambda(k1, weights.w3, k2, omega);
    if (c < 0) {
        return RefPair{.first = weights.s * k2, .second = weights.s * k3};
    }
    return RefPair{.first = weights.s * k3, .second = -weights.s * k2};
}

/// @req 4.5.4.6 Equations 55 to 58.
/// @param[in] omega 9 to 16.
/// @param[in] c the training parameter C.
/// @param[in] weights the weights and s.
/// @param[in] chi the principal output.
/// @param[in] phi the detail output.
/// @return the primary input (first) and the secondary input (second).
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the arguments of the text
[[nodiscard]] inline RefPair reference_pairwise_inverse(unsigned omega, int c,
                                                        const RefWeights &weights, std::int64_t chi,
                                                        std::int64_t phi) {
    const auto inverse_lambda = [omega](std::int64_t out, std::int64_t w, std::int64_t b) {
        return out - floor_over((w * b) + (std::int64_t{1} << (omega - 2)),
                                std::int64_t{1} << (omega - 1));
    };
    const std::int64_t k2 = c < 0 ? weights.s * chi : -weights.s * phi;
    const std::int64_t k1 =
        inverse_lambda(c < 0 ? weights.s * phi : weights.s * chi, weights.w3, k2);
    const std::int64_t x = inverse_lambda(k2, weights.w2, k1);
    const std::int64_t y = inverse_lambda(k1, weights.w1, x);
    return RefPair{.first = x, .second = y};
}

/// The scaled variances and covariance of equation 36, exact.
struct RefMoments {
    BigInt variance_x;
    BigInt variance_y;
    BigInt covariance;
};

/// @param[in] x the primary sequence.
/// @param[in] y the secondary sequence.
/// @return equation 36 over the bignum.
[[nodiscard]] inline RefMoments reference_moments(const Sequence &x, const Sequence &y) {
    require(x.size() == y.size());
    BigInt sx;
    BigInt sy;
    BigInt sxx;
    BigInt syy;
    BigInt sxy;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const BigInt xi = BigInt::from_int64(x[i]);
        const BigInt yi = BigInt::from_int64(y[i]);
        sx = sx + xi;
        sy = sy + yi;
        sxx = sxx + (xi * xi);
        syy = syy + (yi * yi);
        sxy = sxy + (xi * yi);
    }
    const BigInt n = BigInt::from_int64(static_cast<std::int64_t>(x.size()));
    return RefMoments{.variance_x = (n * sxx) - (sx * sx),
                      .variance_y = (n * syy) - (sy * sy),
                      .covariance = (n * sxy) - (sx * sy)};
}

/// B and C.
struct RefTraining {
    int b = 1;
    int c = 0;
};

/// @req 4.5.4.3.3 Equations 37 to 39, over the bignum.
/// @param[in] m the moments.
/// @param[in] omega 9 to 16.
/// @param[in] unbalanced whether the operation is unbalanced.
/// @return B and C.
[[nodiscard]] inline RefTraining reference_training(const RefMoments &m, unsigned omega,
                                                    bool unbalanced) {
    const BigInt zero;
    RefTraining out;
    out.b = zero < m.covariance ? 1 : -1;                                // (37)
    const BigInt low = -BigInt::pow2(omega - 2);                         // -2^(omega-2)
    const BigInt high = BigInt::pow2(omega - 2) - BigInt::from_int64(1); // 2^(omega-2) - 1
    const BigInt scaled_x = unbalanced ? m.variance_x * BigInt::from_int64(2) : m.variance_x;
    BigInt c;
    if (m.covariance == zero) {
        c = scaled_x < m.variance_y ? low : high; // (38), (39): >= goes to the high end
    } else {
        const BigInt magnitude = m.covariance.is_negative() ? -m.covariance : m.covariance;
        const BigInt difference = scaled_x - m.variance_y;
        BigInt quotient;
        if (!unbalanced) {
            quotient = BigInt::floor_div(BigInt::pow2(omega - 5) * difference, magnitude);
        } else {
            const BigInt divisor =
                BigInt::floor_div(BigInt::from_int64(181) * magnitude, BigInt::pow2(7));
            quotient = BigInt::floor_div(BigInt::pow2(omega - 4) * difference, divisor);
        }
        c = quotient < low ? low : quotient;
        c = high < c ? high : c;
    }
    std::int64_t small = 0;
    require(c.to_int64(small));
    out.c = static_cast<int>(small);
    return out;
}

/// @req 4.5.3.3.2 Equation 34.
/// @param[in] x a sequence of at least one sample.
/// @return floor(sum / N).
[[nodiscard]] inline std::int64_t reference_mean(const Sequence &x) {
    std::int64_t sum = 0;
    for (const std::int64_t value : x) {
        sum += value;
    }
    return floor_over(sum, static_cast<std::int64_t>(x.size()));
}

} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_REFERENCE_PAIRWISE_HPP
