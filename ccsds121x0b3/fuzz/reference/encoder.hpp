// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Independent reference model of CCSDS 121.0-B-3: the encoder. encode() turns
// the samples of one data set (the body of a file, or one packet: the first block carries the
// first reference sample, 5.2.2) into the concatenation of its Coded Data Sets. Test code.
#ifndef CCSDS121X0B3_FUZZ_REFERENCE_ENCODER_HPP
#define CCSDS121X0B3_FUZZ_REFERENCE_ENCODER_HPP

#include "entropy.hpp"
#include "params.hpp"
#include "preprocessor.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ref121 {

/// The result of encode().
struct Encoded {
    std::string error;      ///< empty when the encoding succeeded
    std::string bits;       ///< the CDSes one after the other, without fill bits
    std::vector<Cds> cds;   ///< the same, one entry per CDS
};

/// Segments of 3.5.2: the r blocks of a reference sample interval (fewer at the end of the input)
/// are partitioned into segments of 64 blocks, except possibly the last one, which may be smaller.
///
/// 3.5.3 says the ROS codeword "shall be used" for five or more All-Zeros blocks
/// that end a segment, "every segment, including the last segment of each reference sample
/// interval or ... of the input sequence", but the NOTE after table 3-2 says that an
/// implementation not using ROS for segments smaller than 64 blocks "would still produce an
/// encoded bit stream that can be decoded". The model uses ROS in every segment (the "shall").
inline constexpr std::size_t kSegmentBlocks = 64;

/// Encodes the blocks of one segment (3.5.3 and 3.7).
///
/// @param[in] p valid parameters.
/// @param[in] blocks all the blocks of the data set.
/// @param[in] first index of the first block of the segment.
/// @param[in] length number of blocks of the segment, 1 to 64.
/// @param[in,out] out the encoding, to which the CDSes of the segment are appended.
inline void encode_segment(const Params &p, const std::vector<PreBlock> &blocks, std::size_t first,
                           std::size_t length, Encoded &out) {
    std::size_t at = 0;
    while (at < length) {
        const PreBlock &block = blocks[first + at];
        Cds cds{};
        if (is_all_zeros(block)) {
            // 3.7.2: always the Zero-Block option, also when the block has a reference sample.
            // 3.5.3: each sequence of consecutive All-Zeros blocks within the segment is encoded
            // by one FS codeword.
            std::size_t end = at;
            while (end < length && is_all_zeros(blocks[first + end])) {
                ++end;
            }
            const std::size_t run = end - at;
            const bool ros = end == length && run >= 5U; // "remainder of a segment ... five or more"
            cds = write_zero_block(p, block, static_cast<unsigned>(run), ros);
            cds.blocks = run;
        } else {
            cds = write_single_block(p, block, select_option(p, block)); // 3.7.3
        }
        cds.first_block = first + at;
        out.bits += cds.bits;
        at += cds.blocks;
        out.cds.push_back(std::move(cds));
    }
}

/// Encodes a data set.
///
/// 4.2.6 and 5.2.2 count the reference sample interval r in blocks, but G-4 5.4
/// says the reference "will re-appear after r CDSes"; a Zero-Block CDS covers several blocks, so
/// the two differ. The model counts blocks (B-3 text, and B-2 counted "CDSes" in 4.3).
/// The model encodes one data set (a file body, or one packet): the first block
/// has the reference (5.2.2, 5.3.2.1 b). The text does not say how l CDSes per packet (5.3.2.2 a)
/// interact with Zero-Block CDSes that span several blocks, or whether the segments restart in
/// each packet; packets are not modeled.
///
/// @param[in] p the parameters.
/// @param[in] samples the samples: a multiple of J of them (use pad_samples() otherwise), at
///            least one block, each within the range of the sample sense.
/// @return the coded data sets, or an error text.
inline Encoded encode(const Params &p, const std::vector<std::int64_t> &samples) {
    Encoded out;
    out.error = check_params(p);
    if (!out.error.empty()) {
        return out;
    }
    if (samples.empty() || samples.size() % p.j != 0U) {
        out.error = "the number of samples is not a positive multiple of J";
        return out;
    }
    for (const std::int64_t x : samples) {
        // cppcheck-suppress useStlAlgorithm ; one plain check of the range of 3.1.6
        if (x < sample_min(p) || x > sample_max(p)) {
            out.error = "a sample is outside the range of n bits";
            return out;
        }
    }
    const std::vector<PreBlock> blocks = preprocess(p, samples);
    for (std::size_t interval = 0; interval < blocks.size(); interval += p.r) {
        const std::size_t in_interval = std::min<std::size_t>(p.r, blocks.size() - interval);
        for (std::size_t seg = 0; seg < in_interval; seg += kSegmentBlocks) {
            encode_segment(p, blocks, interval + seg,
                           std::min<std::size_t>(kSegmentBlocks, in_interval - seg), out);
        }
    }
    return out;
}

} // namespace ref121

#endif // CCSDS121X0B3_FUZZ_REFERENCE_ENCODER_HPP
