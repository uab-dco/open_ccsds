// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// What the compressor and decompressor of ccsds122x1b1 share, and all they do besides reading and
// writing files: the options that describe the cube, the raw file and the coding, the arrays of
// the library, and the two operations on bytes. Tool code: the STL is used freely. The harness
// fuzz_tools_roundtrip calls these functions, so that what the tools do is tested without files.
#ifndef CCSDS122X1B1_MAIN_TOOL_CUBE_HPP
#define CCSDS122X1B1_MAIN_TOOL_CUBE_HPP

#include <ccsds122x1b1/ccsds122x1.hpp>

#include "tool_support.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tool122x1 {

/// The options that describe the cube, the raw file and the coding; both tools take them.
inline constexpr std::array kCubeOptions{
    OptionSpec{.name = "width", .has_value = true},
    OptionSpec{.name = "height", .has_value = true},
    OptionSpec{.name = "bands", .has_value = true},
    OptionSpec{.name = "bit-depth", .has_value = true},
    OptionSpec{.name = "signed", .has_value = false},
    OptionSpec{.name = "layout", .has_value = true},
    OptionSpec{.name = "sample-bytes", .has_value = true},
    OptionSpec{.name = "byte-order", .has_value = true},
    OptionSpec{.name = "transform", .has_value = true},
    OptionSpec{.name = "transformed-bands", .has_value = true},
    OptionSpec{.name = "upshift", .has_value = true},
    OptionSpec{.name = "downshift", .has_value = true},
    OptionSpec{.name = "blocks-per-segment", .has_value = true},
    OptionSpec{.name = "segments-per-collection", .has_value = true},
    OptionSpec{.name = "word-bytes", .has_value = true},
    OptionSpec{.name = "region-height", .has_value = true},
    OptionSpec{.name = "float", .has_value = false}};

/// The options of the compressor only: what the headers carry and a decoder reads from them.
inline constexpr std::array kEncoderOptions{OptionSpec{.name = "omega", .has_value = true},
                                            OptionSpec{.name = "flip-mode", .has_value = true},
                                            OptionSpec{.name = "psi", .has_value = true},
                                            OptionSpec{.name = "aat-share", .has_value = true},
                                            OptionSpec{.name = "aat-q", .has_value = true},
                                            OptionSpec{.name = "aat-v", .has_value = true},
                                            OptionSpec{.name = "setup", .has_value = true},
                                            OptionSpec{.name = "user-data", .has_value = true}};

/// The option of the decompressor only.
inline constexpr std::array kDecoderOptions{OptionSpec{.name = "side-info", .has_value = true}};

/// What the options describe.
struct CubeSetup {
    ccsds122x1::CubeCoding base;     ///< the coding, without the elements of the AAT
    ccsds122x1::RawFormat raw;       ///< the layout of the raw file
    std::vector<std::int32_t> aat_q; ///< the matrices Q, from the file --aat-q
    std::vector<std::int32_t> aat_v; ///< the vectors V, from the file --aat-v
    std::string aat_q_path;          ///< the value of --aat-q, or empty
    std::string aat_v_path;          ///< the value of --aat-v, or empty
    std::string side_info_path;      ///< the value of --side-info, or empty

    /// @return the coding with the elements of the AAT that were read.
    [[nodiscard]] ccsds122x1::CubeCoding coding() const {
        ccsds122x1::CubeCoding coding = base;
        coding.aat.q = aat_q;
        coding.aat.v = aat_v;
        return coding;
    }
};

