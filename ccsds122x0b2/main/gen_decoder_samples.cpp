// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the segment decoder: the hand-made cases of fuzz_decode, fuzz_truncate and
// fuzz_roundtrip, built with their input formats. The expected outputs of the hand-worked decodings
// are worked out from 4.1 to 4.5 and the bit stream of gen_segment_samples.cpp (the segment of one
// block with p0 = 5); the expected outputs of the other cases are the properties themselves
// ("exact", "all prefixes consistent"). Nothing is computed by the code under test; the streams
// that serve as inputs of the other cases are made by the encoder, which is checked against the
// independent reference model by fuzz_segment.
//
// Usage: ccsds122x0b2_gen_decoder_samples <sample dir> <inventory file>
// for the repository: ccsds122x0b2/sample ccsds122x0b2/doc/vectors-decoder.md
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_decode.hpp"
#include "../fuzz/format_roundtrip.hpp"
#include "../fuzz/format_segment.hpp"
#include "../fuzz/output_segment.hpp"
#include "gen_expected.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace {

const std::string kDecode = "fuzz_decode";
const std::string kTruncate = "fuzz_truncate";
const std::string kRoundtrip = "fuzz_roundtrip";

/// The stream of one block with p0 = 5, BitDepthAC 3, no optional part, no weights, the last
/// segment of its image (gen_segment_samples.cpp): header c0 02 30 00, data 7d 08 a0.
const std::vector<std::uint8_t> kBlockStream = {0xc0, 0x02, 0x30, 0x00, 0x7d, 0x08, 0xa0};

inputfmt::decode::Input hand_input(std::vector<std::uint8_t> stream) {
    inputfmt::decode::Input in;
    in.blocks = 1;
    in.custom_weights = true; // all exponents 0: no weighting
    in.limit_units = 64;      // no limit
    in.stream = std::move(stream);
    return in;
}

/// The decoder input that matches the encoder input of fuzz_segment: the same values for the parts
/// that the header omits, then the bytes that the encoder wrote.
inputfmt::decode::Input decode_input_of(const inputfmt::segment::Input &in) {
    const auto blocks = static_cast<std::uint32_t>(in.raw.size());
    std::vector<std::int32_t> storage(ccsds122::segment_buffer_size(blocks));
    const ccsds122::SegmentBuffer segment({storage.data(), storage.size()}, blocks);
    for (std::uint32_t m = 0; m < blocks; ++m) {
        for (unsigned i = 0; i < 64; ++i) {
            segment.coefficient(m, i) = inputfmt::segment::coefficient(in, m, i);
        }
    }
    std::vector<ccsds122::BlockHistory> history(blocks);
    testing122::SimpleBitSink sink;
    ccsds122::SegmentResult result;
    const ccsds122::Status status = ccsds122::encode_segment(
        testing122::segment_params(in), segment, {history.data(), history.size()}, sink, result);
    if (status != ccsds122::Status::Ok) {
        std::abort();
    }
    inputfmt::decode::Input out;
    out.blocks = blocks;
    out.word_bytes = in.word_bytes;
    out.dc_stop = in.dc_stop;
    out.use_fill = in.use_fill;
    out.opt_dc = in.opt_dc;
    out.opt_ac = in.opt_ac;
    out.integer_dwt = in.integer_dwt;
    out.custom_weights = in.weight_mode != 0;
    out.bit_plane_stop = in.bit_plane_stop;
    out.stage_stop = in.stage_stop;
    if (in.limit_units % 64U == 0U && !in.use_fill) {
        out.limit_units = 64;
    } else {
        // word * (ceil(10 / word) + units mod 300) bytes, as in the encoder input
        out.limit_units = (10U + in.word_bytes - 1U) / in.word_bytes - 1U + in.limit_units % 300U;
    }
    out.custom = in.custom;
    out.stream = sink.bytes();
    return out;
}

