// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the software layer: the cases of fuzz_dwt_float, fuzz_band_interface and
// fuzz_frame, built with their input formats. The expected outputs are the properties themselves
// ("within tolerance", "interface consistent", "round trip consistent", "cut streams
// consistent"), except the one of the reconstruction, the four numbers of the examples of 120.1-G-3
// 4.4.2 and 4.4.3, worked out there: -288 (integer DC), -288.5 (float DC), -735.5 (float AC) and
// -183 (integer AC of HH3). Nothing is computed by the code under test.
//
// Usage: ccsds122x0b2_gen_library_samples <sample dir> <inventory file>
// for the repository: ccsds122x0b2/sample ccsds122x0b2/doc/vectors-library.md
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_adapters.hpp"
#include "../fuzz/format_band_interface.hpp"
#include "../fuzz/format_dwt_float.hpp"
#include "../fuzz/format_extremes.hpp"
#include "../fuzz/format_frame.hpp"
#include "../fuzz/pixel_support.hpp"
#include "../fuzz/simple_bit_sink.hpp"
#include "gen_expected.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace {

const std::string kFloat = "fuzz_dwt_float";
const std::string kBand = "fuzz_band_interface";
const std::string kExtremes = "fuzz_extremes";
// The corpus of the kinds that take minutes and hundreds of megabytes: not the replay of the
// harness (its folder is not fuzz_extremes/manual), run by the ctest label "extreme".
const std::string kHeavy = "fuzz_extremes_heavy";
const std::string kFrame = "fuzz_frame";
const std::string kAdapters = "fuzz_adapters";

void add_float_cases(gen122::Cases &cases) {
    // NOLINTBEGIN(bugprone-easily-swappable-parameters): the fields of the format, in order
    const auto add = [&cases](const std::string &what, unsigned kind, unsigned a, unsigned b,
                              unsigned pattern, std::uint64_t seed) {
        inputfmt::dwt_float::Input in;
        in.kind = kind;
        in.a = a;
        in.b = b;
        in.pattern = pattern;
        in.seed = seed;
        cases.add_worked(kFloat, "worked", what, inputfmt::dwt_float::serialize(in),
                         "within tolerance\n");
    };
    // NOLINTEND(bugprone-easily-swappable-parameters)
    add("a line of 6 samples, the smallest, random", 0, 0, 12, 0, 1);
    add("a line of 60 samples, a ramp", 0, 27, 20, 1, 2);
    add("a line of 8 samples, extremes of 2^26", 0, 1, 25, 2, 3);
    add("a constant line of 12 samples", 0, 3, 8, 3, 4);
    add("a frame of 17 x 17, random", 1, 0, 0, 0, 5);
    add("a frame of 56 x 40, a ramp", 1, 39, 23, 1, 6);
    add("a frame of 40 x 40, a checkerboard of extremes", 1, 23, 23, 2, 7);
    add("a constant frame of 24 x 24", 1, 7, 7, 3, 8);
    add("values half way: every tie rule against the model", 2, 0, 0, 0, 0);
    add("values that are refused, and the limits that are not", 3, 0, 0, 0, 0);
}

// NOLINTBEGIN(bugprone-easily-swappable-parameters): the fields of the format, in order
inputfmt::band::Input band_case(unsigned width, unsigned height, unsigned depth, unsigned mode,
                                unsigned blocks, unsigned word, std::uint64_t seed) {
    inputfmt::band::Input in;
    in.width = width;
    in.height = height;
    in.depth = depth;
    in.mode = mode;
    in.blocks = blocks;
    in.word_bytes = word;
    in.seed = seed;
    return in;
}
// NOLINTEND(bugprone-easily-swappable-parameters)

