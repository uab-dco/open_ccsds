// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the affine operation of the AAT (core/aat.hpp). Input format: format_aat.hpp.
//
// Properties, for NZ from 1 to 32 inputs, NTZ from 1 to NZ outputs, Psi from 0 to 31, samples of 1
// to 31 bits (signed or unsigned, spread or at the extremes), matrices and vectors of every
// magnitude up to the extremes of 4.6.3.2.3 (-2^31 and 2^31 - 1):
//   - every output of the core equals equation 86 evaluated over the bignum, with [x] of equation 7
//     (ties toward zero) applied to each term, and the output texts agree;
//   - bound (G120.3 5.2.4, written per input): the term of an input i is at most
//     |q| |x_i + v_i| / 2^Psi + 1/2 in magnitude, so 2^(Psi+1) |y_j| <= 2 sum |q_(j,i)| |x_i + v_i|
//     + NZ 2^Psi;
//   - Psi above 31 is refused by validate_aat_psi;
//   - derived mode (G120.3 3.4.2): with Q = [2^(D-U+Psi) Q'] and V = [2^U V'] each q / 2^Psi
//     is within 2^(-Psi-1) of 2^(D-U) q', each v is within 1/2 of 2^U v', and the downshifted
//     output is within
//        1/2 + sum over i of (2^-U |q'| / 2 + 2^(-Psi-1) (2^(U-D) |x_i + v'_i| + 2^(-D) / 2) +
//        2^(-D) / 2)
//     of the real value sum of q'_(j,i) (x_i + v'_i) (the bound that follows from the three
//     roundings; it is wider than the figure of G120.3 3.4.2).
//
// @req 4.6.3 (equation 86)
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x1b1/core/aat.hpp>
#include <devtool/fuzz.hpp>

#include "format_aat.hpp"
#include "output_aat.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace {

using testing122x1::BigInt;
using testing122x1::require;

/// @param[in] value an integer.
/// @return its magnitude.
BigInt magnitude(const BigInt &value) { return value.is_negative() ? -value : value; }

/// The bound of the sum of the terms.
///
/// @param[in] p the prepared matrix, vector and samples.
/// @param[in] in the input.
/// @param[in] k the vector.
/// @param[in] y the exact outputs.
void check_bound(const testing122x1::AatPrepared &p, const inputfmt::aat::Input &in, std::size_t k,
                 const std::vector<BigInt> &y) {
    for (std::size_t j = 0; j < in.outputs; ++j) {
        BigInt sum;
        for (std::size_t i = 0; i < in.bands; ++i) {
            const BigInt shifted = BigInt::from_int64(p.x[k][i]) + BigInt::from_int64(p.v[i]);
            sum =
                sum + (magnitude(BigInt::from_int64(p.q[(j * in.bands) + i])) * magnitude(shifted));
        }
        const BigInt left = magnitude(y[j]).shifted_left(in.psi + 1U);
        const BigInt right =
            sum.shifted_left(1U) +
            BigInt::from_int64(static_cast<std::int64_t>(in.bands)).shifted_left(in.psi);
        require(left <= right);
    }
}

/// The derivation of Q and V and the error of the downshifted output.
///
/// @param[in] p the prepared matrix, vector and samples.
/// @param[in] in the derived input.
/// @param[in] k the vector.
/// @param[in] y the exact outputs.
void check_derived(const testing122x1::AatPrepared &p, const inputfmt::aat::Input &in,
                   std::size_t k, const std::vector<BigInt> &y) {
    constexpr unsigned kScale = 100; // everything below is multiplied by 2^kScale: exact integers
    const auto pw = [](unsigned e) { return BigInt::pow2(e); };
    for (std::size_t j = 0; j < in.outputs; ++j) {
        // |q 2^(8+U) - q' 2^(D+Psi)| <= 2^(7+U), with q' = numerator
        BigInt real = BigInt::from_int64(0); // sum q' (x + v') times 2^16
        BigInt allowed = pw(kScale - 1U);    // 1/2, the rounding of the downshift
        for (std::size_t i = 0; i < in.bands; ++i) {
            const std::size_t at = (j * in.bands) + i;
            const BigInt q = BigInt::from_int64(p.q[at]);
            const BigInt numerator = BigInt::from_int64(in.matrix[at]);
            require(magnitude(q.shifted_left(8U + in.upshift) -
                              numerator.shifted_left(in.downshift + in.psi)) <=
                    pw(7U + in.upshift));
            const BigInt sample = BigInt::from_int64(in.vectors[k][i]);
            const BigInt offset = BigInt::from_int64(in.offsets[i]);
            const BigInt shifted = sample.shifted_left(8U) + offset; // (x + v') 2^8
            real = real + (numerator * shifted);
            // 2^-U |q'| / 2, with q' = numerator / 2^8
            allowed = allowed + (magnitude(numerator) * pw(kScale - 8U - in.upshift - 1U));
            // 2^(-Psi-1) 2^(U-D) |x + v'| and 2^(-Psi-1) 2^(-D) / 2
            allowed = allowed + (magnitude(shifted) *
                                 pw(kScale - in.psi - 1U + in.upshift - in.downshift - 8U));
            allowed = allowed + pw(kScale - in.psi - 1U - in.downshift - 1U);
            // 2^(-D) / 2, the rounding of the term
            allowed = allowed + pw(kScale - in.downshift - 1U);
        }
        const BigInt down = testing122x1::reference_tie_zero_shift(y[j], in.downshift);
        // down * 2^100 - real * 2^(100 - 16)
        const BigInt error = down.shifted_left(kScale) - real.shifted_left(kScale - 16U);
        require(magnitude(error) <= allowed);
    }
    for (std::size_t i = 0; i < in.bands; ++i) {
        const BigInt v = BigInt::from_int64(p.v[i]);
        const BigInt numerator = BigInt::from_int64(in.offsets[i]);
        require(magnitude(v.shifted_left(8U) - numerator.shifted_left(in.upshift)) <= pw(7U));
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    require(testing122x1::aat_output(input) == testing122x1::aat_reference_output(input));
    for (unsigned psi = 0; psi < 48; ++psi) {
        require((ccsds122x1::validate_aat_psi(psi) == ccsds122x1::Status::Ok) == (psi <= 31U));
    }
    const inputfmt::aat::Input in = inputfmt::aat::parse(input);
    const testing122x1::AatPrepared p = testing122x1::aat_prepare(in);
    if (p.refused) {
        return 0;
    }
    for (std::size_t k = 0; k < p.x.size(); ++k) {
        const std::vector<BigInt> y = testing122x1::aat_exact(p, in, k);
        if (!testing122x1::all_fit(y)) {
            continue;
        }
        check_bound(p, in, k, y);
        if (in.derived) {
            check_derived(p, in, k, y);
        }
    }
    return 0;
}