/// @param[in] blocks the number of blocks of the last segment of an image.
/// @param[in] dc the DC coefficients: 0 to 2 pseudo-random values of 12 bits, or zero.
/// @return a segment of coefficients 0 and +-1 in the AC positions, so that BitDepthAC is 1, no
/// weights; the DC coefficients are 0 (N = 1) or large (additional bit planes of the DC data).
inputfmt::segment::Input tiny_segment(unsigned blocks, bool large_dc) {
    inputfmt::segment::Input in;
    in.write_part2 = in.write_part3 = in.write_part4 = true;
    in.end_image = true;
    in.weight_mode = 1;
    in.limit_units = 64;
    in.raw.assign(blocks, std::array<std::int16_t, 64>{});
    for (std::size_t m = 0; m < in.raw.size(); ++m) {
        for (unsigned i = 1; i < 64; ++i) {
            const unsigned h = (static_cast<unsigned>(m) * 31U + i * 17U) % 7U;
            in.raw[m][i] = static_cast<std::int16_t>(h == 0 ? 1 : (h == 1 ? -1 : 0));
        }
        in.raw[m][0] =
            large_dc ? static_cast<std::int16_t>(static_cast<int>((m * 977U + 123U) % 4000U) - 2000)
                     : std::int16_t{0};
    }
    return in;
}

inputfmt::segment::Input dense_segment(unsigned blocks, bool end_image) {
    inputfmt::segment::Input in;
    in.write_part2 = in.write_part3 = in.write_part4 = true;
    in.end_image = end_image;
    in.weight_mode = 0;
    in.spread = 6;
    in.limit_units = 64;
    in.raw.assign(blocks, std::array<std::int16_t, 64>{});
    for (std::size_t m = 0; m < in.raw.size(); ++m) {
        for (unsigned i = 0; i < 64; ++i) {
            in.raw[m][i] = static_cast<std::int16_t>(
                static_cast<int>(((m * 61U + i) * 7919U + 13U) % 6000U) - 3000);
        }
    }
    return in;
}

void add_refusal_cases(gen122::Cases &cases) {
    // Streams that no compressor writes, refused (the headers are worked out as in 4.2.2):
    // BitDepthDC 13 and BitDepthAC 0 give q' = 3 (table 4-8), N = 10, and the code option of the
    // one value of the sequence has an identifier of four bits that table 4-9 does not give to any
    // option: 1001.
    const inputfmt::decode::Input id10 = hand_input({0xc0, 0x1a, 0x00, 0x00, 0x90});
    cases.add_worked(kDecode, "refused", "N = 10: the identifier 1001 is not a code option",
                     inputfmt::decode::serialize(id10), "refused: invalid data\n");
    // BitDepthDC 3, two blocks, N = 3: identifier 00 (k = 0), reference sample 000, then a first
    // part of nine zeros, which no value of three bits has (at most 7 zeros).
    inputfmt::decode::Input zeros = hand_input({0xc0, 0x06, 0x00, 0x00, 0x00, 0x00});
    zeros.blocks = 2;
    cases.add_worked(kDecode, "refused", "a first part with more zeros than a value of 3 bits has",
                     inputfmt::decode::serialize(zeros), "refused: invalid data\n");
    // BitDepthDC 6 and BitDepthAC 0 give q' = 1 (table 4-8), N = 5. Two blocks: identifier 110
    // (k = 6, which table 4-9 gives to N = 5), the reference sample 00000, the first part 1 and the
    // second part 100000 (32), so that the value is 32, above 2^5 - 1 = 31, which a value of five
    // bits cannot be.
    inputfmt::decode::Input wide = hand_input({0xc0, 0x0c, 0x00, 0x00, 0xc0, 0xc0});
    wide.blocks = 2;
    cases.add_worked(kDecode, "refused", "a second part that makes a value of 5 bits exceed 31",
                     inputfmt::decode::serialize(wide), "refused: invalid data\n");
    // The stream of one block with p0 = 5 with the identifier of the three-bit words 10 (table
    // 4-18 gives three-bit words only the options 0, 1 and 3) in place of 11: after the DC bit 0
    // and the AC bit depth (1 11) comes 10.
    cases.add_worked(kDecode, "refused", "the identifier 10 of a code option of three-bit words",
                     inputfmt::decode::serialize(hand_input({0xc0, 0x02, 0x30, 0x00, 0x78, 0x00})),
                     "refused: invalid data\n");
    // Two blocks, BitDepthDC 1 (N = 1: two DC bits, 00) and BitDepthAC 3 (N = 2 for the depths):
    // the gaggle of the AC bit depths has the identifier 0 (k = 0), the reference sample 11 (3) and
    // then the first part of one value with five zeros, which a value of 2 bits does not have (at
    // most 3).
    inputfmt::decode::Input depths = hand_input({0xc0, 0x02, 0x30, 0x00, 0x18, 0x00});
    depths.blocks = 2;
    cases.add_worked(kDecode, "refused", "a first part with too many zeros in the AC bit depths",
                     inputfmt::decode::serialize(depths), "refused: invalid data\n");
    // Two blocks, BitDepthDC 1 (two DC bits, 00) and BitDepthAC 4 (N = 3 for the depths): the
    // gaggle has the identifier 00 (k = 0), the reference sample 101 (depth 5, above 4) and the
    // first part 1 of the difference 0 (the second depth is 5 too), the option that both methods
    // select (4.3.2.11, 4.3.2.13).
    inputfmt::decode::Input deep = hand_input({0xc0, 0x02, 0x40, 0x00, 0x0b});
    deep.blocks = 2;
    cases.add_worked(kDecode, "refused", "AC bit depths of 5 when BitDepthAC is 4",
                     inputfmt::decode::serialize(deep), "refused: invalid data\n");
    // The stream of one block with p0 = 5 up to tranB, then tranB 1 and tranD 111, which is the
    // symbol 7: table 4-13 gives it to no word of tranD (000 has no symbol). DC bit 0, depth 111,
    // identifier 11, typesb[P] 010, sign 0, tranB 1, tranD 111.
    cases.add_worked(
        kDecode, "refused", "the symbol of the impossible value of tranD",
        inputfmt::decode::serialize(hand_input({0xc0, 0x02, 0x30, 0x00, 0x7d, 0x3c})),
        "refused: invalid data\n");
}