void add_band_cases(gen122::Cases &cases) {
    const auto add = [&cases](const std::string &what, const inputfmt::band::Input &in) {
        cases.add_worked(kBand, "worked", what, inputfmt::band::serialize(in),
                         "interface consistent\n");
    };
    add("lossless, 24 x 24, one segment of nine blocks", band_case(24, 24, 8, 0, 16, 1, 1));
    add("lossless, 56 x 56, segments of 16 blocks, every part in every segment",
        band_case(56, 56, 12, 0, 16, 1, 2));
    add("lossless, the parts that repeat only in the first segment",
        band_case(56, 49, 10, 1, 16, 4, 3));
    inputfmt::band::Input fixed = band_case(48, 40, 8, 2, 16, 2, 4);
    fixed.rate_units = 90;
    add("fixed rate: every segment cut or filled to its size", fixed);
    // 20 rows are 3 rows of 7 blocks with 4 padded rows: the 5 blocks of the last segment are in
    // the bottom row, so it has half of the 24 + 2 * 88 = 200 bytes.
    inputfmt::band::Input padded = band_case(56, 20, 8, 2, 16, 2, 12);
    padded.rate_units = 88;
    add("fixed rate, padded rows: the last segment has its rows' share of the limit", padded);
    inputfmt::band::Input quality = band_case(48, 40, 8, 3, 16, 8, 5);
    quality.plane = 3;
    quality.stage = 1;
    add("quality: every segment stops after stage 2 of plane 3", quality);
    inputfmt::band::Input mixed = band_case(56, 56, 12, 4, 20, 3, 6);
    mixed.rate_units = 160;
    mixed.opt_dc = mixed.opt_ac = true;
    add("a different limit, fill and stop for each segment, optimum selection", mixed);
    inputfmt::band::Input floating = band_case(40, 40, 8, 0, 16, 1, 7);
    floating.float_dwt = true;
    add("the float DWT, lossless policy", floating);
    inputfmt::band::Input floating_fixed = band_case(40, 40, 8, 2, 16, 1, 8);
    floating_fixed.float_dwt = true;
    floating_fixed.rate_units = 50;
    add("the float DWT, fixed rate", floating_fixed);
    inputfmt::band::Input custom = band_case(33, 29, 16, 1, 16, 5, 9);
    custom.is_signed = true;
    custom.custom_weights = true;
    custom.custom = {3, 2, 1, 0, 3, 2, 1, 0, 3, 2};
    custom.chunk = 7;
    custom.pattern = 2;
    add("16 bits signed, custom weights, rows in pieces of 7", custom);
    inputfmt::band::Input one = band_case(17, 17, 1, 0, 63, 8, 10);
    one.chunk = 20;
    add("17 x 17 of one bit, 8-byte words: one segment of nine blocks", one);
    add("segments of 40 blocks: the per-band decoder, with and without the blocks expected",
        band_case(56, 56, 8, 0, 40, 2, 11));
    inputfmt::band::Input cut = band_case(56, 49, 9, 2, 17, 3, 0x1234567);
    cut.is_signed = true;
    cut.float_dwt = true;
    cut.rate_units = 120;
    add("the float DWT, signed, fixed rate: the per-band decoder over a stream cut at a seeded "
        "place",
        cut);
}

/// @param[in] in a band, coded without loss with the integer DWT and every header part.
/// @return its segments.
std::vector<std::uint8_t> coded_band(const inputfmt::band::Input &in) {
    ccsds122::FrameParams frame;
    frame.image = ccsds122::ImageParams{.width = in.width,
                                        .height = in.height,
                                        .bit_depth = in.depth,
                                        .signed_pixels = in.is_signed,
                                        .integer_dwt = true};
    frame.segment_blocks = in.blocks;
    frame.code_word_bytes = static_cast<std::uint8_t>(in.word_bytes);
    frame.opt_dc_select = false; // the heuristic selection, not the default
    frame.opt_ac_select = false;
    frame.repeat_header_parts = true;
    const ccsds122::WorkspaceSizes sizes = ccsds122::workspace_sizes(frame.image, in.blocks);
    testing122::Memory memory(sizes);
    const std::vector<std::int32_t> pixels =
        testing122::make_pixels(frame.image, in.pattern, in.seed);
    std::vector<std::uint8_t> out(std::size_t{1048576});
    std::vector<ccsds122::SegmentInfo> table(
        ccsds122::segment_count(ccsds122::image_geometry(frame.image).block_count, in.blocks));
    const auto policy = [&in](std::uint64_t, std::uint64_t) {
        return ccsds122::lossless_policy(in.word_bytes);
    };
    const auto coded =
        ccsds122::compress_frame(frame, pixels, policy, memory.workspace(), out, table);
    if (!coded) {
        std::abort();
    }
    out.resize(coded->bytes);
    return out;
}

void add_stream_cases(gen122::Cases &cases) {
    inputfmt::frame::Input in;
    static_cast<inputfmt::band::Input &>(in) = band_case(40, 40, 8, 0, 16, 1, 31);
    in.kind = 3;
    const auto add = [&cases, &in](const std::string &what,
                                   const std::vector<std::uint8_t> &bytes) {
        in.stream = bytes;
        cases.add(kFrame, "stream", what, inputfmt::frame::serialize(in));
    };
    std::vector<std::uint8_t> stream = coded_band(in);
    add("the whole stream of the band", stream);
    std::vector<std::uint8_t> corrupt = stream;
    corrupt[corrupt.size() / 2] ^= 0x55U;
    add("the same with one byte changed in the middle", corrupt);
    corrupt = stream;
    corrupt[3] ^= 0x80U; // the first bits of the data after the header
    corrupt[stream.size() / 3] ^= 0xffU;
    add("two bytes changed", corrupt);
    {
        // The stream of an image of 25 blocks (segments of 16 and 9 blocks) given as an image of 20
        // blocks (40 x 32): the second segment has more blocks than are left; and as an image 8
        // rows taller: the last segment ends before the image does.
        inputfmt::frame::Input wrong = in;
        wrong.height = 32;
        wrong.stream = stream;
        cases.add(kFrame, "stream", "a stream of 25 blocks given as an image of 20 blocks",
                  inputfmt::frame::serialize(wrong));
        wrong.height = 48;
        cases.add(kFrame, "stream", "a stream that ends before an image 8 rows taller",
                  inputfmt::frame::serialize(wrong));
    }
    std::vector<std::uint8_t> head(stream.begin(), stream.begin() + 20);
    for (unsigned i = 0; i < 200; ++i) {
        head.push_back(static_cast<std::uint8_t>(i * 151U + 7U));
    }
    add("a valid header followed by bytes that mean nothing", head);
    in.is_signed = true;
    in.float_dwt = true;
    add("the stream of an integer band given as a float band", stream);
}

