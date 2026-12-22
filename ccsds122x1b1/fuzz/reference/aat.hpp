// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// Reference model of CCSDS 122.1-B-1: the arbitrary affine transform (4.6). The inverse of an
// affine operation is user-defined (4.6.3.4, 4.6.6), so the model has no inverse.
#ifndef CCSDS122X1B1_FUZZ_REFMODEL_AAT_HPP
#define CCSDS122X1B1_FUZZ_REFMODEL_AAT_HPP

#include "arith.hpp"
#include "params.hpp"
#include "reading_switches.hpp"

namespace testing122x1::reference {

/// Equation 86: one affine operation A, from a length-N_Z sequence X to a length-N_TZ sequence Y.
/// The rounding [.] stands inside the sum in the drawn equation, so each term
/// q_(j,i) / 2^psi * (x_i + v_i) is rounded to a nearest integer (equation 7) and the rounded
/// terms are added; the note says the operation approximates Y = 2^-psi Q (X + V), which would
/// suggest rounding the sum. The switch in ReadingSwitches selects the interpretation.
///
/// @param[in] x the input sequence X.
/// @param[in] op Q and V.
/// @param[in] psi the scaling factor, 0 to 32.
/// @param[in] ntz N_TZ.
/// @param[in] switches the reading switches.
/// @return Y.
inline Seq affine_forward(const Seq &x, const AffineOp &op, int psi, Size ntz,
                          const ReadingSwitches &switches) {
    const Size nz = x.size();
    Seq y(ntz, 0);
    for (Size j = 0; j < ntz; ++j) {
        Wide sum = 0;
        for (Size i = 0; i < nz; ++i) {
            const Wide product = Wide{op.q[j * nz + i]} * (Wide{x[i]} + Wide{op.v[i]});
            if (switches.aat_rounding == AatRounding::PerTerm) {
                sum += nearest_div(product, pow2(psi));
            } else {
                sum += product;
            }
        }
        if (switches.aat_rounding == AatRounding::AfterSum) {
            sum = nearest_div(sum, pow2(psi));
        }
        y[j] = to_int(sum);
    }
    return y;
}

/// 4.6.4: the AAT of an upshifted input image, region by region (equations 89 and 90).
///
/// @param[in] image the upshifted input image.
/// @param[in] p the parameters (F, psi, N_TZ and the affine operations are used).
/// @param[in] switches the reading switches.
/// @return the transformed image T, with N_TZ bands.
inline Cube aat_apply(const Cube &image, const Params &p, const ReadingSwitches &switches) {
    Cube out(image.nx, image.ny, p.ntz);
    for (Size y = 0; y < image.ny; ++y) {
        const Size r = y / to_size(p.region_height); // equation 90
        for (Size x = 0; x < image.nx; ++x) {
            Seq column(image.nz, 0);
            for (Size z = 0; z < image.nz; ++z) {
                column[z] = image.at(x, y, z);
            }
            const Seq t = affine_forward(column, p.affine[r], p.psi, p.ntz, switches);
            for (Size z = 0; z < p.ntz; ++z) {
                out.at(x, y, z) = t[z];
            }
        }
    }
    return out;
}

} // namespace testing122x1::reference

#endif // CCSDS122X1B1_FUZZ_REFMODEL_AAT_HPP