namespace internal {

/// @param[in] text a name.
/// @param[in] names the names that are allowed.
/// @return the position of the name, or the number of names when it is not one of them.
template <std::size_t N>
[[nodiscard]] std::size_t index_of(const std::string &text,
                                   const std::array<std::string_view, N> &names) {
    return static_cast<std::size_t>(std::ranges::find(names, text) - names.begin());
}

/// Reads an option whose value is one of a list of names.
///
/// @param[in] line the command line.
/// @param[in] name the option.
/// @param[in] names the allowed values.
/// @param[in,out] choice receives the position of the value; unchanged when the option is absent.
/// @return whether the option is absent or one of the names; a message was printed when not.
template <std::size_t N>
[[nodiscard]] bool read_choice(const CommandLine &line, const std::string &name,
                               const std::array<std::string_view, N> &names, std::size_t &choice) {
    const std::optional<std::string> text = line.value(name);
    if (!text.has_value()) {
        return true;
    }
    const std::size_t found = index_of(*text, names);
    if (found == N) {
        return fail(join({"option --", name, ": '", *text, "' is not one of the allowed names"}));
    }
    choice = found;
    return true;
}

inline constexpr std::array<std::string_view, 3> kLayouts{"bsq", "bip", "bil"};
inline constexpr std::array<std::string_view, 4> kTransforms{"identity", "iwt", "pot", "aat"};
inline constexpr std::array<std::string_view, 2> kFlipModes{"bypass", "stable"};
inline constexpr std::array<std::string_view, 3> kSetups{"never", "first", "always"};

/// @param[in] width NX, valid.
/// @return the smallest S' that is a whole number of block rows and at least 16, the default of
/// --blocks-per-segment (equation 92 of the standard then holds for every R).
[[nodiscard]] inline std::uint32_t default_blocks_per_segment(std::uint32_t width) {
    const auto columns = static_cast<std::uint32_t>(ccsds122x1::block_columns(width));
    return ((ccsds122x1::kMinBlocksPerSegment + columns - 1U) / columns) * columns;
}

/// Reads the sizes, the sample type and the transform.
///
/// @param[in] line the command line.
/// @param[in,out] setup receives the cube parameters.
/// @return whether they are valid; a message was printed when not.
[[nodiscard]] inline bool read_cube(const CommandLine &line, CubeSetup &setup) {
    constexpr std::array<std::string_view, 5> kRequired{"width", "height", "bands", "bit-depth",
                                                        "transform"};
    if (!std::ranges::all_of(kRequired, [&line](std::string_view name) {
            return line.value(std::string(name)).has_value();
        })) {
        return fail("options --width, --height, --bands, --bit-depth and --transform are required");
    }
    ccsds122x1::CubeParams &p = setup.base.cube;
    p.is_signed = line.value("signed").has_value();
    std::size_t transform = 0;
    if (!read_number(line, "width", ccsds122x1::kMinWidth, ccsds122x1::kMaxWidth, p.width) ||
        !read_number(line, "height", ccsds122x1::kMinHeight, ccsds122x1::kMaxHeight, p.height) ||
        !read_number(line, "bands", ccsds122x1::kMinBands, ccsds122x1::kMaxBands, p.bands) ||
        !read_number(line, "bit-depth", ccsds122x1::kMinBitDepth, ccsds122x1::kMaxBitDepth,
                     p.bit_depth) ||
        !read_choice(line, "transform", kTransforms, transform)) {
        return false;
    }
    p.transform = static_cast<ccsds122x1::SpectralTransform>(transform);
    p.transformed_bands = p.bands;
    return read_number(line, "transformed-bands", ccsds122x1::kMinBands, ccsds122x1::kMaxBands,
                       p.transformed_bands);
}

/// @param[in] params parameters whose other fields are set; R is changed.
/// @return the smallest R, from the number of segments of a band on, for which the parameters are
/// allowed (a single collection holds the whole cube; equations 92 and 93 and K at most 65535
/// hold), or 65536 when no R makes them so (the parameters are then refused for another reason).
[[nodiscard]] inline std::uint32_t default_segments_per_collection(ccsds122x1::CubeParams params) {
    // The segments of a band (equation 91 of the standard), counted here because
    // segments_per_band() asks for parameters that are already valid.
    const std::uint64_t blocks =
        ccsds122x1::block_columns(params.width) * ccsds122x1::block_rows(params.height);
    const std::uint64_t first =
        (blocks + params.blocks_per_segment - 1U) / params.blocks_per_segment;
    for (std::uint64_t r = std::max<std::uint64_t>(first, ccsds122x1::kMinSegmentsPerCollection);
         r <= ccsds122x1::kMaxSegmentsPerCollection; ++r) {
        params.segments_per_collection = static_cast<std::uint32_t>(r);
        if (ccsds122x1::validate_cube_params(params) == ccsds122x1::Status::Ok &&
            ccsds122x1::validate_region_counts(params) == ccsds122x1::Status::Ok) {
            return params.segments_per_collection;
        }
    }
    return ccsds122x1::kMaxSegmentsPerCollection;
}

/// Reads the shifts, the segments and the transform's own parameters.
///
/// @param[in] line the command line.
/// @param[in,out] setup receives them; read_cube() was called.
/// @param[in] decoder whether it is the decompressor (the header parameters are not read).
/// @return whether they are valid; a message was printed when not.
[[nodiscard]] inline bool read_coding(const CommandLine &line, CubeSetup &setup, bool decoder) {
    ccsds122x1::CubeCoding &coding = setup.base;
    ccsds122x1::CubeParams &p = coding.cube;
    p.blocks_per_segment = default_blocks_per_segment(p.width);
    p.segments_per_collection = ccsds122x1::kMinSegmentsPerCollection;
    p.word_size = 1U;
    if (!read_number(line, "upshift", 0, ccsds122x1::kMaxShift, p.upshift) ||
        !read_number(line, "downshift", 0, ccsds122x1::kMaxShift, p.downshift) ||
        !read_number(line, "blocks-per-segment", ccsds122x1::kMinBlocksPerSegment,
                     ccsds122x1::kMaxBlocksPerSegment, p.blocks_per_segment) ||
        !read_number(line, "segments-per-collection", ccsds122x1::kMinSegmentsPerCollection,
                     ccsds122x1::kMaxSegmentsPerCollection, p.segments_per_collection) ||
        !read_number(line, "word-bytes", ccsds122x1::kMinWordSize, ccsds122x1::kMaxWordSize,
                     p.word_size) ||
        !read_number(line, "region-height", 1, ccsds122x1::kMaxRegionHeight, p.region_height)) {
        return false;
    }
    if (ccsds122x1::uses_regions(p.transform) && !line.value("region-height").has_value()) {
        return fail("--region-height is required for the POT and the AAT");
    }
    if (!line.value("segments-per-collection").has_value()) {
        p.segments_per_collection = default_segments_per_collection(p);
    }
    coding.band = ccsds122x1::lossless_band_coding(p.word_size);
    coding.band.integer_dwt = !line.value("float").has_value();
    if (decoder) {
        return true;
    }
    std::size_t flip = static_cast<std::size_t>(coding.flip_mode);
    std::size_t policy = static_cast<std::size_t>(coding.setup);
    if (!read_number(line, "omega", ccsds122x1::kMinOmega, ccsds122x1::kMaxOmega, coding.omega) ||
        !read_choice(line, "flip-mode", kFlipModes, flip) ||
        !read_number(line, "psi", 0, ccsds122x1::kMaxPsi, coding.psi) ||
        !read_number(line, "aat-share", 0, 31, coding.aat.share) ||
        !read_choice(line, "setup", kSetups, policy) ||
        !read_number(line, "user-data", 0, 255, coding.user_data)) {
        return false;
    }
    coding.flip_mode = static_cast<ccsds122x1::FlipMode>(flip);
    coding.setup = static_cast<ccsds122x1::SetupMetadataPolicy>(policy);
    setup.aat_q_path = line.value("aat-q").value_or("");
    setup.aat_v_path = line.value("aat-v").value_or("");
    return true;
}

/// Reads the layout of the raw file.
///
/// @param[in] line the command line.
/// @param[in,out] setup receives the layout; the coding was read.
/// @param[in] decoder whether it is the decompressor (the raw file is the decoded cube).
/// @return whether it is valid; a message was printed when not.
[[nodiscard]] inline bool read_raw_options(const CommandLine &line, CubeSetup &setup,
                                           bool decoder) {
    const ccsds122x1::CubeCoding &coding = setup.base;
    const ccsds122x1::SampleKind kind =
        decoder ? ccsds122x1::decoded_sample_kind(coding)
                : ccsds122x1::SampleKind{.bit_depth = coding.cube.bit_depth,
                                         .is_signed = coding.cube.is_signed};
    ccsds122x1::RawFormat &raw = setup.raw;
    raw.sample_bytes = ccsds122x1::default_sample_bytes(kind.bit_depth);
    std::size_t layout = 0;
    if (!read_number(line, "sample-bytes", 1, 4, raw.sample_bytes) ||
        !read_choice(line, "layout", kLayouts, layout)) {
        return false;
    }
    raw.layout = static_cast<ccsds122x1::SampleLayout>(layout);
    if (const std::optional<std::string> order = line.value("byte-order")) {
        if (*order != "little" && *order != "big") {
            return fail("option --byte-order is little or big");
        }
        raw.big_endian = *order == "big";
    }
    if (!ccsds122x1::is_valid_raw_format(raw, kind.bit_depth)) {
        return fail("the sample size must be 1, 2 or 4 bytes and hold the bit depth");
    }
    return true;
}

} // namespace internal