/// One coefficient of a hand-made segment.
struct Coefficient {
    std::uint32_t block;
    unsigned index; ///< 0 to 63 in the block
    std::int32_t value;
};

/// @param[in] part1 the flags and the counter of the segment.
/// @param[in] blocks its number of blocks.
/// @param[in] width the image width that Part 4 declares.
/// @return the parameters of a segment of an image of 8 unsigned bits and the integer DWT, with the
/// limit, the stops and the code words of the lossless policy and no header part but Part 1.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the blocks and the width
ccsds122::SegmentParams hand_params(const ccsds122::HeaderPart1 &part1, std::uint32_t blocks,
                                    std::uint32_t width) {
    ccsds122::SegmentParams params;
    params.part1 = part1;
    params.part2.seg_byte_limit = ccsds122::largest_byte_limit(1);
    params.part2.stage_stop = 3;
    params.part3.segment_blocks = blocks;
    params.write_part3 = blocks != 16U; // S is told as 16
    params.part4.image_width = width;
    params.part4.pixel_bit_depth = 8;
    params.part4.integer_dwt = true;
    params.part4.code_word_bytes = 1;
    return params;
}

/// @param[in] params the parameters of the segment.
/// @param[in] blocks its number of blocks.
/// @param[in] coefficients the weighted coefficients that are not zero.
/// @return the segment. The streams are inputs: what the decoder has to say of each is worked out
/// by hand from the coefficients.
std::vector<std::uint8_t> hand_segment(const ccsds122::SegmentParams &params, std::uint32_t blocks,
                                       const std::vector<Coefficient> &coefficients = {}) {
    std::vector<std::int32_t> storage(ccsds122::segment_buffer_size(blocks), 0);
    const ccsds122::SegmentBuffer segment({storage.data(), storage.size()}, blocks);
    for (const Coefficient &c : coefficients) {
        segment.coefficient(c.block, c.index) = c.value;
    }
    std::vector<ccsds122::BlockHistory> history(blocks);
    testing122::SimpleBitSink sink;
    ccsds122::SegmentResult result;
    if (ccsds122::encode_segment(params, segment, {history.data(), history.size()}, sink, result) !=
        ccsds122::Status::Ok) {
        std::abort();
    }
    return sink.bytes();
}

std::vector<std::uint8_t> joined(std::vector<std::uint8_t> first,
                                 const std::vector<std::uint8_t> &second) {
    first.insert(first.end(), second.begin(), second.end());
    return first;
}