void add_known_cases(gen122::Cases &cases) {
    // The header c0 02 30 00 of the stream of one block, with EndImgFlag 0 (80 02 30, no Part 1B)
    // and without Part 3: the decoder is told S = 1, but a segment that is not the last of its
    // image has at least 16 blocks (4.1), so the parameters in force are invalid whatever follows.
    cases.add_worked(kDecode, "refused",
                     "the S that the decoder is told is below 16 and the segment is not the last",
                     inputfmt::decode::serialize(hand_input({0x80, 0x02, 0x30, 0x7d, 0x08, 0xa0})),
                     "refused: invalid data\n");
}

void add_weight_cases(gen122::Cases &cases) {
    // The weights are 2^1 for every subband but LL3, so that every AC coefficient is even and no
    // block has AC depth 1. BitDepthAC 1 (header c0 02 10 00), the DC bit 0 and the depth bit 1:
    // at plane 0, the only plane coded, every AC coefficient is below its BitShift, and the depth
    // of the block is one that no coefficient can have.
    inputfmt::decode::Input odd = hand_input({0xc0, 0x02, 0x10, 0x00, 0x40});
    odd.custom = {1, 1, 1, 1, 1, 1, 1, 1, 1, 0};
    cases.add_worked(kDecode, "refused", "AC depth 1 when every AC weight is 2",
                     inputfmt::decode::serialize(odd), "refused: invalid data\n");
    // The same weights and BitDepthAC 2 (header c0 02 20 00) with p0 = 2. The DC bit 0, the AC bit
    // depth 2 (N = 2, identifier 1, reference sample 10), then plane 1: the identifier 11 of the
    // three-bit words, typesb[P] = 100 (symbol 2, sent as 010), the sign 0 and tranB 0. At plane 0
    // every AC coefficient is below its BitShift and has type -1, so that no word is sent: the
    // data 0 110 11 010 0 0, 11 bits, 43 in all, 6 bytes.
    inputfmt::decode::Input even = hand_input({0xc0, 0x02, 0x20, 0x00, 0x6d, 0x00});
    even.custom = {1, 1, 1, 1, 1, 1, 1, 1, 1, 0};
    cases.add_worked(kDecode, "worked", "weights that leave plane 0 without any AC bit",
                     inputfmt::decode::serialize(even),
                     "decoded S=1 bitdepth_dc=1 bitdepth_ac=2 end=complete end_bit=43 consumed=6\n"
                     "block 0: dc=0 dc_unknown=0 ac_nonzero=1=2 ac_unknown=none\n");
}

