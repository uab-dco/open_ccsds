// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// Reference model of CCSDS 122.0-B-2: the named switches for the places where the text of the
// standard allows more than one interpretation. The defaults are the most defensible one. A
// comparison with the core can switch them one at a time to find which interpretation explains a
// difference.
#ifndef CCSDS122X0B2_FUZZ_REFMODEL_READING_SWITCHES_HPP
#define CCSDS122X0B2_FUZZ_REFMODEL_READING_SWITCHES_HPP

namespace testing122::reference {

/// How a real coefficient exactly half way between two integers is rounded.
enum class TieRule { AwayFromZero, ToEven, TowardPositive };

struct ReadingSwitches {
    /// 3.1: the Float DWT output "is rounded to the nearest integer"; ties unspecified.
    TieRule float_ties = TieRule::AwayFromZero;
    /// 4.3.2.5, 4.3.2.7: a segment of one block has a first gaggle with no difference
    /// values; true writes its code option identifier and the reference sample anyway.
    bool gaggle_without_differences = true;
    /// 4.5.1: "when b >= the AC bit depth of the block there is nothing to code for the
    /// block": true skips every AC word of the block, tranB included, at those planes (stage 0
    /// bits, being DC bits, are still coded).
    bool skip_exhausted_blocks = true;
    /// 4.5.3.1.8 c: in stage 3, true writes all tranHi words first and then all the
    /// typesb[Hij] words (the order of the list); false writes tranHi and the types words of one
    /// family together, family by family.
    bool all_tran_h_first = true;
    /// 4.2.3.2.3 NOTE: with BitPlaneStop above BitDepthAC - 1, true ends the segment
    /// after the DC information (the NOTE), false after the AC bit depths (the order of figure
    /// 4-2).
    bool stop_before_ac_depths_when_no_plane = true;
    /// 4.5.3.3: the codeword of the "uncoded" option is the symbol as a binary integer,
    /// as the tables 4-15 to 4-17 show (not the raw word); false would write the raw word. Used to
    /// run a comparison with the other interpretation.
    bool uncoded_writes_symbol = true;
};

} // namespace testing122::reference

#endif // CCSDS122X0B2_FUZZ_REFMODEL_READING_SWITCHES_HPP