/// The streams of kind 3 that a compressor can produce and those that it cannot, in pairs: a table.
// NOLINTNEXTLINE(readability-function-size)
void add_refused_stream_cases(gen122::Cases &cases) {
    const auto add = [&cases](const std::string &what, unsigned width, unsigned height,
                              bool is_signed, const std::vector<std::uint8_t> &stream,
                              const std::string &text) {
        inputfmt::frame::Input in;
        static_cast<inputfmt::band::Input &>(in) = band_case(width, height, 8, 0, 16, 1, 0);
        in.is_signed = is_signed;
        in.kind = 3;
        in.stream = stream;
        cases.add_worked(kFrame, "strict", what, inputfmt::frame::serialize(in), text);
    };
    const std::string refused = "refused\n";
    const std::string whole = "decoded 9 blocks\n";
    // 24 x 24 pixels, all zero: header c0 02 02 00 00 00 90 (the only segment, BitDepthDC 1,
    // BitDepthAC 0, PadRows 0, and Part 3 with S = 9, the decoder being told 16) and one DC bit 0
    // for each of the 9 blocks.
    const std::vector<std::uint8_t> zeros = {0xc0, 0x02, 0x02, 0x00, 0x00, 0x00, 0x90, 0x00, 0x00};
    add("an image of zeros", 24, 24, false, zeros, whole);
    add("two images of zeros, one after the other", 24, 24, false, joined(zeros, zeros), whole);
    add("a byte after the image that starts no image", 24, 24, false, joined(zeros, {0xff}),
        refused);
    add("a zero byte after the image", 24, 24, false, joined(zeros, {0x00}), refused);
    // The DC coefficient of the first block is -8 (BitDepthDC 4; the DC bit 1 is -1 with the
    // shift of 3 of LL3): -1 in the LL3 subband, so that the pixel (0, 0) of the exact decoding is
    // -1.
    const std::vector<std::uint8_t> negative = {0xc0, 0x08, 0x02, 0x00, 0x00,
                                                0x00, 0x90, 0x80, 0x00};
    add("a lossless stream that decodes to -1, signed pixels", 24, 24, true, negative, whole);
    add("a lossless stream that decodes to -1, unsigned pixels", 24, 24, false, negative, refused);

    // One coefficient 2 (weighted; HL1 has the weight 2) in the third block column: the pixel
    // (0, 17) of the exact decoding is 1 and (0, 16) is 0. In an image of 17 columns, the columns
    // 17 to 23 are padding and repeat column 16.
    ccsds122::HeaderPart1 only;
    only.start_image = true;
    only.end_image = true;
    const std::vector<std::uint8_t> edge =
        hand_segment(hand_params(only, 9, 24), 9, {{.block = 2, .index = 16, .value = 2}});
    add("a pixel in column 17 of an image of 24 columns", 24, 24, false, edge, whole);
    add("the same when the columns after the 17th are padding", 17, 24, false, edge, refused);

    // Coefficients that no image of 8 bits gives, in a stream that stops before plane 1, so that
    // the image is not decoded exactly.
    constexpr std::int32_t kHuge = 1048576; // 2^20
    ccsds122::SegmentParams stopped = hand_params(only, 9, 24);
    stopped.write_part2 = true;
    stopped.part2.bit_plane_stop = 1;
    add("an AC coefficient of 16, stopped at plane 1", 24, 24, false,
        hand_segment(stopped, 9, {{.block = 0, .index = 1, .value = 16}}), whole);
    add("an AC coefficient of 2^20 in an image of 8 bits", 24, 24, false,
        hand_segment(stopped, 9, {{.block = 0, .index = 1, .value = kHuge}}), refused);
    // The AC coefficient makes the stop at plane 1 leave bits unknown.
    add("a DC coefficient of 2^20 in an image of 8 bits", 24, 24, false,
        hand_segment(
            stopped, 9,
            {{.block = 0, .index = 0, .value = kHuge}, {.block = 0, .index = 1, .value = 16}}),
        refused);

    // 32 x 32 pixels, all zero: one segment of 16 blocks, with EndImgFlag 1 and 0.
    add("an image of 16 blocks of zeros", 32, 32, false, {0xc0, 0x02, 0x00, 0x00, 0x00, 0x00},
        "decoded 16 blocks\n");
    add("the only segment has EndImgFlag 0", 32, 32, false, {0x80, 0x02, 0x00, 0x00, 0x00},
        refused);

    // 40 x 40 pixels, all zero: 25 blocks, in a segment of 16 (header 80 02 00: first, not last)
    // and one of 9 (40 42 02 00 00 00 90: not first, last, counter 1, S = 9).
    const std::vector<std::uint8_t> first = {0x80, 0x02, 0x00, 0x00, 0x00};
    const std::vector<std::uint8_t> rest = {0x00, 0x00, 0x00, 0x90, 0x00, 0x00};
    const auto two = [&add, &first, &rest](const std::string &what, std::uint8_t flags,
                                           std::uint8_t counter, const std::string &text) {
        add(what, 40, 40, false, joined(joined(first, {flags, counter, 0x02}), rest), text);
    };
    const std::string both = "decoded 25 blocks\n";
    two("two segments of zeros", 0x40, 0x42, both);
    two("the second segment has the counter 2", 0x40, 0x82, refused);
    two("the second segment has StartImgFlag 1", 0xc0, 0x42, refused);
    add("cut inside the header of the second segment", 40, 40, false, joined(first, {0x40}),
        "decoded 16 blocks\n");
    add("a partial header that is not that of the second segment", 40, 40, false,
        joined(first, {0xc0}), refused);
    add("cut after two bytes of the header of the second segment", 40, 40, false,
        joined(first, {0x40, 0x42}), "decoded 16 blocks\n");
    add("two bytes of a header with the counter 2", 40, 40, false, joined(first, {0x40, 0x82}),
        refused);
    add("cut after three bytes of the header of the second segment", 40, 40, false,
        joined(first, {0x40, 0x42, 0x02}), "decoded 16 blocks\n");
    add("three bytes of a header with the reserved bit of Part 1A set", 40, 40, false,
        joined(first, {0x40, 0x42, 0x0a}), refused);
    add("after the image, a first header with a reserved bit of Part 1B set", 24, 24, false,
        joined(zeros, {0xc0, 0x02, 0x00, 0x01}), refused);
    add("a DC coefficient of -2^16 in an image of 8 bits", 24, 24, false,
        hand_segment(hand_params(only, 9, 24), 9, {{.block = 0, .index = 0, .value = -65536}}),
        refused);
    add("the first segment has StartImgFlag 0", 40, 40, false,
        joined({0x00, 0x02, 0x00, 0x00, 0x00, 0x40, 0x42, 0x02}, rest), refused);
    add("the first segment of two has EndImgFlag 1", 40, 40, false,
        joined({0xc0, 0x02, 0x00, 0x00, 0x00, 0x00, 0x40, 0x42, 0x02}, rest), refused);

    // The same two segments, each with Part 4: equal, and with CustomWtFlag 1 in the second.
    ccsds122::HeaderPart1 head;
    head.start_image = true;
    ccsds122::HeaderPart1 tail;
    tail.end_image = true;
    tail.segment_count = 1;
    ccsds122::SegmentParams opening = hand_params(head, 16, 40);
    opening.write_part4 = true;
    ccsds122::SegmentParams closing = hand_params(tail, 9, 40);
    closing.write_part4 = true;
    add("Part 4 in both segments", 40, 40, false,
        joined(hand_segment(opening, 16), hand_segment(closing, 9)), both);
    closing.part4.custom_weights = true;
    closing.part4.weights = ccsds122::effective_weights(opening.part4);
    add("a Part 4 that differs from the one before", 40, 40, false,
        joined(hand_segment(opening, 16), hand_segment(closing, 9)), refused);
    ccsds122::SegmentParams wider = hand_params(tail, 9, 40);
    wider.write_part4 = true;
    wider.part4.code_word_bytes = 2;
    add("a second Part 4 with another CodeWordLength", 40, 40, false,
        joined(hand_segment(opening, 16), hand_segment(wider, 9)), refused);
    ccsds122::SegmentParams weighted = opening;
    weighted.part4.custom_weights = true;
    weighted.part4.weights = ccsds122::effective_weights(opening.part4);
    add("custom weights, the same in both segments", 40, 40, false,
        joined(hand_segment(weighted, 16), hand_segment(closing, 9)), both);
    closing.part4.weights.exponent[0] ^= 1U;
    add("custom weights that change in the second segment", 40, 40, false,
        joined(hand_segment(weighted, 16), hand_segment(closing, 9)), refused);
}