/// Streams with a code option that the compressor does not select (4.3.2.11, 4.3.2.13,
/// 4.5.3.3.4, 4.5.3.3.5), each worked out by hand.
void add_option_cases(gen122::Cases &cases) {
    const auto refused = [&cases](const std::string &what, const inputfmt::decode::Input &in) {
        cases.add_worked(kDecode, "refused", what, inputfmt::decode::serialize(in),
                         "refused: invalid data\n");
    };
    // One block: the gaggle of the AC bit depths has a reference sample and no other value, so
    // both methods select the uncoded option (J = 0 in table 4-10; a tie for the optimum one).
    // The stream of one block with p0 = 5 with the identifier 0 (k = 0) in its place.
    refused("k = 0 for the AC depth of one block, which has no value to code",
            hand_input({0xc0, 0x02, 0x30, 0x00, 0x3d, 0x08, 0xa0}));
    // Two blocks of AC depth 3 (N = 2 for the depths): the mapped difference is 0, which the
    // heuristic method and the optimum one code with k = 0 (1 bit, against 2 uncoded). Sent
    // uncoded: DC bits 00, identifier 1, reference sample 11, second part 00.
    inputfmt::decode::Input neither = hand_input({0xc0, 0x02, 0x30, 0x00, 0x38, 0x00});
    neither.blocks = 2;
    refused("uncoded AC depths that neither method selects", neither);
    // Part 3 (S = 2, OptACSelect 1: 00 00 24) and depths 3 and 2: the mapped difference is 1,
    // which k = 0 and the uncoded option both code with 2 bits, so that the optimum method
    // selects the uncoded one. DC bits 00, identifier 0, reference sample 11, first part 01.
    refused("k = 0 on a tie with the uncoded option, under the optimum method",
            hand_input({0xc0, 0x02, 0x32, 0x00, 0x00, 0x00, 0x24, 0x1a}));
    // The stream of one block with p0 = 5 with typesb[P] of plane 2 (symbol 2) coded with k = 0
    // (identifier 00, codeword 001): three bits, as uncoded, which is then the one to select.
    refused("k = 0 for a three-bit word on a tie with the uncoded option",
            hand_input({0xc0, 0x02, 0x30, 0x00, 0x70, 0x88, 0xa0}));
}