/// Reads every option that describes the cube, the coding and the raw file.
///
/// @param[in] line the command line.
/// @param[out] setup the result.
/// @param[in] decoder whether it is the decompressor.
/// @return whether the options are valid; a message was printed when not. The sizes of Q and V
/// are not checked (finish_setup()).
[[nodiscard]] inline bool read_cube_setup(const CommandLine &line, CubeSetup &setup, bool decoder) {
    setup = CubeSetup{};
    if (!internal::read_cube(line, setup) || !internal::read_coding(line, setup, decoder)) {
        return false;
    }
    if (decoder) {
        setup.side_info_path = line.value("side-info").value_or("");
    }
    if (ccsds122x1::validate_coding(setup.coding(), true) != ccsds122x1::Status::Ok) {
        return fail("the parameters are not allowed by the standard");
    }
    return internal::read_raw_options(line, setup, decoder);
}

/// @param[in] path a text file of integers separated by white space.
/// @param[out] values the integers, 32 bits each.
/// @return whether it was read; a message was printed when not.
[[nodiscard]] inline bool read_integers(const std::string &path,
                                        std::vector<std::int32_t> &values) {
    std::ifstream in(path);
    if (!in) {
        return fail(join({"cannot read ", path}));
    }
    values.clear();
    long long value = 0;
    while (in >> value) {
        if (value < INT32_MIN || value > INT32_MAX) {
            return fail(join({path, ": a number does not fit 32 bits"}));
        }
        values.push_back(static_cast<std::int32_t>(value));
    }
    return in.eof() ? true : fail(join({path, ": not a list of integers"}));
}