/// Segments without Part 3 after one that said how the code options are selected: they are held to
/// it (4.3.2.12, 4.2.1.3). The segment under test has a gaggle of sixteen values whose fifteen
/// mapped differences are all 1, so that Delta = 15: with N = 2 the heuristic of table 4-10
/// selects k = 0 (64 * 15 = 960 < 23 * 15 * 4 = 1380, and 207 * 15 > 128 * 15), while k = 0
/// (15 + 15 = 30 bits) ties with the uncoded option (15 * 2 = 30), which the optimum method takes
/// (4.3.2.13 a). Either stream is that of one method only.
// NOLINTNEXTLINE(readability-function-size): a table of streams
void add_selection_cases(gen122::Cases &cases) {
    // 56 x 56 pixels, signed: 49 blocks, so segments of 16, 16, 16 and 1.
    const auto add = [&cases](const std::string &what, unsigned height,
                              const std::vector<std::uint8_t> &stream, const std::string &text) {
        inputfmt::frame::Input in;
        static_cast<inputfmt::band::Input &>(in) = band_case(56, height, 8, 0, 16, 1, 0);
        in.is_signed = true;
        in.kind = 3;
        in.stream = stream;
        cases.add_worked(kFrame, "selection", what, inputfmt::frame::serialize(in), text);
    };
    /// How a segment is made: whether it has Part 3, and the methods it is coded with.
    struct Made {
        bool part3 = false;
        bool optimum = false;
        std::vector<Coefficient> data;
    };
    const auto segment = [](unsigned number, unsigned count, const Made &made) {
        ccsds122::HeaderPart1 head;
        head.start_image = number == 0U;
        head.end_image = number + 1U == count;
        head.segment_count = static_cast<std::uint8_t>(number);
        const std::uint32_t blocks = head.end_image ? 49U - 16U * number : 16U;
        ccsds122::SegmentParams p = hand_params(head, blocks, 56);
        p.write_part3 = made.part3 || blocks != 16U;
        p.part3.opt_dc_select = made.optimum;
        p.part3.opt_ac_select = made.optimum;
        return hand_segment(p, blocks, made.data);
    };
    // DC: the values 8 q of the quantized DC q = 1, 0, -1, -2, -1, -2, ...: BitDepthDC 5, N = 2.
    std::vector<Coefficient> dc = {{.block = 0, .index = 0, .value = 8}};
    for (std::uint32_t m = 2; m < 16U; ++m) {
        dc.push_back({.block = m, .index = 0, .value = m % 2U == 0U ? -8 : -16});
    }
    // AC depths 2, 1, 0, 1, 0, ...: one coefficient of HH1 (index 48) in the blocks that have one.
    std::vector<Coefficient> ac = {{.block = 0, .index = 48, .value = 2}};
    for (std::uint32_t m = 1; m < 16U; m += 2U) {
        ac.push_back({.block = m, .index = 48, .value = 1});
    }
    const std::string refused = "refused\n";
    // Two segments of 56 x 40: 35 blocks, 16, 16 and 3 (the last with Part 3, as it is short).
    const auto three = [](bool part3, bool optimum, const Made &tested) {
        std::vector<std::uint8_t> out;
        const std::array<Made, 3> made = {Made{.part3 = part3, .optimum = optimum, .data = {}},
                                          tested,
                                          Made{.part3 = true, .optimum = optimum, .data = {}}};
        for (unsigned s = 0; s < 3U; ++s) {
            ccsds122::HeaderPart1 head;
            head.start_image = s == 0U;
            head.end_image = s == 2U;
            head.segment_count = static_cast<std::uint8_t>(s);
            const std::uint32_t blocks = s == 2U ? 3U : 16U;
            ccsds122::SegmentParams p = hand_params(head, blocks, 56);
            p.write_part3 = made[s].part3;
            p.part3.opt_dc_select = made[s].optimum;
            p.part3.opt_ac_select = made[s].optimum;
            out = joined(out, hand_segment(p, blocks, made[s].data));
        }
        return out;
    };
    const std::string whole = "decoded 35 blocks\n";
    for (const bool is_dc : {true, false}) {
        const std::string which = is_dc ? "DC" : "AC depths";
        const std::vector<Coefficient> &data = is_dc ? dc : ac;
        const Made heuristic{.part3 = false, .optimum = false, .data = data};
        const Made optimum{.part3 = false, .optimum = true, .data = data};
        add(which + ": heuristic without Part 3 after Part 3 said optimum", 40,
            three(true, true, heuristic), refused);
        add(which + ": optimum without Part 3 after Part 3 said heuristic", 40,
            three(true, false, optimum), refused);
        add(which + ": heuristic without Part 3 after Part 3 said heuristic", 40,
            three(true, false, heuristic), whole);
        add(which + ": optimum without Part 3 after Part 3 said optimum", 40,
            three(true, true, optimum), whole);
        add(which + ": heuristic without Part 3, none said before", 40,
            three(false, true, heuristic), whole);
        add(which + ": optimum without Part 3, none said before", 40, three(false, false, optimum),
            whole);
        // The latest Part 3 holds: optimum, then a segment that says heuristic, then none.
        const auto four = [&](const Made &tested) {
            const Made first{.part3 = true, .optimum = true, .data = {}};
            const Made change{.part3 = true, .optimum = false, .data = data};
            const Made last{.part3 = true, .optimum = false, .data = {}};
            return joined(
                joined(joined(segment(0, 4, first), segment(1, 4, change)), segment(2, 4, tested)),
                segment(3, 4, last));
        };
        add(which + ": heuristic without Part 3 after a change to heuristic", 56, four(heuristic),
            "decoded 49 blocks\n");
        add(which + ": optimum without Part 3 after a change to heuristic", 56, four(optimum),
            refused);
    }
}