/// Streams whose values no segment has, each worked out by hand.
void add_value_cases(gen122::Cases &cases) {
    const auto refused = [&cases](const std::string &what, const inputfmt::decode::Input &in) {
        cases.add_worked(kDecode, "refused", what, inputfmt::decode::serialize(in),
                         "refused: invalid data\n");
    };
    // BitDepthAC is the largest AC bit depth of the blocks (4.1 eq. 14): 3 for one block of
    // depth 0 (DC bit 0, identifier 1, reference sample 00).
    refused("BitDepthAC 3 when the only block has AC depth 0",
            hand_input({0xc0, 0x02, 0x30, 0x00, 0x40}));
    // BitDepthDC is the largest DC bit depth (4.1 eq. 12): 2 (header c0 04 30 00) for the DC
    // coefficient 0, of depth 1. N = 2: identifier 1, reference sample 00; then the AC data of the
    // stream of one block with p0 = 5.
    refused("BitDepthDC 2 when the only DC coefficient is 0",
            hand_input({0xc0, 0x04, 0x30, 0x00, 0x9f, 0x42, 0x28}));
    // A block of AC depth 3 whose coefficients are all read and reach 1 only: DC bit 0, depth
    // 111, planes 2 and 1 with typesb[P] = 000 (identifier 00, symbol 1 as 01) and tranB 0, plane
    // 0 with p0 = 1 (11 010, sign 0, tranB 0).
    refused("a block of AC depth 3 with no coefficient above 1",
            hand_input({0xc0, 0x02, 0x30, 0x00, 0x71, 0x0b, 0x40}));
    // A transition word that announces a set with no coefficient of type 1 (4.5.3.1.4). Plane 2
    // of the stream of one block with p0 = 5, then tranB 1, tranD = 001 (symbol 3, uncoded 011),
    // typesb[C2] = 0000 (identifier 11, symbol 10 uncoded 1010) and tranG 0: D2 has nothing, and
    // so B has nothing.
    refused("tranB announces B with no coefficient of type 1",
            hand_input({0xc0, 0x02, 0x30, 0x00, 0x7d, 0x2f, 0xa0}));
    // The same with another family that has something: tranD = 101 (symbol 5, uncoded 101),
    // typesb[C0] = 1111 (identifier 11, symbol 15 uncoded 1111) with the signs 0000, typesb[C2]
    // = 0000 (1010), and tranG = 00 for G0 and G2 (identifier 0, k = 0: symbol 0 is the code 1).
    refused("tranD announces a family with no coefficient of type 1",
            hand_input({0xc0, 0x02, 0x30, 0x00, 0x7d, 0x37, 0xf0, 0xa4}));
    // Every weight 2^3 and BitDepthAC 3: the magnitude of every AC coefficient is a multiple of 8
    // below 8, so that all are zero and BitDepthAC is 0 (4.1 eq. 14). DCStop, so that no AC bit
    // depth is sent: the data is the DC bit 0.
    inputfmt::decode::Input weighted = hand_input({0xc0, 0x02, 0x30, 0x00, 0x00});
    weighted.custom = {3, 3, 3, 3, 3, 3, 3, 3, 3, 3};
    weighted.dc_stop = true;
    refused("DCStop with a BitDepthAC that no AC coefficient weighted by 2^3 has", weighted);
    // The fill bits are zeros (4.2.3.2.5): the last of them set.
    refused("a fill bit that is not zero", hand_input({0xc0, 0x02, 0x30, 0x00, 0x7d, 0x08, 0xa1}));
    // Part 2 is omitted and the SegByteLimit in force is 2 bytes, less than the 4 of the header
    // (4.2.3.2.1 a).
    inputfmt::decode::Input limited = hand_input(kBlockStream);
    limited.limit_units = 1;
    refused("a SegByteLimit in force that is smaller than the header", limited);
}

void add_encoder_cases(gen122::Cases &cases) {
    // Streams made by the encoder: properties only.
    inputfmt::segment::Input base = dense_segment(20, true);
    cases.add(kDecode, "dense", "20 dense blocks, every part, no limit",
              inputfmt::decode::serialize(decode_input_of(base)));
    base.write_part2 = base.write_part3 = base.write_part4 = false;
    base.limit_units = 400;
    cases.add(kDecode, "dense", "the same with no optional part: the values are known",
              inputfmt::decode::serialize(decode_input_of(base)));
    base.write_part2 = base.write_part3 = base.write_part4 = true;
    base.use_fill = true;
    base.word_bytes = 4;
    base.limit_units = 250;
    cases.add(kDecode, "dense", "filled to a byte limit, 4-byte words",
              inputfmt::decode::serialize(decode_input_of(base)));
    base.use_fill = false;
    base.limit_units = 100;
    base.opt_dc = base.opt_ac = true;
    cases.add(kDecode, "dense", "cut at a byte limit, optimum selection",
              inputfmt::decode::serialize(decode_input_of(base)));
    base.limit_units = 64;
    base.bit_plane_stop = 5;
    base.stage_stop = 1;
    cases.add(kDecode, "dense", "stop at plane 5 after stage 2",
              inputfmt::decode::serialize(decode_input_of(base)));
    base.bit_plane_stop = 0;
    base.stage_stop = 3;
    base.dc_stop = true;
    cases.add(kDecode, "dense", "DCStop: only the DC data",
              inputfmt::decode::serialize(decode_input_of(base)));
    base.dc_stop = false;
    base.integer_dwt = false;
    base.weight_mode = 2;
    base.custom = {3, 2, 1, 0, 3, 2, 1, 0, 3, 2};
    cases.add(kDecode, "dense", "float DWT with custom weights flagged (ignored)",
              inputfmt::decode::serialize(decode_input_of(base)));
    inputfmt::segment::Input many = dense_segment(40, false);
    many.limit_units = 64;
    cases.add(kDecode, "dense", "40 blocks, standard weights, not the last segment",
              inputfmt::decode::serialize(decode_input_of(many)));
}

