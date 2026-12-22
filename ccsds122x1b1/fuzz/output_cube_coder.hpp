// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// The output that fuzz_cube_roundtrip, fuzz_cube_pot_roundtrip and fuzz_cube_decode define for an
// input: the cube coder of the library (src/cube_encoder.hpp, cube_decoder.hpp: spectral
// transform, the 2D coder of 122.0 on every band, the collections) run on a small cube, compared
// with the independent reference model of the transform and of the headers (reference/), and
// round trips. Input format: format_cube.hpp (the parameters of bytes 0 to 39 and the samples),
// with byte 23, reserved there, as the options of the 2D coder:
//   bit 0: OptDCSelect   bit 1: OptACSelect   bit 2: Parts 2 and 4 only in the first segment of
//   a band   bit 3: custom weights (a few exponents from the seed)   bit 4 (fuzz_cube_decode):
//   the float DWT
// Every difference is a failure: the program ends and prints what differs.
#ifndef CCSDS122X1B1_FUZZ_OUTPUT_CUBE_CODER_HPP
#define CCSDS122X1B1_FUZZ_OUTPUT_CUBE_CODER_HPP

#include <ccsds122x1b1/cube_decoder.hpp>
#include <ccsds122x1b1/cube_encoder.hpp>

#include "output_cube.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <limits>
#include <span>
#include <string>
#include <vector>

namespace testing122x1 {
namespace cubecoder {

namespace lib = ::ccsds122x1;
using cubecmp::CubeInput;
using cubecmp::Report;
namespace ref = reference;

/// The arrays of a CubeMemory, owned.
struct Arena {
    std::vector<std::int32_t> bands;
    std::vector<std::int32_t> work32;
    std::vector<std::int64_t> work64;
    std::vector<lib::PotOperation> operations;
    std::vector<std::uint32_t> slots;
    std::vector<std::uint32_t> plan_scratch;
    std::vector<std::uint32_t> detail_index;
    std::vector<std::int64_t> means;
    std::vector<std::int32_t> pot_b;
    std::vector<std::int32_t> pot_c;
    std::vector<std::uint8_t> flip;
    std::vector<std::uint8_t> last_flips;
    std::vector<std::int32_t> aat_v;
    std::vector<std::int32_t> aat_q;
    std::vector<ccsds122::SegmentInfo> table;
    std::vector<lib::CollectionInfo> collections;
    std::vector<std::size_t> band_offsets;
    std::vector<std::uint8_t> stage;
    std::vector<lib::BandState> band_states;
    std::vector<std::int32_t> coefficients;
    std::vector<std::int32_t> scratch;
    std::vector<std::int32_t> segment;
    std::vector<ccsds122::BlockHistory> history;
    std::vector<ccsds122::DecodeBlockState> blocks;
    std::vector<std::uint8_t> unknown;
    std::vector<double> real;
    std::vector<double> real_work;

    /// @param[in] s the sizes of a coding.
    /// @param[in] stage_bytes the size of the staging area of the encoder.
    Arena(const lib::CubeSizes &s, std::size_t stage_bytes)
        : bands(s.bands), work32(s.work32), work64(s.work64), operations(s.pot_operations),
          slots(s.pot_bands), plan_scratch(2U * s.pot_bands), detail_index(s.pot_bands),
          means(s.pot_means), pot_b(s.pot_pairs), pot_c(s.pot_pairs), flip(s.pot_pairs),
          last_flips(s.pot_operations), aat_v(s.aat_v), aat_q(s.aat_q), table(s.table),
          collections(s.collections), band_offsets(s.band_offsets), stage(stage_bytes),
          band_states(s.band_states), coefficients(s.coefficients), scratch(s.band.scratch),
          segment(s.band.segment), history(s.band.blocks), blocks(s.band.blocks),
          unknown(s.band.segment), real(s.real), real_work(s.band.real_work) {}