/// Streams with TransposeImg 1, which the compressor never writes: the pixels of their output are
/// worked out by hand. A coefficient 1 of the HH1 subband at (r, c) of it, all else zero, is the
/// pixel (2r + 1, 2c + 1) of value 1 and nothing else (3.3.2: the even samples stay 0), so that
/// its transpose has that pixel at (2c + 1, 2r + 1).
void add_transposed_cases(gen122::Cases &cases) {
    const auto add = [&cases](const std::string &what, unsigned height,
                              const std::vector<std::uint8_t> &stream, const std::string &text) {
        inputfmt::frame::Input in;
        static_cast<inputfmt::band::Input &>(in) = band_case(32, height, 8, 0, 16, 1, 0);
        in.kind = 3;
        in.stream = stream;
        cases.add_worked(kFrame, "transposed", what, inputfmt::frame::serialize(in), text);
    };
    // In a block, HH1 is the coefficients 48 to 63: 49 is at row 0, column 1 of the 4 x 4 of the
    // block, 57 at row 2, column 1. The blocks of an image of 32 columns are four a row.
    ccsds122::HeaderPart1 only;
    only.start_image = true;
    only.end_image = true;
    // 32 x 24 pixels, 12 blocks: the pixel (1, 11) from the block 1 and (5, 3) from the block 0.
    const std::vector<Coefficient> two = {{.block = 0, .index = 57, .value = 1},
                                          {.block = 1, .index = 49, .value = 1}};
    ccsds122::SegmentParams params = hand_params(only, 12, 32);
    params.write_part4 = true;
    add("two pixels, TransposeImg 0", 24, hand_segment(params, 12, two), "decoded 12 blocks\n");
    params.part4.transpose = true;
    add("two pixels, TransposeImg 1", 24, hand_segment(params, 12, two),
        "decoded 12 blocks, transposed, 2 pixels not 0: (3,5)=1 (11,1)=1\n");

    // 32 x 40 pixels, 20 blocks in segments of 16 and 4: the pixel (1, 11) from the block 1 and
    // (33, 3) from the block 16, the first of the second segment.
    ccsds122::HeaderPart1 head;
    head.start_image = true;
    ccsds122::HeaderPart1 tail;
    tail.end_image = true;
    tail.segment_count = 1;
    const auto two_segments = [](const ccsds122::SegmentParams &opening,
                                 const ccsds122::SegmentParams &closing) {
        return joined(hand_segment(opening, 16, {{.block = 1, .index = 49, .value = 1}}),
                      hand_segment(closing, 4, {{.block = 0, .index = 49, .value = 1}}));
    };
    ccsds122::SegmentParams opening = hand_params(head, 16, 32);
    opening.write_part4 = true;
    opening.part4.transpose = true;
    ccsds122::SegmentParams closing = hand_params(tail, 4, 32);
    closing.write_part4 = true;
    closing.part4.transpose = true;
    const std::string turned = "decoded 20 blocks, transposed, 2 pixels not 0: (3,33)=1 (11,1)=1\n";
    add("two segments, TransposeImg 1 in both", 40, two_segments(opening, closing), turned);
    closing.write_part4 = false;
    add("two segments, Part 4 in the first only", 40, two_segments(opening, closing), turned);
    closing.write_part4 = true;
    closing.part4.transpose = false;
    add("TransposeImg 1, then 0", 40, two_segments(opening, closing), "refused\n");
    opening.write_part4 = false; // the decoder is told that TransposeImg is 0
    add("no Part 4, then TransposeImg 0", 40, two_segments(opening, closing),
        "decoded 20 blocks\n");
    closing.part4.transpose = true;
    add("no Part 4 where TransposeImg is 0, then TransposeImg 1", 40,
        two_segments(opening, closing), "refused\n");
}

