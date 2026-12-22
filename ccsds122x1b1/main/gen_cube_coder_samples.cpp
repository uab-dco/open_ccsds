// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the cube coder: the hand-made cases of fuzz_cube_roundtrip,
// fuzz_cube_pot_roundtrip and fuzz_cube_decode. The first two use the input format of
// fuzz/format_cube.hpp (byte 23 as the options of the 2D coder, fuzz/output_cube_coder.hpp); the
// third has the 40 bytes of the parameters followed by a compressed image. A case has no expected
// output of its own unless it says so: the independent reference model of the transform and the
// headers is the oracle that the harness compares the library with. The three cases marked as
// worked by hand have an expected output that was computed from tables 5-1, 5-2, 5-6 and 5-7 of
// the standard (see the comment of each), not taken from the code.
//
// The seeds of fuzz_cube_decode are compressed images made by the library itself (the only source
// of such bytes), cut, damaged or complete. Their sizes are those of the library
// of the day: a change of the 2D coder makes new files (the names are hashes), which is a
// regression snapshot of the bytes and is reviewed as such.
//
// Usage: ccsds122x1b1_gen_cube_coder_samples <sample dir> <inventory file>
// for the repository: ccsds122x1b1/sample ccsds122x1b1/doc/vectors-cube-coder.md
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../../ccsds122x0b2/fuzz/simple_bit_sink.hpp"
#include "../fuzz/output_cube_coder.hpp"
#include "gen_expected.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The cases are tables: rows of plain numbers and text, each one next to what it exercises.
// NOLINTBEGIN(readability-function-size)
namespace {

namespace cube = inputfmt::cube;
namespace cc = testing122x1::cubecoder;
using cube::CubeInput;

constexpr std::uint32_t kIwt = 1;
constexpr std::uint32_t kPot = 2;
constexpr std::uint32_t kAat = 3;

constexpr unsigned kOptDc = 1U;
constexpr unsigned kOptAc = 2U;
constexpr unsigned kFirstOnly = 4U;
constexpr unsigned kWeights = 8U;
constexpr unsigned kFloat = 16U;

/// A small image of three bands.
CubeInput base() {
    CubeInput in;
    in.width = 17;
    in.lines = 17;
    in.bands = 3;
    in.outputs = 3;
    in.depth = 8;
    in.blocks = 16;
    in.word = 1;
    in.user = 0x5A;
    in.setup = 2;
    in.seed = 1;
    return in;
}

/// @param[in] in an input.
/// @param[in] options byte 23.
/// @return the bytes of the case.
std::vector<std::uint8_t> bytes_of(const CubeInput &in, unsigned options) {
    std::vector<std::uint8_t> bytes = cube::serialize(in);
    bytes[23] = static_cast<std::uint8_t>(options);
    return bytes;
}

/// Adds a case to the harness of its transform.
void add_round(gen122x1::Cases &cases, const std::string &folder, const std::string &description,
               const CubeInput &in, unsigned options = 0U) {
    const bool pot_set = in.transform >= kPot;
    cases.add(pot_set ? "fuzz_cube_pot_roundtrip" : "fuzz_cube_roundtrip", folder, description,
              bytes_of(in, options));
}

/// Adds a seed of fuzz_cube_decode: the parameters of the case and the image that the library makes
/// of it, changed by `change`.
///
/// @param[in,out] cases the cases.
/// @param[in] folder the folder.
/// @param[in] description the case.
/// @param[in] in the input.
/// @param[in] options byte 23.
/// @param[in] change what is done to the compressed image (a copy).
template <typename Change>
void add_decode(gen122x1::Cases &cases, const std::string &folder, const std::string &description,
                const CubeInput &in, unsigned options, Change change) {
    const std::vector<std::uint8_t> bytes = bytes_of(in, options);
    const CubeInput parsed = cube::parse(bytes);
    const cc::AatArrays aat = cc::aat_arrays(parsed);
    const ccsds122x1::CubeCoding coding = cc::make_coding(parsed, options & 15U, aat);
    const cc::Encoded encoded = cc::encode(coding, cc::int32_samples(parsed));
    if (!encoded.result) {
        return;
    }
    std::vector<std::uint8_t> stream = encoded.bytes;
    change(stream);
    std::vector<std::uint8_t> seed(bytes.begin(), bytes.begin() + 40);
    seed.insert(seed.end(), stream.begin(), stream.end());
    cases.add("fuzz_cube_decode", folder, description, seed);
}

void add_identity(gen122x1::Cases &cases) {
    CubeInput in = base();
    in.bands = 1;
    in.outputs = 1;
    in.depth = 1;
    add_round(cases, "identity", "one band of 1-bit unsigned samples", in);
    in = base();
    in.depth = 16;
    in.flags = cube::kSigned | cube::kIndependent;
    in.upshift = 5;
    in.word = 8;
    add_round(cases, "identity", "16-bit signed noise, U = 5, W = 8", in);
    in = base();
    in.depth = 16;
    in.flags = cube::kSigned | cube::kExtremeSamples;
    in.upshift = 15;
    in.downshift = 10;
    add_round(cases, "identity", "16-bit signed extremes, U = 15, D = 10 (a lossy chain)", in);
    in = base();
    in.upshift = 6;
    add_round(cases, "identity", "U - D = 6: refused by both", in);
    in = base();
    in.flags = cube::kConstantBands;
    add_round(cases, "identity", "constant bands (the 2D coder codes zero blocks)", in);
    for (const unsigned word : {2U, 3U, 5U, 7U}) {
        in = base();
        in.word = word;
        in.flags = cube::kIndependent;
        add_round(cases, "words", "identity, noise, code words of " + gen::num(word) + " bytes",
                  in);
    }
}

void add_options(gen122x1::Cases &cases) {
    for (const unsigned options :
         {kOptDc, kOptAc, kOptDc | kOptAc, kFirstOnly, kWeights, kFirstOnly | kOptDc | kWeights}) {
        CubeInput in = base();
        in.lines = 100;
        in.width = 17;
        in.depth = 12;
        in.flags = cube::kIndependent;
        in.seed = 7U + options;
        add_round(cases, "options",
                  "identity, 100 lines (several segments), options " + gen::num(options), in,
                  options);
    }
}

void add_collections(gen122x1::Cases &cases) {
    CubeInput in = base();
    in.lines = 176;
    in.depth = 10;
    in.flags = cube::kIndependent;
    add_round(cases, "collections", "identity, 176 lines, S' = 16, R = 3: three collections", in);
    in.setup = 0;
    add_round(cases, "collections", "the same without Setup Metadata", in);
    in.setup = 1;
    in.word = 4;
    add_round(cases, "collections", "the same with Setup Metadata in the first collection, W = 4",
              in);
    in = base();
    in.width = 40;
    in.lines = 80;
    in.blocks = 17;
    in.flags = cube::kRawFactor;
    in.factor = 4; // R = 5
    add_round(cases, "collections", "identity, 40 x 80, S' = 17, R = 5 (equation 92: 85 mod 5)",
              in);
}

void add_iwt(gen122x1::Cases &cases) {
    for (const std::uint64_t bands : {1U, 2U, 3U, 4U, 5U, 8U, 9U, 17U, 33U}) {
        CubeInput in = base();
        in.transform = kIwt;
        in.bands = bands;
        in.outputs = bands;
        in.seed = static_cast<std::uint32_t>(bands);
        in.upshift = static_cast<unsigned>(bands % 3U);
        in.downshift = static_cast<unsigned>(bands % 2U);
        in.flags = cube::kSigned;
        add_round(cases, "iwt", "IWT of " + gen::num(bands) + " bands", in);
    }
    CubeInput in = base();
    in.transform = kIwt;
    in.bands = 6;
    in.outputs = 6;
    in.depth = 16;
    in.upshift = 5;
    in.flags = cube::kSigned | cube::kExtremeSamples;
    add_round(cases, "iwt", "IWT, 16-bit signed extremes, U = 5", in);
}

void add_pot(gen122x1::Cases &cases) {
    for (const std::uint64_t bands : {1U, 2U, 3U, 5U, 8U}) {
        CubeInput in = base();
        in.transform = kPot;
        in.bands = bands;
        in.outputs = bands;
        in.region_height = 4;
        in.omega = 9U + static_cast<unsigned>(bands % 8U);
        in.seed = static_cast<std::uint32_t>(bands);
        in.flags = cube::kSigned;
        add_round(cases, "pot", "POT of " + gen::num(bands) + " bands, F = 4", in);
    }
    CubeInput in = base();
    in.transform = kPot;
    in.lines = 176;
    in.bands = 4;
    in.outputs = 4;
    in.region_height = 4;
    in.flags = cube::kStable;
    in.seed = 3;
    add_round(cases, "pot", "stable flips across collections: K = 32, K' = 12, three bands", in);
    in.flags = cube::kStable | cube::kSigned;
    in.upshift = 3;
    in.downshift = 2;
    in.word = 3;
    in.setup = 1;
    add_round(cases, "pot", "the same, signed, U = 3, D = 2, W = 3, Setup Metadata first only", in);
    in.region_height = 32;
    in.flags = cube::kIndependent;
    add_round(cases, "pot", "F = 32 (equation 93), noise, U = 3, D = 2", in, kOptDc);
    in = base();
    in.transform = kPot;
    in.bands = 3;
    in.outputs = 3;
    in.flags = cube::kConstantBands | cube::kStable;
    add_round(cases, "pot", "constant bands: zero variance and covariance", in);
}

void add_aat(gen122x1::Cases &cases) {
    CubeInput in = base();
    in.transform = kAat;
    in.bands = 3;
    in.outputs = 2;
    in.region_height = 4;
    in.psi = 3;
    in.seed = 5;
    add_round(cases, "aat", "AAT of 3 bands to 2, F = 4, generated Q and V, Psi = 3", in);
    in.share = 8;
    add_round(cases, "aat", "the same with one Q and V for the whole image (Repeat)", in);
    in.share = 1;
    in.lines = 100;
    add_round(cases, "aat", "pairs of regions share Q and V, 100 lines", in);
    in.flags = cube::kExtremeElements;
    add_round(cases, "aat", "extreme elements of Q and V", in);
    in = base();
    in.transform = kAat;
    in.bands = 4;
    in.outputs = 4;
    in.psi = 31;
    in.region_height = 32;
    add_round(cases, "aat", "AAT 4 x 4, Psi = 31, F = 32", in);
}

/// The hand-worked cases: the headers of tiny cubes.
void add_worked(gen122x1::Cases &cases) {
    // Table 5-1: User-Defined Data 0x5A; Segments per Band 1 (R' of equation 91: 9 blocks of 17 x
    // 17 in one segment of S' = 16, R = 3); First, Last and Setup flags 1, reserved 00000: 5a 00 01
    // e0. Table 5-2: NTZ 1; U 0, D 0; unsigned, reserved 000, depth 8 (1000): 08; W 1 (001),
    // reserved 000, identity 00: 20. No padding: 9 bytes, a multiple of W = 1.
    CubeInput in = base();
    in.bands = 1;
    in.outputs = 1;
    cases.add_worked("fuzz_cube_roundtrip", "worked", "identity, one band, 17 x 17, 8 bits, W = 1",
                     bytes_of(in, 0U),
                     "transform 0 collections 1 bands 1 compared\n"
                     "header 0: 9 bytes: 5a 00 01 e0 00 01 00 08 20\n");
    // Table 5-2 with NTZ 3 (00 03), U 2 and D 1 (21), signed, reserved, depth 12 (1100): 8c; W 2
    // (010), reserved, IWT 01: 41. The 9 bytes are padded to a multiple of 2 with one zero byte.
    in = base();
    in.transform = kIwt;
    in.depth = 12;
    in.flags = cube::kSigned;
    in.upshift = 2;
    in.downshift = 1;
    in.word = 2;
    cases.add_worked("fuzz_cube_roundtrip", "worked",
                     "IWT of 3 bands, signed 12 bits, U = 2, D = 1, W = 2", bytes_of(in, 0U),
                     "transform 1 collections 1 bands 3 compared\n"
                     "header 0: 10 bytes: 5a 00 01 e0 00 03 21 8c 41 00\n");
    // AAT, 2 bands to 2, Q the identity and V zero, Psi 0, F = 32 (code 5), one region (K' = 1 by
    // equation 96, Repeat 1). Table 5-6: 0001, 101 00000 = a0, 0002, 1 0000000 = 80. Table 5-7: V
    // takes 1 bit (00 00001 -> 01), Q takes 2 bits (00 00010 -> 02); V = 0 0, Q = 01 00 00 01:
    // 0001 0000 01 and 6 bits of padding: 10 40. 19 bytes.
    in = base();
    in.transform = kAat;
    in.bands = 2;
    in.outputs = 2;
    in.region_height = 32;
    in.literal = true;
    for (std::int64_t i = 0; i < std::int64_t{17} * 17 * 2; ++i) {
        in.samples.push_back((i * 7) % 256);
    }
    in.groups.push_back(cube::Elements{.v = {0, 0}, .q = {1, 0, 0, 1}});
    in.share = 8;
    cases.add_worked(
        "fuzz_cube_pot_roundtrip", "worked", "AAT, identity matrix, Psi 0, F = 32, one region",
        bytes_of(in, 0U),
        "transform 3 collections 1 bands 2 compared\n"
        "header 0: 19 bytes: 5a 00 01 e0 00 02 00 08 23 00 01 a0 00 02 80 01 02 10 40\n");
}

void add_decode_seeds(gen122x1::Cases &cases) {
    const auto keep = [](std::vector<std::uint8_t> &) {};
    CubeInput id = base();
    id.lines = 100;
    id.depth = 12;
    id.flags = cube::kIndependent;
    add_decode(cases, "valid", "identity, noise, several segments", id, 0U, keep);
    add_decode(cases, "valid", "the same with Parts 2 and 4 in the first segment only", id,
               kFirstOnly, keep);
    CubeInput iwt = base();
    iwt.transform = kIwt;
    iwt.bands = 5;
    iwt.outputs = 5;
    iwt.lines = 176;
    iwt.setup = 1;
    add_decode(cases, "valid", "IWT of 5 bands, three collections", iwt, kOptAc, keep);
    CubeInput pot = base();
    pot.transform = kPot;
    pot.lines = 176;
    pot.bands = 4;
    pot.outputs = 4;
    pot.region_height = 4;
    pot.flags = cube::kStable | cube::kSigned;
    add_decode(cases, "valid", "POT, stable flips, three collections", pot, 0U, keep);
    CubeInput aat = base();
    aat.transform = kAat;
    aat.bands = 3;
    aat.outputs = 2;
    aat.region_height = 4;
    add_decode(cases, "valid", "AAT 3 to 2", aat, 0U, keep);
    add_decode(cases, "float", "identity coded with the integer DWT, decoded as float", id, kFloat,
               keep);
    add_decode(cases, "cut", "POT image cut in the middle", pot, 0U,
               [](std::vector<std::uint8_t> &s) { s.resize(s.size() / 2); });
    add_decode(cases, "cut", "POT image cut after 3 bytes (inside the Mandatory Metadata)", pot, 0U,
               [](std::vector<std::uint8_t> &s) { s.resize(3); });
    add_decode(cases, "cut", "IWT image cut inside the second collection", iwt, kOptAc,
               [](std::vector<std::uint8_t> &s) { s.resize(s.size() * 2 / 3); });
    add_decode(cases, "cut", "an empty stream", id, 0U,
               [](std::vector<std::uint8_t> &s) { s.clear(); });
    add_decode(cases, "damaged", "the Segments per Band field changed", iwt, 0U,
               [](std::vector<std::uint8_t> &s) { s[2] ^= 4U; });
    add_decode(cases, "damaged", "a reserved bit of the Mandatory Metadata set", pot, 0U,
               [](std::vector<std::uint8_t> &s) { s[3] |= 1U; });
    add_decode(cases, "damaged", "the Setup Metadata says another bit depth", id, 0U,
               [](std::vector<std::uint8_t> &s) { s[7] ^= 1U; });
    add_decode(cases, "damaged", "a bit of the first segment header", id, 0U,
               [](std::vector<std::uint8_t> &s) { s[9] ^= 0x80U; });
    add_decode(cases, "damaged", "a bit of the middle of the data of the POT image", pot, 0U,
               [](std::vector<std::uint8_t> &s) { s[s.size() / 2] ^= 0x10U; });
    add_decode(cases, "damaged", "bytes appended after the last collection", id, 0U,
               [](std::vector<std::uint8_t> &s) { s.insert(s.end(), {1, 2, 3, 4, 5}); });
    add_decode(cases, "damaged", "a byte of the side information of the POT header inverted", pot,
               0U, [](std::vector<std::uint8_t> &s) { s[9 + 3 + 6] ^= 0xFFU; });
}

/// A literal AAT input with small elements, so that T-down fits the 2D coder.
///
/// @param[in] share regions in groups of 2^share.
/// @param[in] lines NY.
/// @param[in] seed the seed of the elements.
/// @param[in] width NX.
/// @return the input.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the share, the lines and the seed
CubeInput small_aat(unsigned share, std::uint64_t lines, std::uint32_t seed,
                    std::uint64_t width = 17) {
    CubeInput in = base();
    in.width = width;
    in.transform = kAat;
    in.bands = 3;
    in.outputs = 2;
    in.lines = lines;
    in.region_height = 4;
    in.psi = 2;
    in.share = share;
    in.literal = true;
    cube::Random random(seed);
    for (std::uint64_t i = 0; i < in.width * in.lines * in.bands; ++i) {
        in.samples.push_back(static_cast<std::int64_t>(random.below(256)));
    }
    const std::uint64_t regions = (lines + 3U) / 4U;
    const std::uint64_t groups = (regions + (std::uint64_t{1} << share) - 1U) >> share;
    for (std::uint64_t g = 0; g < groups; ++g) {
        cube::Elements e;
        for (int i = 0; i < 3; ++i) {
            e.v.push_back(static_cast<std::int64_t>(random.below(17)) - 8);
        }
        for (int i = 0; i < 6; ++i) {
            e.q.push_back(static_cast<std::int64_t>(random.below(33)) - 16);
        }
        in.groups.push_back(e);
    }
    return in;
}

void add_small_aat(gen122x1::Cases &cases) {
    add_round(cases, "aat",
              "AAT with small elements, a Q and V per region, 176 lines (three collections)",
              small_aat(0, 176, 1));
    add_round(cases, "aat", "AAT with small elements, regions in groups of 8",
              small_aat(3, 176, 2));
    add_round(cases, "aat", "AAT with small elements, one Q and V for the whole image (Repeat)",
              small_aat(8, 176, 3));
    add_round(cases, "aat", "AAT with small elements, groups of 2, 100 lines",
              small_aat(1, 100, 4));
    CubeInput two = small_aat(0, 17, 6);
    two.region_height = 16;
    two.groups.resize(2);
    two.groups[1] = two.groups[0];
    two.groups[1].q.back() += 1;
    add_round(cases, "aat", "two regions in one collection with the same V and another Q", two);
}

using Stream = std::vector<std::uint8_t>;

/// @param[in] in an input.
/// @param[in] options byte 23.
/// @return the image that the library makes of it.
cc::Encoded encoded_of(const CubeInput &in, unsigned options = 0U) {
    const CubeInput parsed = cube::parse(bytes_of(in, options));
    const cc::AatArrays aat = cc::aat_arrays(parsed);
    const ccsds122x1::CubeCoding coding = cc::make_coding(parsed, options & 15U, aat);
    cc::Encoded encoded = cc::encode(coding, cc::int32_samples(parsed));
    if (!encoded.result) {
        std::abort();
    }
    return encoded;
}

/// The first 12 bytes of a segment header of one segment per band (parts 1A, 1B, 2 and 3) come
/// before Part 4, which every segment has alike.
constexpr std::size_t kBeforePart4 = 12;

/// @param[in] image a compressed image of one segment of each band in one collection, every header
/// with every part.
/// @return where the Part 4 of each segment starts.
std::vector<std::size_t> parts4_of(const cc::Encoded &image) {
    const Stream &bytes = image.bytes;
    const std::size_t first = image.collections[0].header_bytes + kBeforePart4;
    std::vector<std::size_t> found;
    for (std::size_t at = first; at + 8U <= bytes.size(); ++at) {
        if (std::equal(bytes.begin() + static_cast<std::ptrdiff_t>(first),
                       bytes.begin() + static_cast<std::ptrdiff_t>(first + 8U),
                       bytes.begin() + static_cast<std::ptrdiff_t>(at))) {
            found.push_back(at);
        }
    }
    if (found.size() < 2U) {
        std::abort();
    }
    return found;
}

/// @param[in] first an image of several collections.
/// @param[in] rest another one of the same geometry.
/// @return the first collection of `first` and the others of `rest`.
Stream spliced(const cc::Encoded &first, const cc::Encoded &rest) {
    Stream out(first.bytes.begin(),
               first.bytes.begin() + static_cast<std::ptrdiff_t>(first.collections.at(1).offset));
    out.insert(out.end(),
               rest.bytes.begin() + static_cast<std::ptrdiff_t>(rest.collections.at(1).offset),
               rest.bytes.end());
    return out;
}

/// @param[in] segment the coefficients of a band of one segment of 16 blocks.
/// @param[in] part3 whether the header carries Part 3.
/// @param[in] optimum OptDCSelect and OptACSelect, when it does.
/// @param[in] plane_stop BitPlaneStop; the header carries Part 2 when it is not 0.
/// @return the segment, coded with the integer DWT, one-byte words, no stop but that one and no
/// limit, with Part 1 only besides; with the heuristic selection when it has no Part 3.
Stream hand_band_segment(const ccsds122::SegmentBuffer &segment, bool part3, bool optimum,
                         unsigned plane_stop = 0U) {
    ccsds122::SegmentParams params;
    params.part1.start_image = true;
    params.part1.end_image = true;
    params.part2.seg_byte_limit = ccsds122::largest_byte_limit(1);
    params.part2.stage_stop = 3;
    params.part2.bit_plane_stop = static_cast<std::uint8_t>(plane_stop);
    params.write_part2 = plane_stop != 0U;
    params.part3.segment_blocks = 16U;
    params.part3.opt_dc_select = optimum;
    params.part3.opt_ac_select = optimum;
    params.write_part3 = part3;
    params.part4.image_width = 32U;
    params.part4.pixel_bit_depth = 8;
    params.part4.signed_pixels = true;
    params.part4.integer_dwt = true;
    params.part4.code_word_bytes = 1;
    std::vector<ccsds122::BlockHistory> history(16U);
    testing122::SimpleBitSink sink;
    ccsds122::SegmentResult result;
    if (ccsds122::encode_segment(params, segment, {history.data(), history.size()}, sink, result) !=
        ccsds122::Status::Ok) {
        std::abort();
    }
    return sink.bytes();
}

/// The cases of fuzz_cube_decode with an expected output: images that no compressor of the
/// parameters can produce, and some that one can. The streams are made of those of the library;
/// what the decoder has to say is worked out from the clauses.
void add_strict_cases(gen122x1::Cases &cases) {
    const auto add = [&cases](const std::string &what, const CubeInput &in, const Stream &stream,
                              const std::string &text) {
        const Stream head = bytes_of(in, 0U);
        Stream seed(head.begin(), head.begin() + 40);
        seed.insert(seed.end(), stream.begin(), stream.end());
        cases.add_worked("fuzz_cube_decode", "strict", what, seed, text);
    };
    const std::string refused = "refused: error 3\n";

    CubeInput id = base();
    id.flags = cube::kIndependent;
    const cc::Encoded plain = encoded_of(id);
    const std::string whole = "decoded: collections 1 complete, coded again\n";
    add("an image of three bands", id, plain.bytes, whole);
    Stream stream = plain.bytes;
    stream.insert(stream.end(), plain.bytes.begin(), plain.bytes.end());
    add("two images, one after the other", id, stream, whole);
    stream = plain.bytes;
    stream.insert(stream.end(), {1, 2, 3, 4, 5});
    add("bytes after the image that start no image", id, stream, refused);
    stream = plain.bytes;
    stream.insert(stream.end(), {0x5A, 0x00, 0x01, 0x40}); // table 5-1: First Collection 0
    add("after the image, the Mandatory Metadata of a collection that is not the first", id, stream,
        refused);

    // Part 4 of the second band (122.1 5.3.2 g, h, i): TransposeImg is bit 28, CodeWordLength
    // bits 29 to 31, CustomWtFlag bit 32.
    const std::vector<std::size_t> parts = parts4_of(plain);
    stream = plain.bytes;
    stream[parts[1] + 3U] |= 0x08U;
    add("TransposeImg 1 in a segment", id, stream, refused);
    stream = plain.bytes;
    stream[parts.back() + 3U] ^= 0x02U; // W = 1 (field 000) written as 2 (field 010)
    add("a CodeWordLength that is not the word of the collection", id, stream, refused);

    // CustomWtFlag 1 and the standard weights of the integer DWT (0 1 1 1 2 2 2 3 3 3), which the
    // second band alone declares.
    stream = plain.bytes;
    stream[parts[1] + 4U] = 0x8AU;
    stream[parts[1] + 5U] = 0xD5U;
    stream[parts[1] + 6U] = 0xF8U;
    add("custom weights in the second band only", id, stream, refused);

    // Custom weights in every band, then the low bit of the first exponent (bit 34 of Part 4) of
    // the second band inverted.
    const cc::Encoded weighted = encoded_of(id, kWeights);
    add("custom weights in every band", id, weighted.bytes, whole);
    stream = weighted.bytes;
    stream[parts4_of(weighted)[1] + 4U] ^= 0x20U;
    add("another weight in the second band", id, stream, refused);

    // PixelBitDepth 7 in every segment (the first byte of Part 4: ExtendedPixelBitDepthFlag is
    // bit 2, the depth bits 4 to 7) of bands of the constant 200, which needs 8 bits (5.3.2 e 1).
    CubeInput bright = base();
    bright.literal = true;
    bright.samples.assign(static_cast<std::size_t>(17 * 17 * 3), 200);
    const cc::Encoded light = encoded_of(bright);
    stream = light.bytes;
    for (const std::size_t at : parts4_of(light)) {
        stream[at] = static_cast<std::uint8_t>((stream[at] & 0xD0U) | 0x07U);
    }
    add("a PixelBitDepth below the bit depth of the bands", bright, stream, refused);

    // A segment header that is cut: the first of the second band has StartImgFlag 1.
    const std::size_t second = parts[1] - kBeforePart4;
    stream.assign(plain.bytes.begin(),
                  plain.bytes.begin() + static_cast<std::ptrdiff_t>(second + 1U));
    add("cut after one byte of the header of the second band", id, stream,
        "decoded: collections 1 partial\n");
    stream.back() = 0x00U;
    add("one byte that no header of the second band starts with", id, stream, refused);

    // Constant bands: every difference of the DC coefficients is 0, so that both methods of
    // selection give the same data, and only the flags of the headers differ between bands
    // (5.3.2 b). OptDCSelect is bit 20 of Part 3, which comes before Part 4.
    CubeInput flat = base();
    flat.flags = cube::kConstantBands;
    const cc::Encoded constant = encoded_of(flat);
    stream = constant.bytes;
    stream[parts4_of(constant)[1] - 1U] |= 0x08U;
    add("OptDCSelect 1 in the second band only", flat, stream, refused);

    // Segments without Part 3 are held to what another band has said (5.3.2 b, c). Three bands of
    // 32 x 32, so one segment of S = 16 blocks each, made by hand after the collection header. The
    // second band's quantized DC are 1, 0, -1, -2, -1, ...: fifteen mapped differences of 1, so
    // that the heuristic selects k = 0 and the optimum method the uncoded option (4.3.2.13 a).
    CubeInput signed_bands = id;
    signed_bands.width = 32;
    signed_bands.lines = 32;
    signed_bands.flags |= cube::kSigned;
    const cc::Encoded framed = encoded_of(signed_bands);
    const auto bands = [&framed](bool part3, bool optimum) {
        Stream out(framed.bytes.begin(),
                   framed.bytes.begin() +
                       static_cast<std::ptrdiff_t>(framed.collections.at(0).header_bytes));
        for (unsigned band = 0; band < 3U; ++band) {
            std::vector<std::int32_t> storage(ccsds122::segment_buffer_size(16U), 0);
            const ccsds122::SegmentBuffer segment({storage.data(), storage.size()}, 16U);
            if (band == 1U) {
                segment.coefficient(0U, 0U) = 8;
                for (std::uint32_t m = 2; m < 16U; ++m) {
                    segment.coefficient(m, 0U) = m % 2U == 0U ? -8 : -16;
                }
            }
            const Stream coded =
                hand_band_segment(segment, part3 && band == 0U, band == 0U && optimum);
            out.insert(out.end(), coded.begin(), coded.end());
        }
        return out;
    };
    add("heuristic in a band without Part 3 after a band that says optimum", signed_bands,
        bands(true, true), refused);
    add("heuristic in a band without Part 3 after a band that says heuristic", signed_bands,
        bands(true, false), whole);
    add("heuristic in a band without Part 3, no band says the method", signed_bands,
        bands(false, false), whole);

    // Every band stops after bit plane 3 (BitPlaneStop 3), and the first has an AC coefficient of
    // 16 in HL3 (weight 2^2 or less), whose bits below plane 3 are not all zero by the weight:
    // every segment is read whole and not every bit is known.
    Stream lossy(framed.bytes.begin(),
                 framed.bytes.begin() +
                     static_cast<std::ptrdiff_t>(framed.collections.at(0).header_bytes));
    for (unsigned band = 0; band < 3U; ++band) {
        std::vector<std::int32_t> storage(ccsds122::segment_buffer_size(16U), 0);
        const ccsds122::SegmentBuffer segment({storage.data(), storage.size()}, 16U);
        segment.coefficient(0U, 1U) = band == 0U ? 16 : 0;
        const Stream coded = hand_band_segment(segment, false, false, 3U);
        lossy.insert(lossy.end(), coded.begin(), coded.end());
    }
    add("a stop at bit plane 3: complete and not exact", signed_bands, lossy, whole);

    // Values that no input gives, in an image that decodes exactly: coded with U = 0 and no Setup
    // Metadata, and decoded with U = 1, samples that are odd are not 2 times a sample. The
    // PixelBitDepth of the headers, 8, is allowed below the 9 of U = 1 (5.3.2 e).
    CubeInput shifted = id;
    shifted.setup = 0;
    const cc::Encoded unshifted = encoded_of(shifted);
    shifted.upshift = 1;
    add("an exact decoding that is not 2^U times samples", shifted, unshifted.bytes, refused);
    CubeInput even = base();
    even.bands = 1;
    even.outputs = 1;
    even.setup = 0;
    even.literal = true;
    for (std::int64_t i = 0; i < std::int64_t{17} * 17; ++i) {
        even.samples.push_back((2 * i * 5) % 256);
    }
    const cc::Encoded doubled = encoded_of(even);
    even.upshift = 1;
    add("even samples coded with U = 0, decoded with U = 1", even, doubled.bytes, whole);

    // The parameters that are fixed for an image, in three collections: the second and the third
    // from an image of the same samples with another value.
    CubeInput pot = base();
    pot.width = 24; // no padding columns, which mixed data would not repeat
    pot.transform = kPot;
    pot.lines = 176;
    pot.bands = 4;
    pot.outputs = 4;
    pot.region_height = 4;
    pot.flags = cube::kSigned;
    pot.downshift = 1; // not exact: nothing else tells
    CubeInput omega = pot;
    omega.omega = 10;
    add("another Omega after the first collection", pot,
        spliced(encoded_of(pot), encoded_of(omega)), refused);
    // The POT side information of the first collection starts after 4 bytes of Mandatory and 5 of
    // Setup Metadata, with the 16 bits of Number of Regions (5.4.4.3.2: K or K').
    stream = encoded_of(pot).bytes;
    stream[10] -= 1U;
    add("one region fewer than the collection has", pot, stream, refused);
    CubeInput stable = pot;
    stable.flags |= cube::kStable;
    add("another flip mode after the first collection", pot,
        spliced(encoded_of(pot), encoded_of(stable)), refused);
    const CubeInput aat = small_aat(8, 176, 3, 24);
    CubeInput scaled = aat;
    scaled.psi = 3;
    add("another Psi after the first collection", aat, spliced(encoded_of(aat), encoded_of(scaled)),
        refused);

    // Repeat 0 with the same Q and V for every region (table 5-6): two regions whose Q differ in
    // the lowest bit of the last element, and that bit inverted. The bit is the later of the two
    // that two such images, differing in bit 0 and in bit 1, have different.
    CubeInput two = small_aat(0, 17, 5);
    two.region_height = 16;
    two.groups.resize(2);
    two.groups[0].q.front() = 16;
    two.groups[0].q.back() = 4;
    two.groups[1] = two.groups[0];
    two.groups[1].q.back() = 5;
    CubeInput other = two;
    other.groups[1].q.back() = 6;
    const cc::Encoded one_bit = encoded_of(two);
    const cc::Encoded next_bit = encoded_of(other);
    std::size_t last = 0;
    for (std::size_t bit = 0; bit < 8U * one_bit.collections[0].header_bytes; ++bit) {
        const unsigned difference = one_bit.bytes[bit / 8U] ^ next_bit.bytes[bit / 8U];
        if ((difference & (0x80U >> (bit % 8U))) != 0U) {
            last = bit;
        }
    }
    stream = one_bit.bytes;
    stream[last / 8U] ^= static_cast<std::uint8_t>(0x80U >> (last % 8U));
    add("two regions with their own Q and V", two, one_bit.bytes,
        "decoded: collections 1 complete\n");
    add("Repeat 0 and two regions with the same Q and V", two, stream, refused);
    stream = one_bit.bytes;
    stream[10] = 3U; // Number of Regions (5.4.4.4.2) of the AAT side information, 2 before
    add("Repeat 0 and one region more than the collection has", two, stream, refused);
}

/// The cases of fuzz_cube_refusals: every kind on four images with several collections.
void add_refusals(gen122x1::Cases &cases) {
    CubeInput id = base();
    id.lines = 176;
    id.flags = cube::kIndependent;
    CubeInput iwt = id;
    iwt.transform = kIwt;
    iwt.bands = 5;
    iwt.outputs = 5;
    CubeInput pot = base();
    pot.transform = kPot;
    pot.lines = 176;
    pot.bands = 4;
    pot.outputs = 4;
    pot.region_height = 4;
    pot.flags = cube::kStable | cube::kSigned;
    const CubeInput aat = small_aat(1, 176, 9); // only its 40 bytes are used: the elements are zero
    struct Image {
        std::string name;
        CubeInput in;
        unsigned options = 0U;
    };
    const std::vector<Image> images = {{.name = "identity", .in = id},
                                       {.name = "IWT", .in = iwt},
                                       {.name = "POT", .in = pot},
                                       {.name = "AAT", .in = aat},
                                       {.name = "float DWT", .in = id, .options = kFloat}};
    for (const auto &[name, in, options] : images) {
        for (std::uint8_t kind = 0; kind < 16U; ++kind) {
            std::vector<std::uint8_t> bytes = bytes_of(in, options);
            bytes.resize(40);
            bytes.push_back(kind);
            cases.add("fuzz_cube_refusals", "refusals",
                      name + ", three collections, case " + gen::num(kind), bytes);
        }
    }
}

} // namespace
// NOLINTEND(readability-function-size)

int main(int argc, char **argv) {
    gen122x1::Cases cases;
    add_worked(cases);
    add_identity(cases);
    add_options(cases);
    add_collections(cases);
    add_iwt(cases);
    add_pot(cases);
    add_aat(cases);
    add_small_aat(cases);
    add_decode_seeds(cases);
    add_strict_cases(cases);
    add_refusals(cases);
    const gen122x1::Module module{.title = "Hand-made cases of the cube coder",
                                  .program = "ccsds122x1b1_gen_cube_coder_samples",
                                  .harnesses = {"fuzz_cube_roundtrip", "fuzz_cube_pot_roundtrip",
                                                "fuzz_cube_decode", "fuzz_cube_refusals"}};
    return gen122x1::run_generator_with_expected(module, cases, argc, argv);
}