    /// @return the memory, as views of the arrays.
    [[nodiscard]] lib::CubeMemory memory() {
        lib::CubeMemory m;
        m.bands = bands;
        m.work32 = work32;
        m.work64 = work64;
        m.pot = lib::PotMemory{.operations = operations,
                               .slots = slots,
                               .plan_scratch = plan_scratch,
                               .detail_index = detail_index,
                               .means = means,
                               .b = pot_b,
                               .c = pot_c,
                               .flip = flip,
                               .last_flips = last_flips};
        m.aat_v = aat_v;
        m.aat_q = aat_q;
        m.table = table;
        m.collections = collections;
        m.band_offsets = band_offsets;
        m.stage = stage;
        m.band_states = band_states;
        m.band.coefficients = coefficients;
        m.band.scratch = scratch;
        m.band.segment = segment;
        m.band.history = history;
        m.band.blocks = blocks;
        m.band.unknown = unknown;
        m.band.real = real;
        m.band.real_work = real_work;
        return m;
    }
};

/// The Q and V of the groups of an input, as the library takes them.
struct AatArrays {
    std::vector<std::int32_t> q;
    std::vector<std::int32_t> v;
};

/// @param[in] in the input.
/// @return its Q and V.
[[nodiscard]] inline AatArrays aat_arrays(const CubeInput &in) {
    AatArrays out;
    for (const inputfmt::cube::Elements &e : in.groups) {
        for (const std::int64_t value : e.v) {
            out.v.push_back(static_cast<std::int32_t>(value));
        }
        for (const std::int64_t value : e.q) {
            out.q.push_back(static_cast<std::int32_t>(value));
        }
    }
    return out;
}

/// @param[in] in the input.
/// @param[in] options byte 23 of the input.
/// @param[in] aat its Q and V.
/// @return the coding of the library for the input.
[[nodiscard]] inline lib::CubeCoding make_coding(const CubeInput &in, unsigned options,
                                                 const AatArrays &aat) {
    lib::CubeCoding coding;
    coding.cube = corecube::core_params(in);
    coding.band = lib::lossless_band_coding(in.word);
    coding.band.opt_dc_select = (options & 1U) != 0U;
    coding.band.opt_ac_select = (options & 2U) != 0U;
    coding.band.parts_in_first_segment_only = (options & 4U) != 0U;
    coding.band.integer_dwt = (options & 16U) == 0U;
    if ((options & 8U) != 0U) {
        coding.band.custom_weights = true;
        for (std::size_t i = 0; i < coding.band.weights.exponent.size(); ++i) {
            coding.band.weights.exponent[i] = static_cast<std::uint8_t>((in.seed >> i) % 4U);
        }
    }
    coding.omega = in.omega;
    coding.flip_mode = in.stable() ? lib::FlipMode::Stable : lib::FlipMode::Bypass;
    coding.psi = in.psi;
    coding.aat.q = aat.q;
    coding.aat.v = aat.v;
    coding.aat.share = in.share;
    coding.setup = in.setup == 0U   ? lib::SetupMetadataPolicy::Never
                   : in.setup == 1U ? lib::SetupMetadataPolicy::FirstOnly
                                    : lib::SetupMetadataPolicy::Always;
    coding.user_data = static_cast<std::uint8_t>(in.user);
    return coding;
}

/// @param[in] coding a valid coding.
/// @return a size for the staging area and the output that no cube of these parameters can
/// exceed in the tests (a generous bound, not a guarantee).
[[nodiscard]] inline std::size_t stage_bound(const lib::CubeCoding &coding) {
    const lib::CubeParams &p = coding.cube;
    return (std::size_t{p.width} * p.height * p.transformed_bands * 8U) + 65536U;
}

/// @param[in] coding a valid coding.
/// @return a bound on the output: the staging bound plus the headers.
[[nodiscard]] inline std::size_t output_bound(const lib::CubeCoding &coding) {
    const lib::CubeParams &p = coding.cube;
    std::size_t headers = lib::collection_count(p) * 256U;
    if (lib::uses_regions(p.transform)) {
        headers += lib::region_count(p) * p.bands * (p.transformed_bands + 4U) * 6U;
    }
    return stage_bound(coding) + headers + 65536U;
}

/// What an encoding left.
struct Encoded {
    std::expected<lib::EncodeSummary, lib::Error> result =
        std::unexpected(lib::Error::InvalidParameter);
    std::vector<std::uint8_t> bytes;              ///< the compressed image
    std::vector<lib::CollectionInfo> collections; ///< where each collection is
    std::vector<std::int32_t> bands;              ///< T-down
};

/// @param[in] coding a valid coding.
/// @param[in] samples the cube.
/// @return the library's encoding (the error when it refuses).
[[nodiscard]] inline Encoded encode(const lib::CubeCoding &coding,
                                    const std::vector<std::int32_t> &samples) {
    Encoded e;
    Arena arena(lib::cube_sizes(coding, false), stage_bound(coding));
    std::vector<std::uint8_t> out(output_bound(coding));
    e.result = lib::encode_cube(coding, samples, arena.memory(), out);
    if (e.result) {
        out.resize(e.result->bytes);
        e.bytes = out;
        e.collections.assign(arena.collections.begin(),
                             arena.collections.begin() +
                                 static_cast<std::ptrdiff_t>(e.result->collections));
        e.bands = arena.bands;
    }
    return e;
}

/// What a decoding left.
struct Decoded {
    std::expected<lib::DecodeSummary, lib::Error> result =
        std::unexpected(lib::Error::InvalidParameter);
    std::vector<std::int32_t> image;
    std::vector<std::int32_t> aat_q;
    std::vector<std::int32_t> aat_v;
    std::vector<std::uint8_t> aat_psi;
};

/// @param[in] coding a valid coding.
/// @param[in] bytes the compressed image.
/// @return the library's decoding.
[[nodiscard]] inline Decoded decode(const lib::CubeCoding &coding,
                                    std::span<const std::uint8_t> bytes) {
    Decoded d;
    Arena arena(lib::cube_sizes(coding, true), 0U);
    const lib::CubeParams &p = coding.cube;
    d.image.assign(std::size_t{p.width} * p.height * p.transformed_bands, 0);
    const lib::AatOutputSizes sizes = lib::aat_output_sizes(coding);
    d.aat_q.assign(sizes.q, 0);
    d.aat_v.assign(sizes.v, 0);
    d.aat_psi.assign(sizes.psi, 0);
    lib::AatOutput aat;
    aat.q = d.aat_q;
    aat.v = d.aat_v;
    aat.psi = d.aat_psi;
    d.result = lib::decode_cube(coding, bytes, arena.memory(), d.image, aat);
    return d;
}

/// @param[in] coding a valid coding.
/// @param[in] bytes the compressed image.
/// @return the bands of T-down as the 2D decoders give them.
[[nodiscard]] inline Decoded decode_bands_only(const lib::CubeCoding &coding,
                                               std::span<const std::uint8_t> bytes) {
    Decoded d;
    Arena arena(lib::cube_sizes(coding, true), 0U);
    const lib::CubeParams &p = coding.cube;
    d.image.assign(std::size_t{p.width} * p.height * p.transformed_bands, 0);
    const lib::AatOutputSizes sizes = lib::aat_output_sizes(coding);
    d.aat_q.assign(sizes.q, 0);
    d.aat_v.assign(sizes.v, 0);
    d.aat_psi.assign(sizes.psi, 0);
    lib::AatOutput aat;
    aat.q = d.aat_q;
    aat.v = d.aat_v;
    aat.psi = d.aat_psi;
    d.result = lib::decode_bands(coding, bytes, arena.memory(), d.image, aat);
    return d;
}

/// @param[in] in the input.
/// @return the samples as the library takes them.
[[nodiscard]] inline std::vector<std::int32_t> int32_samples(const CubeInput &in) {
    return std::vector<std::int32_t>(in.samples.begin(), in.samples.end());
}

/// @param[in] in the input.
/// @param[in] value a value.
/// @return the value clipped to the n bits of the input, as the library's decoder does.
[[nodiscard]] inline std::int64_t clip_to_depth(const CubeInput &in, std::int64_t value) {
    const std::int64_t half = std::int64_t{1} << (in.depth - 1U);
    const std::int64_t low = in.is_signed() ? -half : 0;
    const std::int64_t high = in.is_signed() ? half - 1 : (2 * half) - 1;
    return std::clamp(value, low, high);
}

/// Compares the header of each collection of the library with the model's.
///
/// @param[in] in the input.
/// @param[in] enc the library's encoding.
/// @param[in] model the model's encoding.
/// @param[in,out] report the differences.
inline void compare_headers(const CubeInput &in, const Encoded &enc, const ref::EncodeResult &model,
                            Report &report) {
    if (in.full32 && in.transform == 3U) {
        return; // the model writes another width for the same values
    }
    if (enc.collections.size() != model.headers.size()) {
        report.add("the number of collections differs");
        return;
    }
    for (std::size_t c = 0; c < enc.collections.size(); ++c) {
        const lib::CollectionInfo &info = enc.collections[c];
        const std::vector<std::uint8_t> header(
            enc.bytes.begin() + static_cast<std::ptrdiff_t>(info.offset),
            enc.bytes.begin() + static_cast<std::ptrdiff_t>(info.offset + info.header_bytes));
        const ref::Bits bits = corecube::bit_string(header, std::uint64_t{info.header_bytes} * 8U);
        if (bits != model.headers[c]) {
            report.add("the header of collection " + std::to_string(c) + " differs from the model");
        }
    }
}

/// Compares the decoding with the model's and with the input.
///
/// @param[in] in the input.
/// @param[in] p the parameters of the model.
/// @param[in] model the model's encoding.
/// @param[in] dec the library's decoding.
/// @param[in,out] report the differences.
inline void compare_decoding(const CubeInput &in, const ref::Params &p,
                             const ref::EncodeResult &model, const Decoded &dec, Report &report) {
    if (!dec.result) {
        report.add("the decoder refuses the image of the encoder (error " +
                   std::to_string(static_cast<int>(dec.result.error())) + ")");
        return;
    }
    if (!dec.result->exact) {
        report.add("the decoder says the image is not complete or not exact");
        return;
    }
    if (in.transform == 3U) {
        cubecmp::same(report, "T-down of the AAT through the 2D coder", model.downshifted.v,
                      dec.image);
        for (std::size_t r = 0; r < dec.aat_psi.size(); ++r) {
            const inputfmt::cube::Elements &e = corecube::elements_of(in, r);
            const std::size_t nz = static_cast<std::size_t>(in.bands);
            const std::size_t matrix = static_cast<std::size_t>(in.outputs) * nz;
            const std::vector<std::int32_t> v(
                dec.aat_v.begin() + static_cast<std::ptrdiff_t>(r * nz),
                dec.aat_v.begin() + static_cast<std::ptrdiff_t>((r + 1U) * nz));
            const std::vector<std::int32_t> q(
                dec.aat_q.begin() + static_cast<std::ptrdiff_t>(r * matrix),
                dec.aat_q.begin() + static_cast<std::ptrdiff_t>((r + 1U) * matrix));
            cubecmp::same(report, "V of region " + std::to_string(r), e.v, v);
            cubecmp::same(report, "Q of region " + std::to_string(r), e.q, q);
            if (dec.aat_psi[r] != in.psi) {
                report.add("Psi of region " + std::to_string(r));
            }
        }
        return;
    }
    const std::expected<ref::Cube, std::string> expected =
        ref::decode_cube(p, model.headers, model.downshifted);
    if (!expected) {
        report.add("the model does not decode its own output: " + expected.error());
        return;
    }
    std::vector<std::int64_t> clipped;
    for (const std::int64_t value : expected->v) {
        clipped.push_back(clip_to_depth(in, value));
    }
    cubecmp::same(report, "decoded cube against the model", clipped, dec.image);
    if (in.downshift == 0U) {
        cubecmp::same(report, "lossless (D = 0) against the input", in.samples, dec.image);
    }
}

/// @param[in] bytes bytes.
/// @return them in hex, separated by spaces.
[[nodiscard]] inline std::string hex(const std::vector<std::uint8_t> &bytes) {
    std::string out;
    for (const std::uint8_t byte : bytes) {
        constexpr const char *digits = "0123456789abcdef";
        out += out.empty() ? "" : " ";
        out += digits[byte >> 4U];
        out += digits[byte & 15U];
    }
    return out;
}

/// @param[in] enc an encoding.
/// @return one line per collection: the size of its header and its first bytes (at most 24).
[[nodiscard]] inline std::string header_lines(const Encoded &enc) {
    std::string out;
    for (std::size_t c = 0; c < enc.collections.size(); ++c) {
        const lib::CollectionInfo &info = enc.collections[c];
        const std::size_t shown = std::min<std::size_t>(info.header_bytes, 24U);
        const std::vector<std::uint8_t> head(
            enc.bytes.begin() + static_cast<std::ptrdiff_t>(info.offset),
            enc.bytes.begin() + static_cast<std::ptrdiff_t>(info.offset + shown));
        out += "header " + std::to_string(c) + ": " + std::to_string(info.header_bytes) +
               " bytes: " + hex(head) + "\n";
    }
    return out;
}

/// @param[in] coding a valid coding.
/// @param[in] samples the samples of T-down of the model.
/// @return whether they all fit the pixel depth of the 2D coder.
[[nodiscard]] inline bool fits_band(const lib::CubeCoding &coding,
                                    const std::vector<std::int64_t> &samples) {
    const lib::BandRange range = lib::band_range(coding.cube, coding.band);
    return std::all_of(samples.begin(), samples.end(), [&range](std::int64_t sample) {
        return sample >= range.low && sample <= range.high;
    });
}

/// @param[in] data an input of fuzz_cube_roundtrip or fuzz_cube_pot_roundtrip.
/// @param[in] pot_set 0: the identity or the IWT; 1: the POT or the AAT.
/// @return the output: what was compared. The program ends when a difference is found.
[[nodiscard]] inline std::string roundtrip_output(std::span<const std::uint8_t> data,
                                                  unsigned pot_set) {
    std::vector<std::uint8_t> bytes(data.begin(), data.end());
    bytes.resize(std::max<std::size_t>(bytes.size(), inputfmt::cube::kHeaderBytes), 0U);
    bytes[1] = static_cast<std::uint8_t>((bytes[1] % 2U) + (2U * pot_set));
    const CubeInput in = inputfmt::cube::parse(bytes);
    if (in.layout_only) {
        return "layout only: nothing to code here\n";
    }
    if (in.transform == 3U && !inputfmt::cube::aat_within_range(in)) {
        return "skipped: an output of the AAT would not fit the downshift\n";
    }
    const AatArrays aat = aat_arrays(in);
    const lib::CubeCoding coding =
        make_coding(in, bytes[23] & 15U, aat); // the float DWT is not lossless
    const ref::Params p = cubecmp::ref_params(in);
    const std::expected<ref::EncodeResult, std::string> model =
        ref::encode_cube(p, cubecmp::ref_image(in), cubecmp::ref_switches(in));
    const bool valid = lib::validate_coding(coding, false) == lib::Status::Ok;
    Report report;
    if (!model) {
        if (valid && encode(coding, int32_samples(in)).result) {
            report.add("the model refuses (" + model.error() + ") and the library accepts");
        }
        report.finish("fuzz_cube_roundtrip");
        return "refused by both\n";
    }
    if (!valid) {
        report.add("the model accepts and the library refuses the parameters");
        report.finish("fuzz_cube_roundtrip");
    }
    const Encoded enc = encode(coding, int32_samples(in));
    if (!enc.result && enc.result.error() == lib::Error::SampleRange &&
        !fits_band(coding, model->downshifted.v)) {
        return "refused for range: a sample of T-down does not fit the 2D coder\n";
    }
    if (!enc.result) {
        report.add("the library refuses the cube (error " +
                   std::to_string(static_cast<int>(enc.result.error())) + ")");
        report.finish("fuzz_cube_roundtrip");
    }
    cubecmp::same(report, "T-down", model->downshifted.v, enc.bands);
    compare_headers(in, enc, *model, report);
    cubecmp::same(report, "T-down after the 2D coders", enc.bands,
                  decode_bands_only(coding, enc.bytes).image);
    compare_decoding(in, p, *model, decode(coding, enc.bytes), report);
    report.finish("fuzz_cube_roundtrip");
    return "transform " + std::to_string(in.transform) + " collections " +
           std::to_string(enc.collections.size()) + " bands " + std::to_string(in.bands) +
           " compared\n" + header_lines(enc);
}

/// @param[in] data an input of fuzz_cube_roundtrip.
/// @return its output.
[[nodiscard]] inline std::string cube_roundtrip_output(std::span<const std::uint8_t> data) {
    return roundtrip_output(data, 0U);
}

/// @param[in] data an input of fuzz_cube_pot_roundtrip.
/// @return its output.
[[nodiscard]] inline std::string cube_pot_roundtrip_output(std::span<const std::uint8_t> data) {
    return roundtrip_output(data, 1U);
}

/// Compares two decodings of the same bytes.
///
/// @param[in] a one decoding.
/// @param[in] b another.
/// @return whether they are the same: the error, or the summary and the image.
[[nodiscard]] inline bool same_decoding(const Decoded &a, const Decoded &b) {
    if (a.result.has_value() != b.result.has_value()) {
        return false;
    }
    if (!a.result) {
        return a.result.error() == b.result.error();
    }
    return a.result->bytes == b.result->bytes && a.result->collections == b.result->collections &&
           a.result->complete == b.result->complete && a.result->exact == b.result->exact &&
           a.image == b.image && a.aat_q == b.aat_q && a.aat_v == b.aat_v && a.aat_psi == b.aat_psi;
}

/// @param[in] error an error of a decoding.
/// @return whether a decoder may give it for any bytes (not a sign of wrong memory or parameters).
[[nodiscard]] inline bool decoder_error_is_expected(lib::Error error) {
    return error == lib::Error::InvalidCodedData || error == lib::Error::TruncatedData;
}

/// The properties of a decoded image that a compressor can reproduce: coded again it gives, when D
/// is 0, an image that decodes to the same cube.
///
/// @param[in] in the input (the parameters).
/// @param[in] coding the coding.
/// @param[in] first the first decoding.
/// @param[in,out] report the differences.
inline void check_recompression(const CubeInput &in, const lib::CubeCoding &coding,
                                const Decoded &first, Report &report) {
    const Encoded again = encode(coding, first.image);
    if (!again.result) {
        report.add("the decoded cube cannot be coded again (error " +
                   std::to_string(static_cast<int>(again.result.error())) + ")");
        return;
    }
    const Decoded second = decode(coding, again.bytes);
    if (!second.result || !second.result->exact || second.image != first.image) {
        report.add("the cube coded again does not decode to itself (D = " +
                   std::to_string(in.downshift) + ")");
    }
}

/// @param[in] data an input of fuzz_cube_decode: the 40 bytes of the parameters (format_cube.hpp,
/// byte 23 as in the header of this file), then the bytes to decode.
/// @return the output: what was found. The program ends when a property fails.
[[nodiscard]] inline std::string decode_first_output(std::span<const std::uint8_t> data) {
    std::vector<std::uint8_t> head(
        data.begin(),
        data.begin() + static_cast<std::ptrdiff_t>(std::min<std::size_t>(data.size(), 40U)));
    head.resize(inputfmt::cube::kHeaderBytes, 0U);
    head[0] = static_cast<std::uint8_t>(head[0] & ~4U); // never the layout-only mode
    const std::span<const std::uint8_t> stream =
        data.size() > head.size() ? data.subspan(head.size()) : std::span<const std::uint8_t>{};
    const CubeInput in = inputfmt::cube::parse(head);
    const AatArrays aat = aat_arrays(in);
    const lib::CubeCoding coding = make_coding(in, head[23], aat);
    if (lib::validate_coding(coding, true) != lib::Status::Ok) {
        return "refused parameters\n";
    }
    Report report;
    const Decoded first = decode(coding, stream);
    if (!same_decoding(first, decode(coding, stream))) {
        report.add("two decodings of the same bytes differ");
    }
    if (!first.result && !decoder_error_is_expected(first.result.error())) {
        report.add("the decoder gives an error that no input can cause (" +
                   std::to_string(static_cast<int>(first.result.error())) + ")");
    }
    for (const std::size_t cut :
         {stream.size() / 3U, stream.size() / 2U, stream.size() * 3U / 4U}) {
        const Decoded part = decode(coding, stream.first(cut));
        if (!part.result && !decoder_error_is_expected(part.result.error())) {
            report.add("a cut stream gives an error that no input can cause");
        }
    }
    const bool recompress = first.result && first.result->complete && in.transform != 3U &&
                            in.downshift == 0U && (head[23] & 16U) == 0U;
    if (recompress) {
        check_recompression(in, make_coding(in, head[23], aat), first, report);
    }
    report.finish("fuzz_cube_decode");
    if (!first.result) {
        return "refused: error " + std::to_string(static_cast<int>(first.result.error())) + "\n";
    }
    return std::string("decoded: collections ") + std::to_string(first.result->collections) +
           (first.result->complete ? " complete" : " partial") +
           (recompress ? ", coded again" : "") + "\n";
}

/// One encoding with memory that the caller may spoil.
///
/// @tparam Spoil a callable (CubeMemory &).
/// @param[in] coding a valid coding.
/// @param[in] samples the cube.
/// @param[in] stage_bytes the staging area.
/// @param[in] out_bytes the output.
/// @param[in] spoil what is done to the memory before the call.
/// @return the result of encode_cube.
template <typename Spoil>
[[nodiscard]] inline std::expected<lib::EncodeSummary, lib::Error>
encode_spoiled(const lib::CubeCoding &coding, const std::vector<std::int32_t> &samples,
               std::size_t stage_bytes, std::size_t out_bytes, Spoil spoil) {
    Arena arena(lib::cube_sizes(coding, false), stage_bytes);
    lib::CubeMemory mem = arena.memory();
    spoil(mem);
    std::vector<std::uint8_t> out(out_bytes);
    return lib::encode_cube(coding, samples, mem, out);
}

/// @param[in] report the differences.
/// @param[in] what the case.
/// @param[in] got a result.
/// @param[in] expected the error that it must be.
template <typename T>
inline void expect_error(Report &report, const std::string &what,
                         const std::expected<T, lib::Error> &got, lib::Error expected) {
    if (got.has_value() || got.error() != expected) {
        report.add(
            what + ": expected error " + std::to_string(static_cast<int>(expected)) +
            (got ? ", got a result" : ", got " + std::to_string(static_cast<int>(got.error()))));
    }
}

/// The checks of the inverse POT of the core on values that no compressor makes.
///
/// @param[in,out] report the differences.
inline void check_inverse_checked(Report &report) {
    std::vector<lib::PotOperation> operations(2);
    std::vector<std::uint32_t> slots(3);
    std::vector<std::uint32_t> scratch(6);
    const lib::PotPlan plan =
        lib::build_pot_plan(3U, lib::ArrayView<lib::PotOperation>(operations.data(), 2U),
                            lib::ArrayView<std::uint32_t>(slots.data(), 3U),
                            lib::ArrayView<std::uint32_t>(scratch.data(), 6U));
    std::vector<std::int64_t> means(3, 0);
    std::vector<std::int32_t> b(2, 1);
    std::vector<std::int32_t> c(2, 0);
    std::vector<std::uint8_t> flip(2, 0);
    lib::PotSideInfo info{.means = lib::ArrayView<std::int64_t>(means.data(), 3U),
                          .b = lib::ArrayView<std::int32_t>(b.data(), 2U),
                          .c = lib::ArrayView<std::int32_t>(c.data(), 2U),
                          .flip = lib::ArrayView<std::uint8_t>(flip.data(), 2U)};
    std::vector<std::int64_t> big(3U * 4U, std::int64_t{1} << 40U);
    const auto call = [&](unsigned omega, std::vector<std::int64_t> &data) {
        return lib::pot_region_inverse_checked<std::int64_t>(
            plan, lib::ArrayView<std::int64_t>(data.data(), data.size()), 4U, omega, info);
    };
    if (call(9U, big) != lib::Status::InvalidCodedData) {
        report.add("an input of 2^40 is not refused");
    }
    std::vector<std::int64_t> small(3U * 4U, 5);
    if (call(8U, small) != lib::Status::InvalidParameter) {
        report.add("Omega 8 is not refused");
    }
    b[0] = 2;
    if (call(9U, small) != lib::Status::InvalidParameter) {
        report.add("B = 2 is not refused");
    }
    b[0] = 1;
    if (call(9U, small) != lib::Status::Ok) {
        report.add("small values are refused");
    }
    std::vector<std::int32_t> narrow(3U * 4U, std::numeric_limits<std::int32_t>::max());
    static_cast<void>(lib::pot_region_inverse_checked<std::int32_t>(
        plan, lib::ArrayView<std::int32_t>(narrow.data(), narrow.size()), 4U, 9U, info));
    std::vector<lib::PotOperation> none(1);
    std::vector<std::uint32_t> one_slot(1);
    std::vector<std::uint32_t> one_scratch(2);
    const lib::PotPlan single =
        lib::build_pot_plan(1U, lib::ArrayView<lib::PotOperation>(none.data(), 1U),
                            lib::ArrayView<std::uint32_t>(one_slot.data(), 1U),
                            lib::ArrayView<std::uint32_t>(one_scratch.data(), 2U));
    std::vector<std::int32_t> value(2, std::numeric_limits<std::int32_t>::max());
    means[0] = 1;
    const lib::PotSideInfo single_info{
        .means = lib::ArrayView<std::int64_t>(means.data(), 1U), .b = {}, .c = {}, .flip = {}};
    if (lib::pot_region_inverse_checked<std::int32_t>(
            single, lib::ArrayView<std::int32_t>(value.data(), 2U), 2U, 9U, single_info) !=
        lib::Status::InvalidCodedData) {
        report.add("a mean that overflows the sample type is not refused");
    }
    if (lib::to_error(lib::Status::InsufficientMemory) != lib::Error::InsufficientMemory ||
        lib::to_error(lib::Status::InvalidParameter) != lib::Error::InvalidParameter ||
        lib::to_error(lib::Status::Ok) != lib::Error::InvalidParameter) {
        report.add("to_error");
    }
}

/// The checked inverse POT of one pair of sequences of one sample each.
///
/// @tparam Sample int32_t or int64_t.
/// @param[in] omega_c C of the pair (Omega is 9 and B is 1).
/// @param[in] mean the mean of both sequences.
/// @param[in,out] data the two samples, in the slots of the plan.
/// @return the status.
template <typename Sample>
[[nodiscard]] inline lib::Status inverse_pair(std::int32_t omega_c, std::int64_t mean,
                                              std::vector<Sample> &data) {
    std::vector<lib::PotOperation> operations(1);
    std::vector<std::uint32_t> slots(2);
    std::vector<std::uint32_t> scratch(4);
    const lib::PotPlan plan =
        lib::build_pot_plan(2U, lib::ArrayView<lib::PotOperation>(operations.data(), 1U),
                            lib::ArrayView<std::uint32_t>(slots.data(), 2U),
                            lib::ArrayView<std::uint32_t>(scratch.data(), 4U));
    std::vector<std::int64_t> means(2, mean);
    std::vector<std::int32_t> b(1, 1);
    std::vector<std::int32_t> c(1, omega_c);
    std::vector<std::uint8_t> flip(1, 0);
    const lib::PotSideInfo info{.means = lib::ArrayView<std::int64_t>(means.data(), 2U),
                                .b = lib::ArrayView<std::int32_t>(b.data(), 1U),
                                .c = lib::ArrayView<std::int32_t>(c.data(), 1U),
                                .flip = lib::ArrayView<std::uint8_t>(flip.data(), 1U)};
    return lib::pot_region_inverse_checked<Sample>(
        plan, lib::ArrayView<Sample>(data.data(), data.size()), 1U, 9U, info);
}

/// The ranges of the checked inverse POT: every input of an operation is below 2^34 in magnitude
/// (64-bit samples), and 32-bit samples give the values that 64-bit ones give, or are refused when
/// one of those does not fit 32 bits.
///
/// @param[in,out] report the differences.
inline void check_inverse_ranges(Report &report) {
    const std::int64_t limit = std::int64_t{1} << 34U;
    for (const std::size_t at : {0U, 1U}) {
        for (const std::int64_t value : {-limit, limit}) {
            std::vector<std::int64_t> data(2, 0);
            data[at] = value;
            if (inverse_pair(0, 0, data) != lib::Status::InvalidCodedData) {
                report.add("an input of magnitude 2^34 is not refused");
            }
            data.assign(2, 0);
            data[at] = value > 0 ? value - 1 : value + 1;
            if (inverse_pair(0, 0, data) != lib::Status::Ok) {
                report.add("an input below 2^34 is refused");
            }
        }
    }
    constexpr std::int64_t kLow = std::numeric_limits<std::int32_t>::min();
    constexpr std::int64_t kHigh = std::numeric_limits<std::int32_t>::max();
    const auto fits = [](std::int64_t v) { return v >= kLow && v <= kHigh; };
    for (const std::int32_t c : {-128, 0, 127}) {
        for (const std::int64_t first : {kLow, std::int64_t{0}, kHigh}) {
            for (const std::int64_t second : {kLow, std::int64_t{0}, kHigh}) {
                for (const std::int64_t mean : {-1, 0, 1}) {
                    std::vector<std::int64_t> wide{first, second};
                    std::vector<std::int32_t> narrow{static_cast<std::int32_t>(first),
                                                     static_cast<std::int32_t>(second)};
                    if (inverse_pair(c, 0, wide) != lib::Status::Ok) {
                        report.add("32-bit values are refused as 64-bit samples");
                        continue;
                    }
                    const bool inside = fits(wide[0]) && fits(wide[1]) && fits(wide[0] + mean) &&
                                        fits(wide[1] + mean);
                    const lib::Status status = inverse_pair(c, mean, narrow);
                    if (status != (inside ? lib::Status::Ok : lib::Status::InvalidCodedData)) {
                        report.add("32-bit samples and the range of the result");
                    } else if (inside &&
                               (narrow[0] != wide[0] + mean || narrow[1] != wide[1] + mean)) {
                        report.add("32-bit and 64-bit samples differ");
                    }
                }
            }
        }
    }
}

/// An Omega or a training parameter that does not exist is refused by the three POT entry points of
/// the core, for both sample types.
///
/// @tparam Sample int32_t or int64_t.
/// @param[in,out] report the differences.
template <typename Sample> inline void check_refused_params(Report &report) {
    std::vector<lib::PotOperation> operations(1);
    std::vector<std::uint32_t> slots(2);
    std::vector<std::uint32_t> scratch(4);
    const lib::PotPlan plan =
        lib::build_pot_plan(2U, lib::ArrayView<lib::PotOperation>(operations.data(), 1U),
                            lib::ArrayView<std::uint32_t>(slots.data(), 2U),
                            lib::ArrayView<std::uint32_t>(scratch.data(), 4U));
    std::vector<std::int64_t> means(2, 0);
    std::vector<std::int32_t> b(1, 0); // no such B
    std::vector<std::int32_t> c(1, 0);
    std::vector<std::uint8_t> flip(1, 0);
    const lib::PotSideInfo info{.means = lib::ArrayView<std::int64_t>(means.data(), 2U),
                                .b = lib::ArrayView<std::int32_t>(b.data(), 1U),
                                .c = lib::ArrayView<std::int32_t>(c.data(), 1U),
                                .flip = lib::ArrayView<std::uint8_t>(flip.data(), 1U)};
    std::vector<Sample> data(2, 0);
    const lib::ArrayView<Sample> view(data.data(), data.size());
    const auto refused = [&report](lib::Status status) {
        if (status != lib::Status::InvalidParameter) {
            report.add("a POT parameter that does not exist is not refused");
        }
    };
    refused(lib::pot_region_forward<Sample>(plan, view, 1U, 17U, lib::FlipMode::Bypass, nullptr,
                                            info));
    for (const unsigned omega : {9U, 17U}) { // B = 0, then Omega = 17
        refused(lib::pot_region_inverse<Sample>(plan, view, 1U, omega, info));
        refused(lib::pot_region_inverse_checked<Sample>(plan, view, 1U, omega, info));
    }
}

/// @return a coding of two bands of 17 x 17 pixels with one collection.
[[nodiscard]] inline lib::CubeCoding direct_coding(lib::SpectralTransform transform) {
    lib::CubeCoding coding;
    coding.cube.width = 17;
    coding.cube.height = 17;
    coding.cube.bands = 2;
    coding.cube.transformed_bands = 2;
    coding.cube.bit_depth = 8;
    coding.cube.transform = transform;
    coding.cube.blocks_per_segment = 16;
    coding.cube.segments_per_collection = 3; // equation 92 with 3 block columns
    coding.cube.word_size = 1;
    coding.cube.region_height = 32;
    coding.band = lib::lossless_band_coding(1U);
    return coding;
}

/// What the library's functions say when called on their own, on values that no cube of the coder
/// makes.
///
/// @param[in,out] report the differences.
inline void check_direct_calls(Report &report) {
    using BandError = ccsds122::Error;
    if (lib::from_band_error(BandError::InsufficientMemory) != lib::Error::InsufficientMemory ||
        lib::from_band_error(BandError::OutputOverflow) != lib::Error::OutputOverflow ||
        lib::from_band_error(BandError::InvalidCodedData) != lib::Error::InvalidCodedData ||
        lib::from_band_error(BandError::TruncatedData) != lib::Error::TruncatedData ||
        lib::from_band_error(BandError::InvalidParameter) != lib::Error::InvalidParameter) {
        report.add("from_band_error");
    }
    check_refused_params<std::int32_t>(report);
    check_refused_params<std::int64_t>(report);
    // A collection header of the POT from side information that was never written: B = 0.
    {
        const lib::CubeCoding coding = direct_coding(lib::SpectralTransform::Pot);
        Arena arena(lib::cube_sizes(coding, false), 0U);
        std::vector<std::uint8_t> out(4096);
        expect_error(report, "a header with B = 0",
                     lib::write_collection_header(coding, 0U, arena.memory(), out),
                     lib::Error::InvalidParameter);
    }
    // The inverse POT of a cube whose values, 2^15 times as large, no region has.
    {
        lib::CubeCoding coding = direct_coding(lib::SpectralTransform::Pot);
        coding.cube.downshift = 15;
        Arena arena(lib::cube_sizes(coding, true), 0U);
        std::ranges::fill(arena.pot_b, 1);
        arena.collections[0].omega = 9U;
        std::vector<std::int32_t> image(std::size_t{17} * 17 * 2,
                                        std::numeric_limits<std::int32_t>::max());
        if (lib::spectral_inverse(coding.cube, image, arena.memory(), 1U) !=
            lib::Status::InvalidCodedData) {
            report.add("the inverse POT of values that no region has is not refused");
        }
    }
    // A band whose headers say TransposeImg 1 (4.2.5.2.7; 5.3.2 g does not allow it).
    {
        const lib::CubeCoding coding = direct_coding(lib::SpectralTransform::Identity);
        const ccsds122::FrameParams frame = lib::band_frame(coding.cube, coding.band);
        Arena arena(lib::cube_sizes(coding, false), 0U);
        Arena decoder(lib::cube_sizes(coding, true), 0U);
        const std::vector<std::int32_t> pixels(std::size_t{17} * 17, 5);
        std::vector<std::uint8_t> out(4096);
        std::vector<ccsds122::SegmentInfo> table(1);
        const auto coded = lib::encode_band(frame, coding.band, pixels, arena.memory().band, out,
                                            std::span(table));
        ccsds122::SegmentHeader header;
        std::size_t size = 0;
        if (!coded || ccsds122::read_segment_header({out.data(), coded->bytes}, header, size) !=
                          ccsds122::Status::Ok) {
            report.add("a band is not coded");
            return;
        }
        out[size - 5U] |= 0x08U; // bit 28 of Part 4, the last 8 bytes of the header
        lib::BandState state;
        lib::start_band_state(frame, coding.band, decoder.memory().band, state);
        std::vector<std::int32_t> image(pixels.size());
        const std::span<const std::uint8_t> stream(out.data(), coded->bytes);
        if (!lib::decode_band_part(9U, stream, state)) {
            report.add("a band with TransposeImg 1 is not read");
        }
        expect_error(report, "TransposeImg 1", lib::finish_band(state, image),
                     lib::Error::InvalidCodedData);
    }
}

/// @param[in,out] array an array of a memory.
/// @return whether it had an element to take off.
template <typename T> [[nodiscard]] inline bool shorten(std::span<T> &array) {
    if (array.empty()) {
        return false;
    }
    array = array.first(array.size() - 1U);
    return true;
}

/// One array of a CubeMemory, one element short.
using Shorten = bool (*)(lib::CubeMemory &);

/// The arrays that the encoder and the decoder need.
inline constexpr Shorten kSharedArrays[] = {
    [](lib::CubeMemory &m) { return shorten(m.work64); },
    [](lib::CubeMemory &m) { return shorten(m.collections); },
    [](lib::CubeMemory &m) { return shorten(m.band.coefficients); },
    [](lib::CubeMemory &m) { return shorten(m.band.scratch); },
    [](lib::CubeMemory &m) { return shorten(m.band.segment); },
    [](lib::CubeMemory &m) { return shorten(m.band.real); },
    [](lib::CubeMemory &m) { return shorten(m.band.real_work); },
    [](lib::CubeMemory &m) { return shorten(m.pot.operations); },
    [](lib::CubeMemory &m) { return shorten(m.pot.slots); },
    [](lib::CubeMemory &m) { return shorten(m.pot.plan_scratch); },
    [](lib::CubeMemory &m) { return shorten(m.pot.detail_index); },
    [](lib::CubeMemory &m) { return shorten(m.pot.means); },
    [](lib::CubeMemory &m) { return shorten(m.pot.b); },
    [](lib::CubeMemory &m) { return shorten(m.pot.c); },
    [](lib::CubeMemory &m) { return shorten(m.pot.flip); },
    [](lib::CubeMemory &m) { return shorten(m.pot.last_flips); }};

/// Those of the encoder alone.
inline constexpr Shorten kEncoderArrays[] = {
    [](lib::CubeMemory &m) { return shorten(m.band.history); },
    [](lib::CubeMemory &m) { return shorten(m.bands); },
    [](lib::CubeMemory &m) { return shorten(m.work32); },
    [](lib::CubeMemory &m) { return shorten(m.table); },
    [](lib::CubeMemory &m) { return shorten(m.band_offsets); },
    [](lib::CubeMemory &m) { return shorten(m.aat_v); },
    [](lib::CubeMemory &m) { return shorten(m.aat_q); }};

/// Those of the decoder alone.
inline constexpr Shorten kDecoderArrays[] = {
    [](lib::CubeMemory &m) { return shorten(m.band.blocks); },
    [](lib::CubeMemory &m) { return shorten(m.band.unknown); },
    [](lib::CubeMemory &m) { return shorten(m.band_states); }};


/// The refusals of the encoder: a case per kind.
///
/// @param[in] in the input.
/// @param[in] coding a valid coding.
/// @param[in] kind 0 to 8.
/// @param[in] good a good encoding of the cube.
/// @param[in,out] report the differences.
inline void check_encoder_refusals(const CubeInput &in, const lib::CubeCoding &coding,
                                   unsigned kind, const Encoded &good, Report &report) {
    const std::vector<std::int32_t> samples = int32_samples(in);
    const auto keep = [](lib::CubeMemory &) {};
    const std::size_t stage = stage_bound(coding);
    const std::size_t out = output_bound(coding);
    switch (kind) {
    case 0:
        expect_error(report, "stage too small", encode_spoiled(coding, samples, 1U, out, keep),
                     lib::Error::OutputOverflow);
        break;
    case 1:
        expect_error(report, "output too small", encode_spoiled(coding, samples, stage, 1U, keep),
                     lib::Error::OutputOverflow);
        break;
    case 2:
        expect_error(
            report, "output without room for the segments",
            encode_spoiled(coding, samples, stage, good.collections[0].header_bytes + 1U, keep),
            lib::Error::OutputOverflow);
        break;
    case 3: {
        lib::CubeCoding bad = coding;
        bad.cube.word_size = 9U;
        Arena arena(lib::cube_sizes(coding, false), stage);
        std::vector<std::uint8_t> sink(out);
        expect_error(report, "W = 9", lib::encode_cube(bad, samples, arena.memory(), sink),
                     lib::Error::InvalidParameter);
        lib::CubeCoding other = coding;
        if (coding.cube.transform == lib::SpectralTransform::Pot) {
            other.omega = 17U;
        } else if (coding.cube.transform == lib::SpectralTransform::Aat) {
            other.psi = 32U;
        }
        if (coding.cube.transform == lib::SpectralTransform::Pot ||
            coding.cube.transform == lib::SpectralTransform::Aat) {
            expect_error(report, "Omega 17 or Psi 32",
                         lib::encode_cube(other, samples, arena.memory(), sink),
                         lib::Error::InvalidParameter);
        }
        if (coding.cube.transform == lib::SpectralTransform::Aat) {
            other = coding;
            other.aat.share = 32U;
            expect_error(report, "share 32", lib::encode_cube(other, samples, arena.memory(), sink),
                         lib::Error::InvalidParameter);
            other.aat.share = 0U;
            other.aat.q = {};
            expect_error(report, "no Q", lib::encode_cube(other, samples, arena.memory(), sink),
                         lib::Error::InvalidParameter);
            other = coding;
            other.aat.v = {};
            expect_error(report, "no V", lib::encode_cube(other, samples, arena.memory(), sink),
                         lib::Error::InvalidParameter);
        }
        if (coding.band.integer_dwt) { // a weight of the 2D coder is at most 2^3
            lib::CubeCoding weights = coding;
            weights.band.custom_weights = true;
            weights.band.weights.exponent[0] = 4U;
            expect_error(report, "a weight of 2^4",
                         lib::encode_cube(weights, samples, arena.memory(), sink),
                         lib::Error::InvalidParameter);
        }
        break;
    }
    case 4: {
        const auto short_of = [&](Shorten array) {
            bool shortened = false;
            const auto got =
                encode_spoiled(coding, samples, stage, out,
                               [&](lib::CubeMemory &m) { shortened = array(m); });
            if (shortened) {
                expect_error(report, "an array one element short (encoder)", got,
                             lib::Error::InsufficientMemory);
            }
        };
        std::ranges::for_each(kSharedArrays, short_of);
        std::ranges::for_each(kEncoderArrays, short_of);
        break;
    }
    case 5: {
        std::vector<std::int32_t> bad = samples;
        bad[0] = 1 << 20;
        expect_error(report, "a sample outside n bits",
                     encode_spoiled(coding, bad, stage, out, keep), lib::Error::InvalidParameter);
        break;
    }
    default: {
        std::vector<std::int32_t> bad = samples;
        bad.pop_back();
        expect_error(report, "a cube that is too short",
                     encode_spoiled(coding, bad, stage, out, keep), lib::Error::InvalidParameter);
        break;
    }
    }
}

/// The AAT whose Q and V make T-down too wide.
///
/// @param[in] in the input (the AAT).
/// @param[in] coding a valid coding of the AAT.
/// @param[in,out] report the differences.
inline void check_aat_range(const CubeInput &in, const lib::CubeCoding &coding, Report &report) {
    const AatArrays shape = aat_arrays(in);
    AatArrays wide = shape;
    std::ranges::fill(wide.q, std::numeric_limits<std::int32_t>::max());
    std::ranges::fill(wide.v, std::numeric_limits<std::int32_t>::max());
    lib::CubeCoding bad = coding;
    bad.aat.q = wide.q;
    bad.aat.v = wide.v;
    bad.psi = 0U; // no scaling of the products
    const std::vector<std::int32_t> samples = int32_samples(in);
    expect_error(
        report, "an AAT sum of 2^63",
        encode_spoiled(bad, samples, stage_bound(bad), output_bound(bad), [](lib::CubeMemory &) {}),
        lib::Error::SampleRange);
    std::ranges::fill(wide.v, 1 << 16);
    bad.aat.v = wide.v;
    expect_error(
        report, "an AAT output beyond 25 bits",
        encode_spoiled(bad, samples, stage_bound(bad), output_bound(bad), [](lib::CubeMemory &) {}),
        lib::Error::SampleRange);
}

/// The refusals and the partial results of the decoder: a case per kind.
///
/// @param[in] coding a valid coding.
/// @param[in] kind 9 to 16.
/// @param[in] good a good encoding of the cube.
/// @param[in,out] report the differences.
inline void check_decoder_cases(const lib::CubeCoding &coding, unsigned kind, const Encoded &good,
                                Report &report) {
    const std::vector<std::uint8_t> &stream = good.bytes;
    const std::size_t n = good.collections.size();
    const lib::CollectionInfo &second = good.collections[n > 1U ? 1U : 0U];
    const lib::CubeParams &p = coding.cube;
    switch (kind) {
    case 9: {
        Arena arena(lib::cube_sizes(coding, true), 0U);
        std::vector<std::int32_t> image(1);
        const lib::AatOutput none;
        expect_error(report, "an image that is too small",
                     lib::decode_cube(coding, stream, arena.memory(), image, none),
                     lib::Error::InsufficientMemory);
        break;
    }
    case 10: {
        lib::CubeCoding bad = coding;
        bad.cube.word_size = 9U;
        Arena arena(lib::cube_sizes(coding, true), 0U);
        std::vector<std::int32_t> image(std::size_t{p.width} * p.height * p.transformed_bands);
        const lib::AatOutput none;
        expect_error(report, "W = 9 (decoder)",
                     lib::decode_cube(bad, stream, arena.memory(), image, none),
                     lib::Error::InvalidParameter);
        break;
    }
    case 11: {
        const Decoded part =
            decode(coding, std::span(stream).first(n > 1U ? second.offset + 2U : 2U));
        if (n > 1U
                ? (!part.result || part.result->complete || part.result->collections != 1U)
                : (part.result.has_value() || part.result.error() != lib::Error::TruncatedData)) {
            report.add("a stream cut inside a header");
        }
        break;
    }
    case 12: {
        std::vector<std::uint8_t> bad = stream;
        bad[second.offset + 3U] = static_cast<std::uint8_t>(bad[second.offset + 3U] | 1U);
        expect_error(report, "a reserved bit", decode(coding, bad).result,
                     lib::Error::InvalidCodedData);
        break;
    }
    case 13: {
        Arena arena(lib::cube_sizes(coding, true), 0U);
        lib::CubeMemory mem = arena.memory();
        mem.band_states = {};
        std::vector<std::int32_t> image(std::size_t{p.width} * p.height * p.transformed_bands);
        const lib::AatOutput none;
        expect_error(report, "no band states", lib::decode_cube(coding, stream, mem, image, none),
                     lib::Error::InsufficientMemory);
        const auto short_of = [&](Shorten array) {
            lib::CubeMemory short_mem = arena.memory();
            if (array(short_mem)) {
                expect_error(report, "an array one element short (decoder)",
                             lib::decode_cube(coding, stream, short_mem, image, none),
                             lib::Error::InsufficientMemory);
            }
        };
        std::ranges::for_each(kSharedArrays, short_of);
        std::ranges::for_each(kDecoderArrays, short_of);
        const lib::AatOutputSizes output = lib::aat_output_sizes(coding);
        std::vector<std::int32_t> q(output.q);
        std::vector<std::int32_t> v(output.v);
        std::vector<std::uint8_t> psi(output.psi);
        for (unsigned which = 0; which < 3U && coding.cube.transform == lib::SpectralTransform::Aat;
             ++which) {
            lib::AatOutput short_aat;
            short_aat.q = std::span(q).first(q.size() - (which == 0U ? 1U : 0U));
            short_aat.v = std::span(v).first(v.size() - (which == 1U ? 1U : 0U));
            short_aat.psi = std::span(psi).first(psi.size() - (which == 2U ? 1U : 0U));
            expect_error(report, "an AAT output one element short",
                         lib::decode_cube(coding, stream, arena.memory(), image, short_aat),
                         lib::Error::InsufficientMemory);
        }
        break;
    }
    case 14: {
        const Decoded part =
            decode(coding, std::span(stream).first(second.offset + second.header_bytes));
        if (!part.result || part.result->complete) {
            report.add("a stream cut after a header");
        }
        break;
    }
    default: {
        const std::size_t header = good.collections[0].header_bytes;
        std::vector<std::size_t> bits; // the first 40 bytes and the first 16 bytes after the header
        for (std::size_t bit = 0; bit < 8U * std::min<std::size_t>(40U, stream.size()); ++bit) {
            bits.push_back(bit);
        }
        for (std::size_t bit = 8U * header; bit < 8U * std::min(header + 16U, stream.size());
             ++bit) {
            bits.push_back(bit);
        }
        for (const std::size_t bit : bits) {
            std::vector<std::uint8_t> bad = stream;
            bad[bit / 8U] ^= static_cast<std::uint8_t>(0x80U >> (bit % 8U));
            const Decoded d = decode(coding, bad);
            if (!d.result && !decoder_error_is_expected(d.result.error())) {
                report.add("a damaged header gives an unexpected error");
            }
        }
        break;
    }
    }
}

/// @param[in] data an input of fuzz_cube_refusals: the 40 bytes of the parameters, then one byte
/// that selects the case, modulo 16 (0 to 6: the encoder, 7: the AAT, 8: the inverse POT of the
/// core and functions of the library called on their own, 9 to 15: the decoder).
/// @return the output: what was checked. The program ends when a case does not give its result.
[[nodiscard]] inline std::string refusals_output(std::span<const std::uint8_t> data) {
    std::vector<std::uint8_t> head(
        data.begin(),
        data.begin() + static_cast<std::ptrdiff_t>(std::min<std::size_t>(data.size(), 40U)));
    head.resize(inputfmt::cube::kHeaderBytes, 0U);
    head[0] = static_cast<std::uint8_t>(head[0] & ~4U);
    const unsigned kind = data.size() > 40U ? data[40] % 16U : 0U;
    const CubeInput in = inputfmt::cube::parse(head);
    const AatArrays aat = aat_arrays(in);
    const lib::CubeCoding coding = make_coding(in, head[23], aat);
    Report report;
    if (kind == 8U) {
        check_inverse_checked(report);
        check_inverse_ranges(report);
        check_direct_calls(report);
        report.finish("fuzz_cube_refusals");
        return "inverse POT of the core checked\n";
    }
    if (lib::validate_coding(coding, false) != lib::Status::Ok ||
        (in.transform == 3U && !inputfmt::cube::aat_within_range(in))) {
        return "skipped: parameters that are refused\n";
    }
    const Encoded good = encode(coding, int32_samples(in));
    if (!good.result) {
        return "skipped: the cube is refused\n";
    }
    if (kind == 7U) {
        if (in.transform != 3U) {
            return "skipped: not the AAT\n";
        }
        check_aat_range(in, coding, report);
    } else if (kind < 7U) {
        check_encoder_refusals(in, coding, kind, good, report);
    } else {
        check_decoder_cases(coding, kind, good, report);
    }
    report.finish("fuzz_cube_refusals");
    return "kind " + std::to_string(kind) + " as expected\n";
}

} // namespace cubecoder
} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_OUTPUT_CUBE_CODER_HPP