void add_frame_cases(gen122::Cases &cases) {
    add_stream_cases(cases);
    add_refused_stream_cases(cases);
    add_selection_cases(cases);
    add_transposed_cases(cases);
    const auto add = [&cases](const std::string &what, inputfmt::frame::Input in, unsigned kind,
                              const std::string &text) {
        in.kind = kind;
        cases.add_worked(kFrame, "worked", what, inputfmt::frame::serialize(in), text);
    };
    inputfmt::frame::Input base;
    static_cast<inputfmt::band::Input &>(base) = band_case(40, 40, 12, 0, 16, 1, 21);
    add("lossless integer round trip", base, 0, "round trip consistent\n");
    base.mode = 1;
    base.is_signed = true;
    add("lossless, parts that repeat only in the first segment, signed", base, 0,
        "round trip consistent\n");
    base.mode = 2;
    base.rate_units = 70;
    add("fixed rate", base, 0, "round trip consistent\n");
    base.mode = 3;
    base.plane = 4;
    base.stage = 2;
    add("quality limited", base, 0, "round trip consistent\n");
    base.mode = 4;
    base.rate_units = 120;
    add("a limit for each segment", base, 0, "round trip consistent\n");
    base.mode = 0;
    base.float_dwt = true;
    add("the float DWT, lossless policy", base, 0, "round trip consistent\n");
    base.mode = 3;
    add("the float DWT, quality limited", base, 0, "round trip consistent\n");
    base.float_dwt = false;
    base.mode = 0;
    add("misuse of the interface is refused as values", base, 4, "misuse refused\n");
    base.float_dwt = true;
    add("misuse of the interface, float DWT", base, 4, "misuse refused\n");
    base.float_dwt = false;
    base.width = 56;
    base.height = 17;
    base.depth = 16;
    base.pattern = 2;
    add("16 bits, extremes", base, 0, "round trip consistent\n");
    add("the reconstruction of coefficients: the examples of 120.1-G-3 4.4", base, 1,
        "-288 -288.5 -735.5 -183\n");
    base.width = 40;
    base.height = 33;
    base.depth = 8;
    base.pattern = 0;
    add("a stream that is cut at many places, whole segments", base, 2, "cut streams consistent\n");
    base.mode = 1;
    add("the same with the parts that repeat in the first segment only", base, 2,
        "cut streams consistent\n");
}

void add_adapter_cases(gen122::Cases &cases) {
    const auto add = [&cases](const std::string &what, unsigned depth, unsigned size_code,
                              bool is_signed, bool big, bool cut, bool bad,
                              const std::string &out) {
        inputfmt::adapters::Input in;
        in.width = 17;
        in.height = 19;
        in.depth = depth;
        in.size_code = size_code;
        in.is_signed = is_signed;
        in.big_endian = big;
        in.cut = cut;
        in.bad_sample = bad;
        in.seed = depth * 7U + size_code;
        cases.add_worked(kAdapters, "worked", what, inputfmt::adapters::serialize(in), out);
    };
    const std::string ok = "raw image consistent\n";
    add("8 bits in one byte", 8, 0, false, false, false, false, ok);
    add("16 bits in two bytes, little endian", 16, 1, false, false, false, false, ok);
    add("16 bits signed in two bytes, big endian", 16, 1, true, true, false, false, ok);
    add("25 bits in four bytes, little endian", 25, 2, false, false, false, false, ok);
    add("25 bits signed in four bytes, big endian", 25, 2, true, true, false, false, ok);
    add("28 bits in four bytes, big endian", 28, 2, false, true, false, false, ok);
    add("12 bits do not fit in a one byte sample", 12, 0, false, false, false, false,
        "refused: layout\n");
    add("a sample of three bytes is not a layout", 8, 3, false, false, false, false,
        "refused: layout\n");
    add("a file one byte short", 16, 1, false, false, true, false, "refused: size\n");
    add("a sample above the range of 10 bits", 10, 1, false, false, false, true,
        "refused: sample\n");
    add("a sample above the range of 7 signed bits", 7, 0, true, false, false, true,
        "refused: sample\n");
    add("8 bits in one byte: every byte is a sample", 8, 0, false, true, false, true, ok);
    add("a sample of four unsigned bytes above the largest int32", 20, 2, false, false, false, true,
        "refused: sample\n");
}

