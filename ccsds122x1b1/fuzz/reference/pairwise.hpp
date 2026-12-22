// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// Reference model of CCSDS 122.1-B-1: the mean-subtraction operation (4.5.3) and the pairwise
// operation (4.5.4): scaled variances (equation 36), training parameters B and C (37 to 39), the
// intermediate quantities and weights (41 to 49), the sign s (40), and the lifting forward and
// inverse (50 to 58). Every quantity is an exact integer. The tilde of the text (w1~, p~, t~, the
// square root of two) is dropped from the names. Equations 41 to 49 are read from
// the page image, because the text layer of the document loses the nesting of the floors and square
// roots; they are taken "as drawn", with every floor(x + 0.5) and floor(sqrt(x) + 0.5) evaluated
// exactly (annex G).
#ifndef CCSDS122X1B1_FUZZ_REFMODEL_PAIRWISE_HPP
#define CCSDS122X1B1_FUZZ_REFMODEL_PAIRWISE_HPP

#include "arith.hpp"

namespace testing122x1::reference {

// ---- Mean subtraction (4.5.3) -----------------------------------------------------------------

/// Equation 34, the "should" value of the nominal mean: floor of the arithmetic mean. (The standard
/// permits another value; the model uses this one as its encoder choice.) The Green
/// Book (2.3.3.4) says "the closest integer", equation 34 says the floor; the model follows the
/// equation.
///
/// @param[in] x the input sequence, N >= 1.
/// @return the nominal mean m.
inline Int nominal_mean(const Seq &x) {
    Wide sum = 0;
    for (const Int v : x) {
        sum += v;
    }
    return to_int(floor_div(sum, static_cast<Wide>(x.size())));
}

/// Equation 33.
///
/// @param[in] x the input sequence.
/// @param[in] m the nominal mean.
/// @return y(i) = x(i) - m.
inline Seq mean_subtract(const Seq &x, Int m) {
    Seq y(x.size(), 0);
    for (Size i = 0; i < x.size(); ++i) {
        y[i] = to_int(Wide{x[i]} - Wide{m});
    }
    return y;
}

/// Equation 35.
///
/// @param[in] y the mean-subtracted sequence.
/// @param[in] m the nominal mean.
/// @return x(i) = y(i) + m.
inline Seq mean_restore(const Seq &y, Int m) {
    Seq x(y.size(), 0);
    for (Size i = 0; i < y.size(); ++i) {
        x[i] = to_int(Wide{y[i]} + Wide{m});
    }
    return x;
}

// ---- Training parameters (4.5.4.3) ------------------------------------------------------------

/// The scaled variances and covariance of equation 36.
struct Scaled {
    Wide var_x = 0;  ///< sigma_x^2 tilde
    Wide var_y = 0;  ///< sigma_y^2 tilde
    Wide cov_xy = 0; ///< sigma_x,y tilde
};

/// Equation 36.
///
/// @param[in] x the primary input sequence.
/// @param[in] y the secondary input sequence, of the same length.
/// @return the three scaled quantities, exact.
inline Scaled scaled_statistics(const Seq &x, const Seq &y) {
    if (x.size() != y.size() || x.empty()) {
        fail("scaled_statistics: sequences of different or zero length");
    }
    const Wide n = static_cast<Wide>(x.size());
    Wide sx = 0;
    Wide sy = 0;
    Wide sxx = 0;
    Wide syy = 0;
    Wide sxy = 0;
    for (Size i = 0; i < x.size(); ++i) {
        sx += x[i];
        sy += y[i];
        sxx += Wide{x[i]} * x[i];
        syy += Wide{y[i]} * y[i];
        sxy += Wide{x[i]} * y[i];
    }
    return Scaled{n * sxx - sx * sx, n * syy - sy * sy, n * sxy - sx * sy};
}

/// The training parameters B and C of one pairwise operation.
struct Training {
    int b = 1; ///< B, -1 or 1
    Int c = 0; ///< C, -2^(omega-2) to 2^(omega-2) - 1
};

/// Equations 37 to 39.
///
/// @param[in] s the scaled statistics of the pair.
/// @param[in] omega the arithmetic precision, 9 to 16.
/// @param[in] balanced true for a balanced operation (equation 38), false for an unbalanced one
/// (equation 39).
/// @return B and C.
inline Training train(const Scaled &s, int omega, bool balanced) {
    Training t;
    t.b = s.cov_xy > 0 ? 1 : -1; // equation 37
    const Wide high = pow2(omega - 2) - 1;
    const Wide low = -pow2(omega - 2);
    const bool x_dominates = balanced ? s.var_x >= s.var_y : 2 * s.var_x >= s.var_y;
    Wide c = 0;
    if (s.cov_xy == 0 && x_dominates) {
        c = high;
    } else if (s.cov_xy == 0) {
        c = low;
    } else if (balanced) { // equation 38
        c = floor_div(pow2(omega - 5) * (s.var_x - s.var_y), absolute(s.cov_xy));
    } else { // equation 39
        const Wide denominator = floor_div(181 * absolute(s.cov_xy), 128);
        c = floor_div(pow2(omega - 4) * (2 * s.var_x - s.var_y), denominator);
    }
    if (c < low) {
        c = low;
    }
    if (c > high) {
        c = high;
    }
    t.c = to_int(c);
    return t;
}

// ---- Weights (4.5.4.4) ------------------------------------------------------------------------

/// The intermediate quantities of equations 41 to 43.
struct Intermediates {
    Int t = 0;  ///< t tilde
    Int p = 0;  ///< p tilde
    Int r2 = 0; ///< the integer approximation of the square root of two times 2^(omega+2), (43)
};

/// The weights of 4.5.4.4.
struct Weights {
    Int w1 = 0;
    Int w2 = 0;
    Int w3 = 0;
};

/// Equations 41 to 43.
///
/// @param[in] b B.
/// @param[in] c C.
/// @param[in] omega the arithmetic precision.
/// @return t, p and the square root of two.
inline Intermediates intermediates(int b, Int c, int omega) {
    Intermediates r;
    const Wide cw = c;
    if (cw == pow2(omega - 2) - 1) { // equation 41, first line
        r.t = 0;
    } else if (cw == -pow2(omega - 2)) { // second line
        r.t = to_int(Wide{b} * pow2(omega - 1));
    } else { // third line, from the inside out
        const Wide root = sqrt_half(pow2(8) * cw * cw + pow2(2 * omega));
        const Wide quotient = floor_half(pow2(2 * omega + 1) * cw, root);
        const Wide radicand = pow2(2 * omega - 3) - quotient;
        if (radicand < 0) {
            fail("intermediates: negative radicand in equation 41");
        }
        r.t = to_int(Wide{b} * sqrt_half(radicand));
    }
    r.p = to_int(sqrt_half(pow2(2 * omega + 2) - 16 * Wide{r.t} * r.t)); // equation 42
    r.r2 = to_int(sqrt_half(pow2(2 * omega + 5)));                       // equation 43
    return r;
}

/// @param[in] a a quotient numerator.
/// @param[in] d the denominator, which must not be zero.
/// @return floor(a / d + 0.5), with a check that d is not zero (a zero divisor in a weight would
/// be a hole in the standard, which the exhaustive self-test looks for).
inline Wide weight_quotient(Wide a, Wide d) {
    if (d == 0) {
        fail("weight_quotient: the divisor of a weight is zero");
    }
    return floor_half(a, d);
}

/// Equations 44 to 46, the weights of a balanced pairwise operation.
///
/// @param[in] c C.
/// @param[in] q the intermediate quantities.
/// @param[in] omega the arithmetic precision.
/// @return w1, w2, w3.
inline Weights balanced_weights(Int c, const Intermediates &q, int omega) {
    const Wide t = q.t;
    const Wide p = q.p;
    const Wide r2 = q.r2;
    Weights w;
    if (c < 0) {
        w.w1 = to_int(weight_quotient(pow2(omega - 4) * (2 * p - r2), t)); // (44)
        w.w2 = to_int(weight_quotient(r2 * t, pow2(omega + 3)));           // (45)
        w.w3 = to_int(weight_quotient(pow2(omega - 4) * (4 * p - r2), t)); // (46)
    } else {
        w.w1 = to_int(weight_quotient(pow2(omega - 3) * (r2 - 16 * t), p));
        w.w2 = to_int(weight_quotient(-r2 * p, pow2(omega + 4)));
        w.w3 = to_int(weight_quotient(pow2(omega - 3) * (r2 - 8 * t), p));
    }
    return w;
}

/// Equations 47 to 49, the weights of an unbalanced pairwise operation.
///
/// @param[in] c C.
/// @param[in] q the intermediate quantities.
/// @param[in] omega the arithmetic precision.
/// @return w1, w2, w3.
inline Weights unbalanced_weights(Int c, const Intermediates &q, int omega) {
    const Wide t = q.t;
    const Wide p = q.p;
    const Wide r2 = q.r2;
    Weights w;
    if (c < 0) {
        const Wide inner1 = floor_half(r2 * p, pow2(omega + 2));
        w.w1 = to_int(weight_quotient(pow2(omega - 3) * inner1 - pow2(2 * omega - 1), t)); // (47)
        w.w2 = to_int(weight_quotient(t, 2));                                              // (48)
        const Wide inner3 = floor_half(r2 * p, pow2(omega - 1));
        w.w3 = to_int(weight_quotient(pow2(omega - 5) * inner3 - pow2(2 * omega - 1), t)); // (49)
    } else {
        const Wide inner1 = floor_half(r2 * (pow2(omega - 2) - t), pow2(omega));
        w.w1 = to_int(weight_quotient(pow2(omega - 1) * inner1, p));
        w.w2 = to_int(weight_quotient(-r2 * p, pow2(omega + 4)));
        const Wide inner3 = floor_half(r2 * (pow2(omega) - t), pow2(omega + 2));
        w.w3 = to_int(weight_quotient(pow2(omega - 1) * inner3, p));
    }
    return w;
}

/// 4.5.4.4: the weights of a pairwise operation from its training parameters.
///
/// @param[in] b B.
/// @param[in] c C.
/// @param[in] omega the arithmetic precision.
/// @param[in] balanced the type of the operation.
/// @return w1, w2, w3.
inline Weights weights(int b, Int c, int omega, bool balanced) {
    const Intermediates q = intermediates(b, c, omega);
    return balanced ? balanced_weights(c, q, omega) : unbalanced_weights(c, q, omega);
}

/// Equation 40.
///
/// @param[in] b B.
/// @param[in] c C.
/// @param[in] flip the flip input.
/// @return s, -1 or 1.
inline int sign_s(int b, Int c, bool flip) {
    if (((c >= 0 || b == 1) && !flip) || (c < 0 && b == -1 && flip)) {
        return 1;
    }
    return -1;
}

// ---- Lifting (4.5.4.5, 4.5.4.6) ---------------------------------------------------------------

/// Equation 50.
///
/// @param[in] a an integer.
/// @param[in] w a weight.
/// @param[in] b an integer.
/// @param[in] omega the arithmetic precision.
/// @return a + floor((w b + 2^(omega-2)) / 2^(omega-1)).
inline Int lift(Int a, Int w, Int b, int omega) {
    return to_int(Wide{a} + floor_div(Wide{w} * b + pow2(omega - 2), pow2(omega - 1)));
}

/// Equation 55.
///
/// @param[in] c an integer, c = lift(a, w, b) for some a.
/// @param[in] w a weight.
/// @param[in] b an integer.
/// @param[in] omega the arithmetic precision.
/// @return a.
inline Int unlift(Int c, Int w, Int b, int omega) {
    return to_int(Wide{c} - floor_div(Wide{w} * b + pow2(omega - 2), pow2(omega - 1)));
}

/// The two output values of one step of the pairwise operation.
struct PairValues {
    Int principal = 0; ///< chi
    Int detail = 0;    ///< phi
};

/// Equations 51 to 54: one pair of input values.
///
/// @param[in] x the primary input value.
/// @param[in] y the secondary input value.
/// @param[in] b B.
/// @param[in] c C.
/// @param[in] flip the flip input.
/// @param[in] w the weights.
/// @param[in] omega the arithmetic precision.
/// @return chi and phi.
inline PairValues pair_forward(Int x, Int y, int b, Int c, bool flip, const Weights &w, int omega) {
    const Int s = sign_s(b, c, flip);
    const Int k1 = lift(y, w.w1, x, omega);  // equation 53
    const Int k2 = lift(x, w.w2, k1, omega); // equation 54
    const Int third = lift(k1, w.w3, k2, omega);
    PairValues out;
    if (c < 0) {
        out.principal = s * k2; // equation 51
        out.detail = s * third; // equation 52
    } else {
        out.principal = s * third;
        out.detail = -s * k2;
    }
    return out;
}

/// Equations 56 to 58: one pair of output values.
///
/// @param[in] chi the principal output value.
/// @param[in] phi the detail output value.
/// @param[in] b B.
/// @param[in] c C.
/// @param[in] flip the flip input.
/// @param[in] w the weights.
/// @param[in] omega the arithmetic precision.
/// @return the primary input value x in principal and the secondary input value y in detail.
inline PairValues pair_inverse(Int chi, Int phi, int b, Int c, bool flip, const Weights &w,
                               int omega) {
    const Int s = sign_s(b, c, flip);
    Int k1 = 0;
    Int k2 = 0;
    if (c < 0) {
        k2 = s * chi;                          // equation 57
        k1 = unlift(s * phi, w.w3, k2, omega); // equation 58
    } else {
        k2 = -s * phi;
        k1 = unlift(s * chi, w.w3, k2, omega);
    }
    PairValues out;
    out.principal = unlift(k2, w.w2, k1, omega);         // equation 56, x
    out.detail = unlift(k1, w.w1, out.principal, omega); // y
    return out;
}

/// The result of a pairwise operation on two sequences.
struct PairOutput {
    Seq principal;  ///< {chi_0, ..., chi_(N-1)}
    Seq detail;     ///< {phi_0, ..., phi_(N-1)}
    Training train; ///< B and C, output as side information
};

/// 4.5.4: the whole pairwise operation on two sequences, with the training parameters of 4.5.4.3.3.
///
/// @param[in] x the primary input sequence.
/// @param[in] y the secondary input sequence.
/// @param[in] balanced the type of the operation.
/// @param[in] flip the flip input.
/// @param[in] omega the arithmetic precision.
/// @return the output sequences and B, C.
inline PairOutput pairwise_forward(const Seq &x, const Seq &y, bool balanced, bool flip,
                                   int omega) {
    PairOutput out;
    out.train = train(scaled_statistics(x, y), omega, balanced);
    const Weights w = weights(out.train.b, out.train.c, omega, balanced);
    for (Size i = 0; i < x.size(); ++i) {
        const PairValues v = pair_forward(x[i], y[i], out.train.b, out.train.c, flip, w, omega);
        out.principal.push_back(v.principal);
        out.detail.push_back(v.detail);
    }
    return out;
}

/// 4.5.4.6: the inverse of the pairwise operation, given B and C.
///
/// @param[in] principal the principal output sequence.
/// @param[in] detail the detail output sequence.
/// @param[in] tr B and C.
/// @param[in] balanced the type of the operation.
/// @param[in] flip the flip input.
/// @param[in] omega the arithmetic precision.
/// @return the primary input sequence in principal and the secondary one in detail (the field
/// train is not used).
inline PairOutput pairwise_inverse(const Seq &principal, const Seq &detail, const Training &tr,
                                   bool balanced, bool flip, int omega) {
    PairOutput out;
    out.train = tr;
    const Weights w = weights(tr.b, tr.c, omega, balanced);
    for (Size i = 0; i < principal.size(); ++i) {
        const PairValues v = pair_inverse(principal[i], detail[i], tr.b, tr.c, flip, w, omega);
        out.principal.push_back(v.principal);
        out.detail.push_back(v.detail);
    }
    return out;
}

} // namespace testing122x1::reference

#endif // CCSDS122X1B1_FUZZ_REFMODEL_PAIRWISE_HPP
