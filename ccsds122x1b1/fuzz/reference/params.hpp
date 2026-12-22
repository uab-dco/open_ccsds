// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// Reference model of CCSDS 122.1-B-1: the image (1.7.2), the user-specified parameters of sections
// 3, 4 and 5 and the checks of their ranges.
#ifndef CCSDS122X1B1_FUZZ_REFMODEL_PARAMS_HPP
#define CCSDS122X1B1_FUZZ_REFMODEL_PARAMS_HPP

#include "arith.hpp"
#include "reading_switches.hpp"

#include <string>
#include <vector>

namespace testing122x1::reference {

/// A three-dimensional image A of integer samples A(x,y,z) (1.7.2.3.1.1).
struct Cube {
    Size nx = 0; ///< NX, the number of samples along x
    Size ny = 0; ///< NY
    Size nz = 0; ///< NZ for I and I up-arrow, NTZ for T and T down-arrow
    Seq v;       ///< the samples, band after band, line after line

    Cube() = default;

    /// @param[in] nx_ NX.
    /// @param[in] ny_ NY.
    /// @param[in] nz_ the number of bands.
    Cube(Size nx_, Size ny_, Size nz_) : nx(nx_), ny(ny_), nz(nz_), v(nx_ * ny_ * nz_, 0) {}

    /// @param[in] x column.
    /// @param[in] y line.
    /// @param[in] z band.
    /// @return the sample.
    Int &at(Size x, Size y, Size z) {
        if (x >= nx || y >= ny || z >= nz) {
            fail("Cube::at: index out of range");
        }
        return v[(z * ny + y) * nx + x];
    }

    /// @param[in] x column.
    /// @param[in] y line.
    /// @param[in] z band.
    /// @return the sample.
    Int at(Size x, Size y, Size z) const {
        if (x >= nx || y >= ny || z >= nz) {
            fail("Cube::at: index out of range");
        }
        return v[(z * ny + y) * nx + x];
    }

