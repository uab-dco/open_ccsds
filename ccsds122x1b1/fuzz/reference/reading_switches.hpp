// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Reference model of CCSDS 122.1-B-1: the named switches for the places where the text of the
// standard allows more than one interpretation. The defaults are the most defensible one. A
// comparison with the core can switch them one at a time to find which interpretation explains a
// difference.
#ifndef CCSDS122X1B1_FUZZ_REFMODEL_READING_SWITCHES_HPP
#define CCSDS122X1B1_FUZZ_REFMODEL_READING_SWITCHES_HPP

namespace testing122x1::reference {

/// How the value of the Scaling Factor field is written when Psi is 32.
enum class PsiHeader {
    Refuse,      ///< the header cannot be written: the field has 5 bits and holds at most 31
    WriteModulo, ///< the value is written modulo 2^5, as the other fields are "encoded mod 2^n"
};

/// Where the rounding [.] of equation 86 is applied.
enum class AatRounding {
    PerTerm,  ///< each term q/2^Psi * (x + v) is rounded, then the terms are added (as drawn)
    AfterSum, ///< the sum is rounded once (the note says the operation approximates a product)
};

/// The bit depth written in the two bit depth fields of table 5-7.
enum class AatDepth {
    Minimal, ///< the fewest bits that hold every element of the vector (or of the matrix)
    Full32,  ///< 32 bits (written as 0, modulo 2^5), which holds every allowed element
};

/// What happens when K, the number of regions of a collection, does not fit the 16 bits of the
/// field Number of Regions.
enum class RegionCount {
    Refuse, ///< the parameters are refused: the field cannot say K, so no decoder could read it
    WriteModulo, ///< K is written modulo 2^16, as the tables of 5.4.4 say for other fields
};

struct ReadingSwitches {
    PsiHeader psi_header = PsiHeader::Refuse;        ///< 4.6.3.2.1 against table 5-6
    AatRounding aat_rounding = AatRounding::PerTerm; ///< 4.6.3.3, equation 86
    AatDepth aat_depth = AatDepth::Minimal;          ///< table 5-7
    RegionCount region_count = RegionCount::Refuse;  ///< tables 5-3 and 5-6
};

} // namespace testing122x1::reference

#endif // CCSDS122X1B1_FUZZ_REFMODEL_READING_SWITCHES_HPP