// NOLINTBEGIN(bugprone-easily-swappable-parameters): the fields of the format, in order
inputfmt::extremes::Input extreme_case(unsigned kind, unsigned depth, unsigned pattern,
                                       bool is_signed, unsigned word, std::uint64_t seed) {
    inputfmt::extremes::Input in;
    in.kind = kind;
    in.depth = depth;
    in.pattern = pattern;
    in.is_signed = is_signed;
    in.word_bytes = word;
    in.seed = seed;
    return in;
}
// NOLINTEND(bugprone-easily-swappable-parameters)

void add_extreme_cases(gen122::Cases &cases) {
    const auto quick = [&cases](const std::string &what, const inputfmt::extremes::Input &in) {
        cases.add(kExtremes, "extreme", what, inputfmt::extremes::serialize(in));
    };
    const auto heavy = [&cases](const std::string &what, const inputfmt::extremes::Input &in) {
        cases.add(kHeavy, "extreme", what, inputfmt::extremes::serialize(in));
    };
    quick("sizes: 2^20 columns, the largest height, S = 2^20", extreme_case(7, 0, 0, false, 1, 0));
    quick("sizes: 2^20 columns, the largest height, S = 16", extreme_case(7, 0, 0, false, 2, 0));
    quick("sizes: 17 columns, the largest height less 7 (PadRows 7), S = 2^20",
          extreme_case(7, 1, 1, false, 1, 0));
    quick("sizes: 17 columns, the largest height less 7, S = 16",
          extreme_case(7, 1, 1, false, 2, 0));
    quick("sizes: 2^20 columns and 2^20 rows", extreme_case(7, 2, 0, true, 3, 0));
    quick("17 x 17 with S = 2^20 (one segment of nine blocks), 1 bit",
          extreme_case(3, 0, 2, false, 1, 3));
    quick("17 x 17 with S = 2^20, 25 bits signed, random", extreme_case(3, 2, 0, true, 2, 4));
    quick("integer DWT, 1 bit, checkerboard", extreme_case(4, 0, 2, false, 1, 5));
    quick("integer DWT, 13 bits, ramp", extreme_case(4, 1, 1, false, 3, 6));
    quick("integer DWT, 25 bits unsigned, checkerboard of the extremes",
          extreme_case(4, 2, 2, false, 4, 7));
    quick("integer DWT, 25 bits signed, random", extreme_case(4, 2, 0, true, 8, 8));
    quick("integer DWT, 25 bits signed, constant", extreme_case(4, 2, 3, true, 5, 9));
    quick("float DWT, 1 bit, random", extreme_case(5, 0, 0, false, 1, 10));
    quick("float DWT, 14 bits signed, ramp", extreme_case(5, 1, 1, true, 2, 11));
    quick("float DWT, 27 bits unsigned (the largest), checkerboard of the extremes",
          extreme_case(5, 2, 2, false, 3, 12));
    quick("float DWT, 28 bits signed (the largest), random", extreme_case(5, 2, 0, true, 4, 13));
    heavy("2^20 x 17, 1 bit, checkerboard, S = 16", extreme_case(0, 0, 2, false, 1, 14));
    heavy("2^20 x 17, 25 bits signed, random, S = 16, 4-byte words",
          extreme_case(0, 2, 0, true, 4, 15));
    heavy("2^20 x 17, 13 bits, ramp, one segment of the largest S, 2-byte words",
          extreme_case(1, 1, 1, false, 2, 16));
    heavy("2^20 x 17, 25 bits signed, checkerboard of the extremes, the largest S, 8-byte words",
          extreme_case(1, 2, 2, true, 8, 17));
    heavy("17 x (2^20 + 3), 13 bits, random, S = 16", extreme_case(2, 1, 0, false, 1, 18));
    heavy(
        "40 x 40 filled to the largest SegByteLimit (2^27 bytes), 3-byte words (2^27 - 2^27 mod 3)",
        extreme_case(6, 0, 0, false, 3, 19));
}

} // namespace

int main(int argc, char **argv) {
    gen122::Cases cases;
    add_float_cases(cases);
    add_band_cases(cases);
    add_extreme_cases(cases);
    add_frame_cases(cases);
    add_adapter_cases(cases);
    const gen122::Module module{.title = "Hand-made vectors of the software layer",
                                .program = "ccsds122x0b2_gen_library_samples",
                                .harnesses = {kFloat, kBand, kFrame, kAdapters, kExtremes, kHeavy}};
    return gen122::run_generator_with_expected(module, cases, argc, argv);
}
