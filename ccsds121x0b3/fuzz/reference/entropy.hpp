// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Independent reference model of CCSDS 121.0-B-3: the Adaptive Entropy Coder of
// section 3 and the Coded Data Set formats of 5.2, one block (or one run of zero blocks) at a
// time. The length of each option is given by a formula and the winning option is then written
// out bit by bit; the two must agree (checked on every block). Test code.
#ifndef CCSDS121X0B3_FUZZ_REFERENCE_ENTROPY_HPP
#define CCSDS121X0B3_FUZZ_REFERENCE_ENTROPY_HPP

#include "bits.hpp"
#include "params.hpp"
#include "preprocessor.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ref121 {

/// One coded data set (CDS, 5.2): which option, and its bits.
struct Cds {
    std::string option;      ///< "ZB", "SE", "FS", "K1" to "K29" or "NC"
    std::string text;        ///< the fields of the CDS, separated by '.': ID, reference, body, split bits
    std::string bits;        ///< the bits of the CDS
    std::size_t first_block; ///< index of its first block
    std::size_t blocks;      ///< number of blocks it encodes (more than one only for Zero-Block)
};

/// @param[in] a a block.
/// @return the index of its first value that the entropy coder codes: the reference sample, when
///         there is one, is passed uncoded (2.2, 4.2.6), so the coder sees J-1 values.
inline std::size_t first_coded(const PreBlock &a) { return a.has_reference ? 1U : 0U; }

/// 3.5.1: a block is All-Zeros when its preprocessed samples are all zero; for a block that has a
/// reference sample, when the J-1 samples that follow the reference are all zero (the reference
/// itself may be anything).
///
/// @param[in] block a block.
/// @return whether it is an All-Zeros block.
inline bool is_all_zeros(const PreBlock &block) {
    for (std::size_t i = first_coded(block); i < block.delta.size(); ++i) {
        if (block.delta[i] != 0U) {
            return false;
        }
    }
    return true;
}

/// 3.4.1: the second-extension symbol of a pair.
///
/// @param[in] a delta_(2j-1).
/// @param[in] b delta_(2j).
///         pair as B-3 3.4.1 gives it (G-4 3.2.3.2 prints it differently).
inline U128 gamma_of(std::uint64_t a, std::uint64_t b) {
    const U128 s = static_cast<U128>(a) + static_cast<U128>(b);
    return s * (s + 1U) / 2U + static_cast<U128>(b);
}

/// 3.4.1: "When the first sample in the J-sample block is a reference sample, then the gamma_j
/// values are calculated using delta_1 = 0"; PreBlock keeps delta[0] = 0 in that case.
///
/// @param[in] block a block.
/// @return its J/2 second-extension symbols.
inline std::vector<U128> second_extension_symbols(const PreBlock &block) {
    std::vector<U128> gamma;
    for (std::size_t i = 0; i + 1U < block.delta.size(); i += 2U) {
        gamma.push_back(gamma_of(block.delta[i], block.delta[i + 1U]));
    }
    return gamma;
}

/// Length of the CDS of the kth split-sample option (3.3, 5.2.3), by formula.
///
/// @param[in] p valid parameters.
/// @param[in] block a block that is not All-Zeros.
/// @param[in] k the option, 0 (FS) to 29.
/// @param[in] id_length bits of the ID of the option.
/// @return ID, reference, FS codewords of the (n-k) MSBs, and k split bits per coded sample.
inline U128 split_length(const Params &p, const PreBlock &block, unsigned k, std::size_t id_length) {
    U128 total = id_length + (block.has_reference ? p.n : 0U);
    for (std::size_t i = first_coded(block); i < block.delta.size(); ++i) {
        // Footnote 1 of 3.3.1: the FS codeword of floor(delta / 2^k): that many zeros and a one.
        total += (block.delta[i] >> k) + 1U + k;
    }
    return total;
}