void add_decode_cases(gen122::Cases &cases) {
    // Header c0 02 30 00: StartImgFlag 1, EndImgFlag 1, SegmentCount 0, BitDepthDC 1, BitDepthAC 3,
    // no optional part, Part 1B PadRows 0: 4 bytes. The data after it, 0111 1101 0000 1000 101:
    // the DC bit 0 (N = 1, so the DC coefficient is 0), the AC bit depth 3 of the one block (N = 2,
    // identifier 1 = uncoded, reference sample 11), then plane 2: identifier of the uncoded option
    // for three-bit words 11, typesb[P] = 010, which table 4-13 maps to symbol 2, the word 100,
    // so p0 is of type 1 at plane 2, and its sign 0. The planes after it make p0 = 5 (101: bit 0
    // of p0 is 1 in plane 0 and the other bits are zero words). End at bit 32 + 19 = 51, and with
    // one-byte words the segment takes 7 bytes.
    cases.add_worked(kDecode, "worked", "the whole stream of one block with p0 = 5",
                     inputfmt::decode::serialize(hand_input(kBlockStream)),
                     "decoded S=1 bitdepth_dc=1 bitdepth_ac=3 end=complete end_bit=51 consumed=7\n"
                     "block 0: dc=0 dc_unknown=0 ac_nonzero=1=5 ac_unknown=none\n");
    // The same stream cut after one byte of data (40 bits): the DC bit and the AC bit depth are
    // there, and the plane 2 has its identifier but not the three-bit word, which is not read. All
    // 63 AC coefficients have BitDepthAC_Block = 3, so their 3 bits are unknown.
    cases.add_worked(
        kDecode, "worked", "the same stream cut after 40 bits",
        inputfmt::decode::serialize(hand_input({kBlockStream.begin(), kBlockStream.begin() + 5})),
        "decoded S=1 bitdepth_dc=1 bitdepth_ac=3 end=data_ended end_bit=40 "
        "consumed=5\n"
        "block 0: dc=0 dc_unknown=0 ac_nonzero=none ac_unknown=3x63\n");
    // Refusals: the reserved bit 20 of Part 1A is set (c0 02 38 ...); a header that ends early.
    cases.add_worked(kDecode, "worked", "a reserved bit of Part 1A is not zero",
                     inputfmt::decode::serialize(hand_input({0xc0, 0x02, 0x38, 0x00, 0x7d})),
                     "refused: invalid data\n");
    cases.add_worked(kDecode, "worked", "a header that ends early",
                     inputfmt::decode::serialize(hand_input({0xc0, 0x02})),
                     "refused: truncated header\n");
    add_refusal_cases(cases);
    add_option_cases(cases);
    add_value_cases(cases);
    add_weight_cases(cases);
    add_known_cases(cases);
    cases.add(kDecode, "bits", "BitDepthAC 1: one bit per block for the AC depths, 10 blocks",
              inputfmt::decode::serialize(decode_input_of(tiny_segment(10, false))));
    cases.add(kDecode, "bits", "DC data with additional bit planes, AC depth 1, 10 blocks",
              inputfmt::decode::serialize(decode_input_of(tiny_segment(10, true))));
    add_encoder_cases(cases);
}