    /// @param[in] other another cube.
    /// @return whether both have the same sizes and samples.
    bool operator==(const Cube &other) const {
        return nx == other.nx && ny == other.ny && nz == other.nz && v == other.v;
    }
};

/// The four spectral transforms of section 4, in the order of the Spectral Transform field.
enum class Transform { Identity = 0, Iwt = 1, Pot = 2, Aat = 3 };

/// The two ways of choosing the flip inputs (4.5.7).
enum class FlipMode { Bypass, Stable };

/// Which collections carry the optional Setup Metadata part (no clause says which
/// collections must carry it, so the model takes it as a parameter; 5.4.1.3 leaves the choice to
/// the user).
enum class SetupPolicy { Never, FirstOnly, Always };

/// One affine operation of 4.6.3.2: the matrix Q (NTZ rows of NZ values, raster order) and the
/// vector V (NZ values).
struct AffineOp {
    Seq q; ///< q(0,0), q(0,1), ..., q(NTZ-1,NZ-1)
    Seq v; ///< v(0), ..., v(NZ-1)
};

/// Every user-specified parameter of the model.
struct Params {
    // The image (1.7.2).
    Size nx = 17;           ///< NX
    Size ny = 17;           ///< NY
    Size nz = 1;            ///< NZ
    int bit_depth = 8;      ///< n, 1 to 16
    bool is_signed = false; ///< the sample type of the input image
    // Section 3.
    int upshift = 0;   ///< U, 0 to 15
    int downshift = 0; ///< D, 0 to 15, with U - D <= 5
    // Section 4.
    Transform transform = Transform::Identity; ///< the spectral transform
    int omega = 9;                             ///< the arithmetic precision of the POT, 9 to 16
    FlipMode flip_mode = FlipMode::Bypass;     ///< the flip mode of the POT
    int region_height = 1;                     ///< F, for the POT and the AAT: 1, 2, 4, 8, 16 or 32
    int psi = 0;                               ///< the scaling factor of the AAT, 0 to 32
    Size ntz = 1;                              ///< the number of bands of T for the AAT, 1 to NZ
    std::vector<AffineOp> affine;              ///< the AAT: one affine operation per region
    // Section 5.
    Int s_prime = 16;                        ///< S', blocks per segment, 16 to 2^20
    Int r_segments = 3;                      ///< R, segments per band in a collection, 1 to 2^16
    int word_bytes = 1;                      ///< W, 1 to 8
    int user_data = 0;                       ///< the User-Defined Data field, 0 to 255
    SetupPolicy setup = SetupPolicy::Always; ///< which headers carry the Setup Metadata
};

/// @param[in] p the parameters.
/// @return the number of bands of the transformed image: NTZ (equations 15, 17, 30 and 4.6.2).
inline Size transformed_bands(const Params &p) {
    return p.transform == Transform::Aat ? p.ntz : p.nz;
}

/// @param[in] p the parameters.
/// @return the number of regions ceil(NY / F) of the POT and the AAT (4.5.6.2, 4.6.4.2).
inline Size region_count(const Params &p) { return ceil_div_size(p.ny, to_size(p.region_height)); }

/// @param[in] p the parameters.
/// @return ceil(NX / 8), the number of blocks of a line of blocks of the 2D encoder.
inline Size blocks_across(const Params &p) { return ceil_div_size(p.nx, 8); }

/// Checks every range and constraint of the standard on the parameters (1.7.2.3.1.3, 1.7.2.3.2.2,
/// 3.2.1, 4.5.4.2.2, 4.6.2, 4.6.3.2, 4.6.4.2, 5.2.2.3, 5.4.2). A model never runs outside them.
///
/// @param[in] p the parameters.
/// @param[in] switches the reading switches (only the treatment of K above 65535 is used).
/// @return the empty string when all hold, else the first violation.
inline std::string check_params(const Params &p,
                                const ReadingSwitches &switches = ReadingSwitches{}) {
    if (p.nx < 17 || p.ny < 17 || p.nz < 1) {
        return "1.7.2.3.1.3: NX and NY at least 17, NZ at least 1";
    }
    if (p.nx > 65536 || p.nz > 65536) {
        return "1.7.2.3.1.3: NX and NZ at most 2^16";
    }
    if (p.bit_depth < 1 || p.bit_depth > 16) {
        return "1.7.2.3.2.2: bit depth 1 to 16";
    }
    if (p.upshift < 0 || p.upshift > 15 || p.downshift < 0 || p.downshift > 15 ||
        p.upshift - p.downshift > 5) {
        return "3.2.1: U and D in 0 to 15 with U - D <= 5";
    }
    const bool pot_or_aat = p.transform == Transform::Pot || p.transform == Transform::Aat;
    const int f = p.region_height;
    if (pot_or_aat && f != 1 && f != 2 && f != 4 && f != 8 && f != 16 && f != 32) {
        return "4.5.6.2, 4.6.4.2: F in 1, 2, 4, 8, 16, 32";
    }
    if (p.transform == Transform::Pot && (p.omega < 9 || p.omega > 16)) {
        return "4.5.4.2.2: omega 9 to 16";
    }
    if (p.s_prime < 16 || p.s_prime > (1 << 20)) {
        return "5.2.2.3 a: S' in 16 to 2^20";
    }
    if (p.r_segments < 1 || p.r_segments > 65536) {
        return "5.2.2.3 b: R in 1 to 2^16";
    }
    if (p.word_bytes < 1 || p.word_bytes > 8) {
        return "5.2.2.3 c: W in 1 to 8";
    }
    if ((p.s_prime * p.r_segments) % static_cast<Int>(blocks_across(p)) != 0) {
        return "5.2.2.3 d (equation 92): (S' R) mod ceil(NX / 8) = 0";
    }
    const Int lines_per_collection =
        8 * p.s_prime * p.r_segments / static_cast<Int>(blocks_across(p));
    if (pot_or_aat && (f == 16 || f == 32) && lines_per_collection % f != 0) {
        return "5.2.2.3 e (equation 93): 8 R S' / ceil(NX / 8) mod F = 0 for F = 16, 32";
    }
    if (pot_or_aat && f < 16 && lines_per_collection % f != 0) {
        return "5.4.4.2.2: K must be an integer (lines per collection divisible by F)";
    }
    if (pot_or_aat && switches.region_count == RegionCount::Refuse &&
        lines_per_collection / f > 65535) {
        return "5.4.4.2.2: K does not fit the 16 bits of the field Number of Regions";
    }
    if (p.user_data < 0 || p.user_data > 255) {
        return "table 5-1: User-Defined Data is 8 bits";
    }
    if (p.transform == Transform::Aat) {
        if (p.ntz < 1 || p.ntz > p.nz) {
            return "4.6.2: 1 <= NTZ <= NZ";
        }
        if (p.psi < 0 || p.psi > 32) {
            return "4.6.3.2.1: psi 0 to 32";
        }
        if (p.affine.size() != region_count(p)) {
            return "4.6.4.3: one affine operation per region";
        }
        for (const AffineOp &op : p.affine) {
            if (op.q.size() != p.ntz * p.nz || op.v.size() != p.nz) {
                return "4.6.3.2.2: Q is NTZ x NZ and V has NZ values";
            }
            for (const Int value : op.q) {
                if (value < -2147483648LL || value > 2147483647LL) {
                    return "4.6.3.2.3: elements of Q in -2^31 to 2^31 - 1";
                }
            }
            for (const Int value : op.v) {
                if (value < -2147483648LL || value > 2147483647LL) {
                    return "4.6.3.2.3: elements of V in -2^31 to 2^31 - 1";
                }
            }
        }
    }
    return "";
}

/// @param[in] p the parameters.
/// @param[in] image an input image I.
/// @return the empty string when the image has the sizes of p and every sample fits the bit depth
/// and sign (equations 9 and 10), else the reason.
inline std::string check_image(const Params &p, const Cube &image) {
    if (image.nx != p.nx || image.ny != p.ny || image.nz != p.nz ||
        image.v.size() != p.nx * p.ny * p.nz) {
        return "the image does not have the sizes of the parameters";
    }
    const Int low = p.is_signed ? -to_int(pow2(p.bit_depth - 1)) : 0;
    const Int high =
        p.is_signed ? to_int(pow2(p.bit_depth - 1)) - 1 : to_int(pow2(p.bit_depth)) - 1;
    for (const Int s : image.v) {
        if (s < low || s > high) {
            return "equations 9 and 10: a sample is outside the range of the bit depth";
        }
    }
    return "";
}

} // namespace testing122x1::reference

#endif // CCSDS122X1B1_FUZZ_REFMODEL_PARAMS_HPP