/// Length of the second-extension CDS (3.4, 5.2.6), by formula.
///
/// @param[in] p valid parameters.
/// @param[in] block a block that is not All-Zeros.
/// @param[in] id_length bits of the ID of the option.
/// @return ID, reference, and one FS codeword (gamma zeros and a one) per pair.
inline U128 second_extension_length(const Params &p, const PreBlock &block, std::size_t id_length) {
    U128 total = id_length + (block.has_reference ? p.n : 0U);
    for (const U128 g : second_extension_symbols(block)) {
        // cppcheck-suppress useStlAlgorithm ; the loop is the literal sum of 3.4.2 and 5.2.6
        total += g + 1U;
    }
    return total;
}

/// Length of the no-compression CDS (3.6, 5.2.4).
///
/// @param[in] p valid parameters.
/// @param[in] block a block.
/// @param[in] id_length bits of the ID of the option.
/// @return ID, reference, and n bits for each of the J or J-1 samples.
inline U128 no_compression_length(const Params &p, const PreBlock &block, std::size_t id_length) {
    return id_length + (block.has_reference ? p.n : 0U) +
           static_cast<U128>(block.delta.size() - first_coded(block)) * p.n;
}

/// Option selection of 3.7.3 and 3.7.4 for a block that is not All-Zeros.
///
/// 3.7.4 is a recommendation ("should"), and ties only change which of several
/// equally long CDSes is written, all of them decodable. The model follows the three rules in
/// order: no-compression, then second extension, then the smallest k.
///
/// @param[in] p valid parameters.
/// @param[in] block a block that is not All-Zeros.
/// @return the option as a row of table 5-1: kRowSecondExt, kRowFirstK + k or kRowNoCompression.
inline std::size_t select_option(const Params &p, const PreBlock &block) {
    // Every option that table 5-1 offers for this resolution and set, with its length.
    std::vector<std::size_t> rows;
    std::vector<U128> lengths;
    for (std::size_t row = kRowSecondExt; row <= kRowNoCompression; ++row) {
        const std::string id = id_bits(p, row);
        if (id.empty()) {
            continue;
        }
        rows.push_back(row);
        if (row == kRowSecondExt) {
            lengths.push_back(second_extension_length(p, block, id.size()));
        } else if (row == kRowNoCompression) {
            lengths.push_back(no_compression_length(p, block, id.size()));
        } else {
            // Table 5-1 lists k up to 5, 13 or 29 by resolution band, even where
            // k >= n (so that the split part is as wide as, or wider than, the sample). The model
            // offers every k of the table. A k >= n option is never shorter than no-compression,
            // so it is only ever written where no-compression is not offered, and that never
            // happens: every column of the table has a no-compression row.
            lengths.push_back(split_length(p, block, static_cast<unsigned>(row - kRowFirstK), id.size()));
        }
    }
    U128 shortest = lengths.front();
    for (const U128 length : lengths) {
        // cppcheck-suppress useStlAlgorithm ; the literal minimum of 3.7.1
        shortest = length < shortest ? length : shortest;
    }
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (rows[i] == kRowNoCompression && lengths[i] == shortest) { // 3.7.4 a)
            return kRowNoCompression;
        }
    }
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (rows[i] == kRowSecondExt && lengths[i] == shortest) { // 3.7.4 b)
            return kRowSecondExt;
        }
    }
    for (std::size_t i = 0; i < rows.size(); ++i) { // 3.7.4 c): the smallest k, FS being k = 0
        if (lengths[i] == shortest && rows[i] >= kRowFirstK && rows[i] < kRowNoCompression) {
            return rows[i];
        }
    }
    model_check(false, "no option selected");
    return 0;
}

/// @param[in] fields the fields of a CDS in order, empty ones skipped.
/// @return the fields joined by '.'.
inline std::string join_fields(const std::vector<std::string> &fields) {
    std::string out;
    for (const std::string &field : fields) {
        if (!field.empty()) {
            out += out.empty() ? "" : ".";
            out += field;
        }
    }
    return out;
}

/// @param[in] text the fields joined by '.'.
/// @return the same without the dots.
inline std::string without_dots(const std::string &text) {
    std::string out;
    for (const char c : text) {
        if (c != '.') {
            out += c;
        }
    }
    return out;
}