void add_truncate_cases(gen122::Cases &cases) {
    cases.add_worked(kTruncate, "tiny", "BitDepthAC 1, 10 blocks, DC zero: single bits everywhere",
                     inputfmt::segment::serialize(tiny_segment(10, false)),
                     "all prefixes consistent\n");
    cases.add_worked(kTruncate, "tiny", "BitDepthAC 1, 10 blocks, large DC: additional DC planes",
                     inputfmt::segment::serialize(tiny_segment(10, true)),
                     "all prefixes consistent\n");
    inputfmt::segment::Input base;
    base.weight_mode = 1;
    base.end_image = true;
    base.start_image = true;
    base.limit_units = 64;
    base.raw.assign(1, std::array<std::int16_t, 64>{});
    base.raw[0][1] = 5;
    cases.add_worked(kTruncate, "worked", "one block with p0 = 5: every prefix",
                     inputfmt::segment::serialize(base), "all prefixes consistent\n");
    base.write_part2 = base.write_part3 = base.write_part4 = true;
    base.weight_mode = 0;
    base.raw[0][0] = -300;
    base.raw[0][5] = -9;
    base.raw[0][40] = 17;
    cases.add_worked(kTruncate, "worked", "DC, a child and a grandchild, every part",
                     inputfmt::segment::serialize(base), "all prefixes consistent\n");
    inputfmt::segment::Input dense = dense_segment(12, true);
    cases.add_worked(kTruncate, "dense", "12 dense blocks, every part",
                     inputfmt::segment::serialize(dense), "all prefixes consistent\n");
    dense.use_fill = true;
    dense.word_bytes = 3;
    dense.limit_units = 200;
    cases.add_worked(kTruncate, "dense", "filled to a byte limit, 3-byte words",
                     inputfmt::segment::serialize(dense), "all prefixes consistent\n");
    dense.use_fill = false;
    dense.limit_units = 70;
    dense.opt_dc = dense.opt_ac = true;
    cases.add_worked(kTruncate, "dense", "cut at a byte limit, optimum selection",
                     inputfmt::segment::serialize(dense), "all prefixes consistent\n");
    dense.limit_units = 64;
    dense.word_bytes = 4; // 2^27 is a whole number of words
    dense.bit_plane_stop = 4;
    dense.stage_stop = 2;
    cases.add_worked(kTruncate, "dense", "stop at plane 4 after stage 3",
                     inputfmt::segment::serialize(dense), "all prefixes consistent\n");
    inputfmt::segment::Input every;
    every.every = true;
    cases.add_worked(kTruncate, "exhaustive", "pseudo-random segments with stops, limits and fills",
                     inputfmt::segment::serialize(every), "all prefixes consistent\n");
}

void add_roundtrip_cases(gen122::Cases &cases) {
    const auto add = [&cases](const std::string &what, const inputfmt::roundtrip::Input &in) {
        cases.add_worked(kRoundtrip, "worked", what, inputfmt::roundtrip::serialize(in), "exact\n");
    };
    inputfmt::roundtrip::Input in;
    in.seed = 1;
    add("17 x 17, 8 bits, random pixels", in);
    in.width = 24;
    in.height = 24;
    in.pattern = 1;
    add("24 x 24, a ramp, one segment of the nine blocks", in);
    in.pattern = 3;
    in.seed = 200;
    add("24 x 24, a constant image", in);
    in.width = 72;
    in.height = 72;
    in.depth = 16;
    in.is_signed = true;
    in.pattern = 0;
    in.blocks = 16;
    in.omit_repeated_parts = true;
    in.seed = 7;
    add("72 x 72, 16 bits signed, 6 segments, repeated header parts omitted", in);
    in.omit_repeated_parts = false;
    in.word_bytes = 8;
    in.opt_dc = in.opt_ac = true;
    in.seed = 8;
    add("the same with every part in every segment, 8-byte words, optimum selection", in);
    in.depth = 1;
    in.is_signed = false;
    in.width = 40;
    in.height = 33;
    in.word_bytes = 3;
    in.seed = 9;
    add("40 x 33, 1 bit", in);
    in.depth = 25;
    in.is_signed = false;
    in.pattern = 2;
    in.blocks = 40;
    in.word_bytes = 1;
    add("25 bits, extremes in a checkerboard", in);
    in.is_signed = true;
    in.custom_weights = true;
    in.custom = {3, 2, 1, 0, 3, 2, 1, 0, 3, 0};
    in.omit_repeated_parts = true;
    add("25 bits signed, extremes, custom weights", in);
    in.depth = 12;
    in.is_signed = false;
    in.pattern = 0;
    in.custom = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    in.width = 50;
    in.height = 61;
    in.blocks = 63;
    in.seed = 31337;
    in.omit_repeated_parts = true;
    add("50 x 61, 12 bits, no weights, 63 blocks per segment", in);
}

} // namespace

int main(int argc, char **argv) {
    gen122::Cases cases;
    add_decode_cases(cases);
    add_truncate_cases(cases);
    add_roundtrip_cases(cases);
    const gen122::Module module{.title = "Hand-made vectors of the segment decoder",
                                .program = "ccsds122x0b2_gen_decoder_samples",
                                .harnesses = {kDecode, kTruncate, kRoundtrip}};
    return gen122::run_generator_with_expected(module, cases, argc, argv);
}