/// Reads the files of the AAT (the compressor) and checks the coding as the compressor needs it.
///
/// @param[in,out] setup the result of read_cube_setup() for the compressor; receives Q and V.
/// @return whether the AAT files are there when the transform needs them and the coding is
/// allowed with them; a message was printed when not.
[[nodiscard]] inline bool finish_setup(CubeSetup &setup) {
    if (setup.base.cube.transform == ccsds122x1::SpectralTransform::Aat) {
        if (setup.aat_q_path.empty() || setup.aat_v_path.empty()) {
            return fail("the AAT needs --aat-q and --aat-v");
        }
        if (!read_integers(setup.aat_q_path, setup.aat_q) ||
            !read_integers(setup.aat_v_path, setup.aat_v)) {
            return false;
        }
    }
    if (ccsds122x1::validate_coding(setup.coding(), false) != ccsds122x1::Status::Ok) {
        return fail("the parameters are not allowed by the standard, or Q and V are too short");
    }
    return true;
}

/// The arrays of the library, owned.
struct CubeArena {
    std::vector<std::int32_t> bands;
    std::vector<std::int32_t> work32;
    std::vector<std::int64_t> work64;
    std::vector<ccsds122x1::PotOperation> operations;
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
    std::vector<ccsds122x1::CollectionInfo> collections;
    std::vector<std::size_t> band_offsets;
    std::vector<std::uint8_t> stage;
    std::vector<ccsds122x1::BandState> band_states;
    std::vector<std::int32_t> coefficients;
    std::vector<std::int32_t> scratch;
    std::vector<std::int32_t> segment;
    std::vector<ccsds122::BlockHistory> history;
    std::vector<ccsds122::DecodeBlockState> blocks;
    std::vector<std::uint8_t> unknown;
    std::vector<double> real;
    std::vector<double> real_work;

    /// @param[in] s cube_sizes() of a coding.
    /// @param[in] stage_bytes the size of the staging area of the encoder (0 for the decoder).
    CubeArena(const ccsds122x1::CubeSizes &s, std::size_t stage_bytes)
        : bands(s.bands), work32(s.work32), work64(s.work64), operations(s.pot_operations),
          slots(s.pot_bands), plan_scratch(2U * s.pot_bands), detail_index(s.pot_bands),
          means(s.pot_means), pot_b(s.pot_pairs), pot_c(s.pot_pairs), flip(s.pot_pairs),
          last_flips(s.pot_operations), aat_v(s.aat_v), aat_q(s.aat_q), table(s.table),
          collections(s.collections), band_offsets(s.band_offsets), stage(stage_bytes),
          band_states(s.band_states), coefficients(s.coefficients), scratch(s.band.scratch),
          segment(s.band.segment), history(s.band.blocks), blocks(s.band.blocks),
          unknown(s.band.segment), real(s.real), real_work(s.band.real_work) {}

