// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// Reference model of CCSDS 122.1-B-1: the upshift and downshift stages (section 3) and the
// identity transform (4.3).
#ifndef CCSDS122X1B1_FUZZ_REFMODEL_SHIFT_HPP
#define CCSDS122X1B1_FUZZ_REFMODEL_SHIFT_HPP

#include "arith.hpp"
#include "params.hpp"

namespace testing122x1::reference {

/// Equation 11: every sample is multiplied by 2^U.
///
/// @param[in] image the input image I.
/// @param[in] u the upshift U, 0 to 15.
/// @return the upshifted input image.
inline Cube upshift(const Cube &image, int u) {
    Cube out = image;
    for (Int &s : out.v) {
        s = to_int(Wide{s} * pow2(u));
    }
    return out;
}

/// Equation 13: every sample is multiplied by 2^-D and rounded to the nearest integer with the
/// rounding [.] of equation 7 (a tie goes to the integer closest to zero).
///
/// @param[in] image the transformed image T.
/// @param[in] d the downshift D, 0 to 15.
/// @return the downshifted transformed image.
inline Cube downshift(const Cube &image, int d) {
    Cube out = image;
    for (Int &s : out.v) {
        s = to_int(nearest_div(s, pow2(d)));
    }
    return out;
}

/// Equation 12 (note 2 of 3.2.2): the inverse of the upshift, 2^-U times the sample rounded to a
/// nearest integer with the rounding [.] of equation 7, as the downshift of equation 13 (the page
/// image shows the same brackets in both equations). For a multiple of 2^U, the case of a lossless
/// chain, the rounding does nothing.
///
/// @param[in] image the upshifted image, or an approximation of it.
/// @param[in] u the upshift U.
/// @return the image I.
inline Cube undo_upshift(const Cube &image, int u) {
    Cube out = image;
    for (Int &s : out.v) {
        s = to_int(nearest_div(s, pow2(u)));
    }
    return out;
}

/// Equation 14 (note 3 of 3.2.3): the approximate inverse of the downshift, 2^D times the sample.
///
/// @param[in] image the downshifted image.
/// @param[in] d the downshift D.
/// @return the approximation of the transformed image.
inline Cube undo_downshift(const Cube &image, int d) {
    Cube out = image;
    for (Int &s : out.v) {
        s = to_int(Wide{s} * pow2(d));
    }
    return out;
}

} // namespace testing122x1::reference

#endif // CCSDS122X1B1_FUZZ_REFMODEL_SHIFT_HPP