/// Writes the CDS of one block with a single-block option (5.2.3, 5.2.4, 5.2.6).
///
/// @param[in] p valid parameters.
/// @param[in] block a block that is not All-Zeros.
/// @param[in] row the option, as a row of table 5-1 other than the Zero-Block one.
/// @return the CDS, without its position fields.
inline Cds write_single_block(const Params &p, const PreBlock &block, std::size_t row) {
    Cds cds{};
    const std::string id = id_bits(p, row);
    const std::string ref = block.has_reference ? reference_bits(p, block.reference) : "";
    std::string body;
    std::string split;
    std::uint64_t length_check = 0;
    if (row == kRowNoCompression) {
        cds.option = "NC";
        for (std::size_t i = first_coded(block); i < block.delta.size(); ++i) {
            body += bits_of(block.delta[i], p.n); // figure 5-2: the preprocessed samples as they are
        }
        length_check = static_cast<std::uint64_t>(no_compression_length(p, block, id.size()));
    } else if (row == kRowSecondExt) {
        cds.option = "SE";
        for (const U128 g : second_extension_symbols(block)) {
            model_check(g < (U128{1} << 24U), "second-extension codeword too long to write");
            body += fs_codeword(static_cast<std::uint64_t>(g)); // 3.4.2, figure 5-4
        }
        length_check = static_cast<std::uint64_t>(second_extension_length(p, block, id.size()));
    } else {
        const unsigned k = static_cast<unsigned>(row - kRowFirstK);
        cds.option = k == 0U ? "FS" : "K" + std::to_string(k);
        for (std::size_t i = first_coded(block); i < block.delta.size(); ++i) {
            body += fs_codeword(block.delta[i] >> k); // all the FS codewords first (3.3.3)
        }
        for (std::size_t i = first_coded(block); i < block.delta.size(); ++i) {
            split += bits_of(block.delta[i], k); // then the k LSBs of every sample (3.3.3)
        }
        length_check = static_cast<std::uint64_t>(split_length(p, block, k, id.size()));
    }
    cds.text = join_fields({id, ref, body, split});
    cds.bits = without_dots(cds.text);
    model_check(cds.bits.size() == length_check, "written length differs from the length formula");
    cds.blocks = 1;
    return cds;
}

/// Table 3-2 and 5.2.5: the FS codeword of a run of All-Zeros blocks.
///
/// @param[in] count the number of blocks, 1 to 63; ignored for ROS.
/// @param[in] ros whether the codeword is the Remainder-Of-Segment one.
/// @return the codeword: 1, 2, 3, 4 blocks have 0 to 3 zeros, ROS has 4 zeros, and 5 to 63
///         blocks have as many zeros as blocks.
inline std::string zero_block_codeword(unsigned count, bool ros) {
    if (ros) {
        return "00001";
    }
    model_check(count >= 1U && count <= 63U, "zero-block count outside 1..63");
    return count <= 4U ? fs_codeword(count - 1U) : fs_codeword(count);
}

/// Writes the CDS of a run of All-Zeros blocks (3.5, 5.2.5).
///
/// @param[in] p valid parameters.
/// @param[in] first the first block of the run; if it has a reference sample, the CDS carries it
///            (3.7.2, 5.2.5).
/// @param[in] count the number of blocks of the run, 1 to 63; ignored for ROS.
/// @param[in] ros whether the run is the remainder of its segment (five or more blocks).
/// @return the CDS, without its position fields.
inline Cds write_zero_block(const Params &p, const PreBlock &first, unsigned count, bool ros) {
    Cds cds{};
    cds.option = "ZB";
    const std::string ref = first.has_reference ? reference_bits(p, first.reference) : "";
    cds.text = join_fields({id_bits(p, kRowZeroBlock), ref, zero_block_codeword(count, ros)});
    cds.bits = without_dots(cds.text);
    return cds;
}

} // namespace ref121

#endif // CCSDS121X0B3_FUZZ_REFERENCE_ENTROPY_HPP