    /// @return the arrays as the views that the library takes.
    [[nodiscard]] ccsds122x1::CubeMemory memory() {
        ccsds122x1::CubeMemory m;
        m.bands = bands;
        m.work32 = work32;
        m.work64 = work64;
        m.pot = ccsds122x1::PotMemory{.operations = operations,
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

/// What the decompressor made of a compressed image.
struct Decompressed {
    std::vector<std::uint8_t> raw;     ///< the raw cube
    ccsds122x1::DecodeSummary summary; ///< what decode_cube found
    std::string side_info;             ///< AAT only: Psi, V and Q of every region, as text
};

/// The compressor without the files.
///
/// @param[in] setup the result of read_cube_setup() and finish_setup().
/// @param[in] raw the raw cube.
/// @return the compressed image, or a description of what failed.
[[nodiscard]] inline std::expected<std::vector<std::uint8_t>, std::string>
compress_bytes(const CubeSetup &setup, std::span<const std::uint8_t> raw) {
    const ccsds122x1::CubeCoding coding = setup.coding();
    const std::size_t bound = ccsds122x1::max_compressed_bytes(coding);
    CubeArena arena(ccsds122x1::cube_sizes(coding, false), bound);
    std::vector<std::int32_t> volume(ccsds122x1::volume_samples(coding, false));
    std::vector<std::uint8_t> out(bound);
    const auto done =
        ccsds122x1::compress_cube(coding, setup.raw, raw, arena.memory(), volume, out);
    if (!done) {
        return std::unexpected(describe(done.error()));
    }
    out.resize(done->bytes);
    return out;
}

/// @param[in] coding a valid AAT coding for the decoder.
/// @param[in] aat the side information that decode_cube gave.
/// @return one line "region r psi P", then "v" and the NZ elements, then one "q" line of NZ
/// elements per output band, for each region.
[[nodiscard]] inline std::string side_info_text(const ccsds122x1::CubeCoding &coding,
                                                const ccsds122x1::AatOutput &aat) {
    const ccsds122x1::CubeParams &p = coding.cube;
    std::string text;
    const auto numbers = [&text](std::string_view label, std::span<const std::int32_t> values) {
        text.append(label);
        for (const std::int32_t value : values) {
            text.append(" ").append(std::to_string(value));
        }
        text.append("\n");
    };
    for (std::size_t r = 0; r < aat.psi.size(); ++r) {
        text.append("region ").append(std::to_string(r)).append(" psi ");
        text.append(std::to_string(aat.psi[r])).append("\n");
        numbers("v", std::span<const std::int32_t>(aat.v).subspan(r * p.bands, p.bands));
        for (std::size_t row = 0; row < p.transformed_bands; ++row) {
            const std::size_t first = ((r * p.transformed_bands) + row) * p.bands;
            numbers("q", std::span<const std::int32_t>(aat.q).subspan(first, p.bands));
        }
    }
    return text;
}

/// The decompressor without the files.
///
/// @param[in] setup the result of read_cube_setup().
/// @param[in] in the compressed image.
/// @return the raw cube and what was found, or a description of what failed.
[[nodiscard]] inline std::expected<Decompressed, std::string>
decompress_bytes(const CubeSetup &setup, std::span<const std::uint8_t> in) {
    const ccsds122x1::CubeCoding coding = setup.coding();
    CubeArena arena(ccsds122x1::cube_sizes(coding, true), 0U);
    std::vector<std::int32_t> volume(ccsds122x1::volume_samples(coding, true));
    const ccsds122x1::AatOutputSizes sizes = ccsds122x1::aat_output_sizes(coding);
    std::vector<std::int32_t> aat_q(sizes.q);
    std::vector<std::int32_t> aat_v(sizes.v);
    std::vector<std::uint8_t> aat_psi(sizes.psi);
    const ccsds122x1::AatOutput aat{.q = aat_q, .v = aat_v, .psi = aat_psi};
    const ccsds122x1::CubeShape shape{.width = coding.cube.width,
                                      .height = coding.cube.height,
                                      .bands = coding.cube.transformed_bands};
    Decompressed result;
    result.raw.resize(static_cast<std::size_t>(ccsds122x1::raw_cube_bytes(shape, setup.raw)));
    const auto done =
        ccsds122x1::decompress_cube(coding, setup.raw, in, arena.memory(), volume, aat, result.raw);
    if (!done) {
        return std::unexpected(describe(done.error()));
    }
    result.summary = *done;
    if (coding.cube.transform == ccsds122x1::SpectralTransform::Aat) {
        result.side_info = side_info_text(coding, aat);
    }
    return result;
}

} // namespace tool122x1

#endif // CCSDS122X1B1_MAIN_TOOL_CUBE_HPP
