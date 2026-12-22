// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// The output that fuzz_core_vs_reference and fuzz_header_vs_reference define for an input: the
// production core and the independent reference model (reference/) run on the same cube and the
// same parameters, and every difference is a failure. The output is a short text of what was
// compared; a difference prints what differs and ends the program. Input format: format_cube.hpp;
// the core side is core_cube.hpp.
//
// How the two sides are put together is decided in one place each: the reference model through
// ref_params and ref_switches (its switches stay at their defaults except the width of the AAT
// bit depth, which the core reads whatever it is), the core through core_cube.hpp.
#ifndef CCSDS122X1B1_FUZZ_OUTPUT_CUBE_HPP
#define CCSDS122X1B1_FUZZ_OUTPUT_CUBE_HPP

#include "core_cube.hpp"
#include "format_cube.hpp"
#include "reference/codec.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace testing122x1 {
namespace cubecmp {

namespace ref = reference;
using corecube::CubeInput;

/// The differences found by one run.
class Report {
  public:
    /// @param[in] note what differs.
    void add(const std::string &note) { notes_.push_back(note); }

    /// @param[in] name the name of the harness.
    /// @return nothing; prints every difference and ends the program when there is one.
    void finish(const char *name) const {
        if (notes_.empty()) {
            return;
        }
        for (const std::string &note : notes_) {
            static_cast<void>(std::fprintf(stderr, "%s: DIFFERENCE: %s\n", name, note.c_str()));
        }
        std::abort();
    }

  private:
    std::vector<std::string> notes_;
};

/// @param[in] in the input.
/// @return the parameters of the model.
[[nodiscard]] inline ref::Params ref_params(const CubeInput &in) {
    ref::Params p;
    p.nx = static_cast<ref::Size>(in.width);
    p.ny = static_cast<ref::Size>(in.lines);
    p.nz = static_cast<ref::Size>(in.bands);
    p.bit_depth = static_cast<int>(in.depth);
    p.is_signed = in.is_signed();
    p.upshift = static_cast<int>(in.upshift);
    p.downshift = static_cast<int>(in.downshift);
    p.transform = static_cast<ref::Transform>(in.transform);
    p.omega = static_cast<int>(in.omega);
    p.flip_mode = in.stable() ? ref::FlipMode::Stable : ref::FlipMode::Bypass;
    p.region_height = static_cast<int>(in.region_height);
    p.psi = static_cast<int>(in.psi);
    p.ntz = static_cast<ref::Size>(in.outputs);
    p.s_prime = static_cast<ref::Int>(in.blocks);
    p.r_segments = static_cast<ref::Int>(in.segments);
    p.word_bytes = static_cast<int>(in.word);
    p.user_data = static_cast<int>(in.user);
    p.setup = in.setup == 0U   ? ref::SetupPolicy::Never
              : in.setup == 1U ? ref::SetupPolicy::FirstOnly
                               : ref::SetupPolicy::Always;
    if (in.transform == 3U && !in.layout_only) {
        for (std::uint64_t r = 0; r < inputfmt::cube::region_total(in); ++r) {
            const inputfmt::cube::Elements &e =
                corecube::elements_of(in, static_cast<std::size_t>(r));
            p.affine.push_back(ref::AffineOp{.q = e.q, .v = e.v});
        }
    }
    return p;
}

/// @param[in] in the input.
/// @return the switches of the model: the defaults, but for the width of the AAT bit depths.
[[nodiscard]] inline ref::ReadingSwitches ref_switches(const CubeInput &in) {
    ref::ReadingSwitches d;
    d.aat_depth = in.full32 ? ref::AatDepth::Full32 : ref::AatDepth::Minimal;
    return d;
}

/// @param[in] in the input.
/// @return the image of the input as a cube of the model.
[[nodiscard]] inline ref::Cube ref_image(const CubeInput &in) {
    ref::Cube image(static_cast<ref::Size>(in.width), static_cast<ref::Size>(in.lines),
                    static_cast<ref::Size>(in.bands));
    image.v.assign(in.samples.begin(), in.samples.end());
    return image;
}

/// Compares two sequences of integers.
///
/// @tparam A an integer type.
/// @tparam B an integer type.
/// @param[in,out] report the differences.
/// @param[in] what the name of what is compared.
/// @param[in] expected the values of the model.
/// @param[in] got the values of the core.
template <typename A, typename B>
inline void same(Report &report, const std::string &what, const std::vector<A> &expected,
                 const std::vector<B> &got) {
    if (expected.size() != got.size()) {
        report.add(what + ": " + std::to_string(expected.size()) + " values in the model, " +
                   std::to_string(got.size()) + " in the core");
        return;
    }
    std::size_t count = 0;
    std::size_t first = 0;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        if (static_cast<long long>(expected[i]) != static_cast<long long>(got[i])) {
            first = count == 0U ? i : first;
            ++count;
        }
    }
    if (count > 0U) {
        report.add(what + ": " + std::to_string(count) + " differences, the first at " +
                   std::to_string(first) + " (model " + std::to_string(expected[first]) +
                   ", core " + std::to_string(got[first]) + ")");
    }
}

/// @param[in] value any value.
/// @return it as text.
template <typename T> [[nodiscard]] inline std::string text(const T &value) {
    return std::to_string(value);
}

/// @param[in] side the model's side information of a region.
/// @param[in] region the core's.
/// @param[in] plan the core's plan: operations and the map of the detail outputs.
/// @param[in] where what is compared, for the text.
/// @param[in,out] report the differences.
inline void same_region(const ref::RegionSide &side, const corecube::PotRegion &region,
                        const corecube::Encoded &plan, const std::string &where, Report &report) {
    same(report, where + " means", side.means, region.means);
    const std::size_t nz = side.means.size();
    for (std::size_t z = 1; z < nz; ++z) {
        const ref::OpRecord &op = side.ops[z - 1U];
        const std::size_t k = plan.detail_index[z];
        const ccsds122x1::PotOperation &core_op = plan.operations[k];
        const std::string at = where + " R(" + text(z) + ")";
        if (core_op.level != static_cast<std::uint32_t>(op.level) || core_op.index != op.index ||
            core_op.unbalanced == op.balanced) {
            report.add(at + ": operation level " + text(op.level) + " index " + text(op.index) +
                       (op.balanced ? " balanced" : " unbalanced") + " in the model, level " +
                       text(core_op.level) + " index " + text(core_op.index) +
                       (core_op.unbalanced ? " unbalanced" : " balanced") + " in the core");
            continue;
        }
        if (op.b != region.b[k] || op.c != region.c[k] || op.flip != (region.flip[k] != 0U)) {
            report.add(at + ": B " + text(op.b) + " C " + text(op.c) + " flip " + text(op.flip) +
                       " in the model, B " + text(region.b[k]) + " C " + text(region.c[k]) +
                       " flip " + text(static_cast<int>(region.flip[k])) + " in the core");
        }
    }
}

/// @param[in] in the input.
/// @param[in] encoded the core's encoding.
/// @param[in,out] report the differences.
/// @return nothing; checks that the flips follow from B and C with the core's own function.
inline void check_derived_flips(const CubeInput &in, const corecube::Encoded &encoded,
                                Report &report) {
    using namespace ccsds122x1;
    const corecube::PotPlanMemory memory(static_cast<std::uint32_t>(in.bands));
    std::vector<corecube::PotRegion> derived = encoded.regions;
    for (std::size_t r = 0; r < derived.size(); ++r) {
        const PotSideInfo info = corecube::side_views(derived[r]);
        PotSideInfo previous;
        const bool has_previous = r > 0U && in.stable();
        if (has_previous) {
            previous = corecube::side_views(derived[r - 1U]);
        }
        pot_derive_flips(memory.plan, in.stable() ? FlipMode::Stable : FlipMode::Bypass,
                         has_previous ? &previous : nullptr, info);
        if (derived[r].flip != encoded.regions[r].flip) {
            report.add("pot_derive_flips differs from the flips of the encoder in region " +
                       text(r));
        }
    }
}

/// @param[in] data an input of fuzz_core_vs_reference.
/// @return the output: what was compared. The program ends when the core and the model differ.
[[nodiscard]] inline std::string core_vs_reference_output(std::span<const std::uint8_t> data) {
    const CubeInput in = inputfmt::cube::parse(data);
    if (in.layout_only) {
        return "layout only: nothing to compare here\n";
    }
    if (in.transform == 3U && !inputfmt::cube::aat_within_range(in)) {
        return "skipped: an output of the AAT would not fit the downshift\n";
    }
    Report report;
    const ref::Params p = ref_params(in);
    const std::expected<ref::EncodeResult, std::string> model =
        ref::encode_cube(p, ref_image(in), ref_switches(in));
    const corecube::Encoded core = corecube::encode_samples(in);
    const bool core_ok = core.status == ccsds122x1::Status::Ok;
    if (model.has_value() != core_ok) {
        report.add(
            std::string("the model ") + (model ? "accepts" : ("refuses (" + model.error() + ")")) +
            " and the core " +
            (core_ok ? "accepts" : "refuses with status " + text(static_cast<int>(core.status))));
        report.finish("fuzz_core_vs_reference");
    }
    if (!core_ok) {
        return "refused by both\n";
    }
    same(report, "I-up", model->upshifted.v, core.upshifted);
    same(report, "T", model->transformed.v, core.transformed);
    same(report, "T-down", model->downshifted.v, core.downshifted);
    if (in.transform == 2U) {
        if (model->pot.region.size() != core.regions.size()) {
            report.add("the number of regions differs");
        } else {
            for (std::size_t r = 0; r < core.regions.size(); ++r) {
                same_region(model->pot.region[r], core.regions[r], core, "region " + text(r),
                            report);
            }
            check_derived_flips(in, core, report);
        }
    }
    if (in.transform != 3U) {
        const std::expected<ref::Cube, std::string> model_image =
            ref::decode_cube(p, model->headers, model->downshifted);
        std::vector<corecube::PotRegion> regions = core.regions;
        corecube::Decoded back;
        corecube::invert_samples(in, core.downshifted, regions, back);
        if (!model_image) {
            report.add("the model does not invert its own output: " + model_image.error());
        } else if (back.status != ccsds122x1::Status::Ok) {
            report.add("the core refuses to invert: " + back.note);
        } else if (back.fits) {
            same(report, "inverse", model_image->v, back.image);
            if (in.downshift == 0U) {
                same(report, "lossless (D = 0) against the input", in.samples, back.image);
            }
        }
    }
    report.finish("fuzz_core_vs_reference");
    return "transform " + text(in.transform) + " bands " + text(in.bands) + " compared\n";
}

/// @param[in] in the input.
/// @param[in] h what the model reads in a header.
/// @param[in] c what the core reads in the same header.
/// @param[in] where the collection, for the text.
/// @param[in,out] report the differences.
inline void same_fields(const CubeInput &in, const ref::ParsedHeader &h,
                        const corecube::ReadHeader &c, const std::string &where, Report &report) {
    const auto check = [&](const char *name, long long expected, long long got) {
        if (expected != got) {
            report.add(where + " " + name + ": " + text(expected) + " in the model, " + text(got) +
                       " in the core");
        }
    };
    check("user data", h.user_data, c.mandatory.user_data);
    check("segments per band", static_cast<long long>(h.segments_per_band) % 65536,
          c.mandatory.segments_per_band % 65536U);
    check("first", h.first, c.mandatory.first_collection);
    check("last", h.last, c.mandatory.last_collection);
    check("setup flag", h.has_setup, c.has_setup);
    if (h.has_setup && c.has_setup) {
        check("NTZ", static_cast<long long>(h.ntz), c.setup.transformed_bands % 65536U);
        check("U", h.upshift, c.setup.upshift);
        check("D", h.downshift, c.setup.downshift);
        check("sample type", h.is_signed, c.setup.is_signed);
        check("bit depth", h.bit_depth, c.setup.bit_depth % 16U);
        check("word size", h.word_bytes, c.setup.word_size % 8U);
        check("transform", h.transform, static_cast<int>(c.setup.transform));
    }
    if (in.transform == 2U || in.transform == 3U) {
        check("regions", static_cast<long long>(h.regions), c.regions);
        check("region height", h.region_height, c.region_height);
    }
    if (in.transform == 2U) {
        check("omega", h.omega, c.omega);
        check("flip mode", h.flip_mode == ref::FlipMode::Stable, c.stable);
    }
    if (in.transform == 3U) {
        check("psi", h.psi, c.psi);
        check("repeat", h.repeat, c.repeat);
    }
}

/// Compares the POT side information that the model read with the core's.
///
/// @param[in] in the input.
/// @param[in] h what the model reads.
/// @param[in] c what the core reads.
/// @param[in] encoded the core's plan (the map from the detail outputs to the operations).
/// @param[in] where the collection, for the text.
/// @param[in,out] report the differences.
inline void same_pot_side(const CubeInput &in, const ref::ParsedHeader &h,
                          const corecube::ReadHeader &c, const corecube::Encoded &encoded,
                          const std::string &where, Report &report) {
    const std::size_t nz = static_cast<std::size_t>(in.bands);
    const std::size_t operations = nz - 1U;
    if (h.region_side.size() * nz != c.means.size()) {
        report.add(where + ": the number of regions read differs");
        return;
    }
    for (std::size_t r = 0; r < h.region_side.size(); ++r) {
        for (std::size_t z = 0; z < nz; ++z) {
            if (h.region_side[r].means[z] != c.means[(r * nz) + z]) {
                report.add(where + " region " + text(r) + " mean " + text(z) + " differs");
            }
        }
        for (std::size_t z = 1; z < nz; ++z) {
            const ref::OpRecord &op = h.region_side[r].ops[z - 1U];
            const std::size_t k = (r * operations) + encoded.detail_index[z];
            if (op.b != c.b[k] || op.c != c.c[k]) {
                report.add(where + " region " + text(r) + " pair R(" + text(z) + "): B " +
                           text(op.b) + " C " + text(op.c) + " in the model, B " + text(c.b[k]) +
                           " C " + text(c.c[k]) + " in the core");
            }
        }
    }
    if (h.flip_mode == ref::FlipMode::Stable) { // the mode of the header, which may be tampered
        for (std::size_t z = 1; z < nz; ++z) {
            if (h.last_flips[z - 1U] != (c.last_flips[encoded.detail_index[z]] != 0U)) {
                report.add(where + " last flip " + text(z) + " differs");
            }
        }
    }
}

/// Compares the AAT side information that the model read with the core's.
///
/// @param[in] in the input.
/// @param[in] h what the model reads.
/// @param[in] c what the core reads.
/// @param[in] where the collection, for the text.
/// @param[in,out] report the differences.
inline void same_aat_side(const CubeInput &in, const ref::ParsedHeader &h,
                          const corecube::ReadHeader &c, const std::string &where, Report &report) {
    const std::size_t nz = static_cast<std::size_t>(in.bands);
    const std::size_t matrix = static_cast<std::size_t>(in.outputs) * nz;
    if (h.ops.size() * nz > c.vectors.size() || h.ops.size() * matrix > c.matrices.size()) {
        report.add(where + ": the number of instances of Q and V differs");
        return;
    }
    for (std::size_t r = 0; r < h.ops.size(); ++r) {
        for (std::size_t i = 0; i < nz; ++i) {
            if (h.ops[r].v[i] != c.vectors[(r * nz) + i]) {
                report.add(where + " instance " + text(r) + " v(" + text(i) + ") differs");
            }
        }
        for (std::size_t i = 0; i < matrix; ++i) {
            if (h.ops[r].q[i] != c.matrices[(r * matrix) + i]) {
                report.add(where + " instance " + text(r) + " q(" + text(i) + ") differs");
            }
        }
    }
}

/// The collections to compare in the layout-only mode: the first two and the last two.
///
/// @param[in] count the number of collections.
/// @return their indices, without repeats.
[[nodiscard]] inline std::vector<std::uint64_t> sampled_collections(std::uint64_t count) {
    std::vector<std::uint64_t> out;
    for (const std::uint64_t c : {std::uint64_t{0}, std::uint64_t{1}, count - 2U, count - 1U}) {
        if (c < count && std::find(out.begin(), out.end(), c) == out.end()) {
            out.push_back(c);
        }
    }
    return out;
}

/// The layout-only mode: sizes and parameters that no cube could hold, only the numbers of the
/// collections and the headers that need no side information.
///
/// @param[in] input the input.
/// @return the output.
[[nodiscard]] inline std::string layout_output(const CubeInput &input) {
    using namespace ccsds122x1;
    CubeInput in = input;
    in.transform = in.transform == 3U ? 2U : in.transform; // the AAT has the layout of the POT
    Report report;
    const ref::Params p = ref_params(in);
    const std::string refusal = ref::check_params(p, ref_switches(in));
    const CubeParams cp = corecube::core_params(in);
    Status status = validate_cube_params(cp);
    if (status == Status::Ok && uses_regions(cp.transform)) {
        status = validate_region_counts(cp); // K above 65535: both refuse
    }
    const bool model_ok = refusal.empty();
    if (model_ok != (status == Status::Ok)) {
        report.add(std::string("the model ") +
                   (model_ok ? "accepts" : ("refuses (" + refusal + ")")) + " and the core " +
                   (status == Status::Ok ? "accepts" : "refuses"));
    }
    if (!model_ok || status != Status::Ok) {
        report.finish("fuzz_header_vs_reference");
        return "refused by both\n";
    }
    const ref::Layout layout = ref::make_layout(p);
    const auto check = [&](const char *name, std::uint64_t expected, std::uint64_t got) {
        if (expected != got) {
            report.add(std::string(name) + ": " + text(expected) + " in the model, " + text(got) +
                       " in the core");
        }
    };
    check("blocks per line", layout.blocks_x, block_columns(cp.width));
    check("block lines", layout.blocks_y, block_rows(cp.height));
    check("segments per band", layout.segments, segments_per_band(cp));
    check("collections", layout.collections, collection_count(cp));
    check("R'", layout.last_segments, last_collection_segments(cp));
    check("blocks of the last segment", layout.last_blocks, last_segment_blocks(cp));
    if (uses_regions(cp.transform)) {
        check("regions", layout.regions, region_count(cp));
        check("K", layout.k, regions_per_collection(cp));
        check("K'", layout.k_last, last_collection_regions(cp));
    }
    if (in.transform <= 1U) {
        corecube::Encoded out;
        for (const std::uint64_t c : sampled_collections(collection_count(cp))) {
            const std::size_t before = out.headers.size();
            corecube::write_header(in, out, c);
            if (out.headers.size() == before) {
                report.add("the core cannot write the header of collection " + text(c));
                break;
            }
            const std::expected<ref::Bits, std::string> bits =
                ref::collection_header(p, layout, c, ref::PotSide{}, ref_switches(in));
            if (!bits ||
                *bits != corecube::bit_string(out.headers.back(), out.header_bits.back())) {
                report.add("the header of collection " + text(c) + " differs");
            }
        }
    }
    report.finish("fuzz_header_vs_reference");
    return "layout compared: " + text(layout.collections) + " collections\n";
}

/// Whether the core has a reason to refuse a header that the model reads, besides the reasons that
/// both have (a reserved bit, a padding bit, the end of the data). The standard does not say what
/// a decoder does with a header that no compressor can write; the core refuses these.
///
/// @param[in] in the input (the parameters the core is told).
/// @param[in] h what the model read.
/// @param[in] expected_regions K or K' of the collection.
/// @return the reason, or an empty string when the core has none.
[[nodiscard]] inline std::string core_refusal_reason(const CubeInput &in,
                                                     const ref::ParsedHeader &h,
                                                     std::uint64_t expected_regions) {
    if (h.has_setup && h.upshift > h.downshift + 5) {
        return "U - D above 5 (3.2.1)";
    }
    if (in.transform >= 2U && h.region_height > 32) {
        return "Region Height code 6 or 7";
    }
    if (in.transform >= 2U && h.regions != expected_regions) {
        return "Number of Regions is not K or K' (the caller's memory is sized from them)";
    }
    if (in.transform == 3U && h.input_z != in.bands % 65536U) {
        return "Input Z Size is not N_Z";
    }
    if (in.transform == 3U && !h.repeat &&
        std::all_of(h.ops.begin(), h.ops.end(), [&h](const ref::AffineOp &op) {
            return op.q == h.ops.front().q && op.v == h.ops.front().v;
        })) {
        return "Repeat 0 although every region has the same Q and V (table 5-6)";
    }
    return "";
}

/// The header of one collection with one bit inverted, or cut: how the core and the model read it.
/// When the core accepts it the model must accept it and read the same fields. When the model
/// accepts it and the core does not, the core must have one of the reasons of core_refusal_reason.
/// A tampered Setup Metadata that changes the transform or the word size is not compared: the model
/// follows the Setup Metadata, the core is told the parameters by the caller.
///
/// @param[in] in the input.
/// @param[in] p the parameters of the model.
/// @param[in] model the model's encoding (the headers).
/// @param[in] core the core's encoding (the map of the POT plan).
/// @param[in,out] report the differences.
/// @return how the two read it: both accept, both refuse, the core is stricter (with the reason),
/// or not compared.
inline std::string check_tamper(const CubeInput &in, const ref::Params &p,
                                const ref::EncodeResult &model, const corecube::Encoded &core,
                                Report &report) {
    const std::size_t c = static_cast<std::size_t>(in.tamper_collection % model.headers.size());
    ref::Bits bits = model.headers[c];
    if (in.cut) {
        bits.resize(8U * static_cast<std::size_t>(in.tamper_position % (bits.size() / 8U)));
    } else {
        const std::size_t at = static_cast<std::size_t>(in.tamper_position % bits.size());
        bits[at] = bits[at] == '0' ? '1' : '0';
    }
    const std::string where =
        std::string(in.cut ? "cut" : "inverted bit") + " of collection " + text(c);
    const ref::Layout layout = ref::make_layout(p);
    const std::expected<ref::ParsedHeader, std::string> parsed = ref::parse_header(bits, p, layout);
    const bool model_ok = parsed.has_value() && parsed->bits == bits.size();
    const corecube::ReadHeader read =
        corecube::read_header(in, c, corecube::bytes_of(bits), core.detail_index);
    const bool core_ok = read.status == ccsds122x1::Status::Ok && read.bits == bits.size();
    if (bits.size() >= 72U && bits[26] == '1') { // the Setup Metadata: the transform and W
        const auto field = [&bits](std::size_t first, std::size_t width) {
            unsigned value = 0;
            for (std::size_t i = first; i < first + width; ++i) {
                value = (2U * value) + (bits[i] == '1' ? 1U : 0U);
            }
            return value;
        };
        if (field(70, 2) != in.transform || field(64, 3) != in.word % 8U) {
            return "not compared (the transform or the word size of the setup differs)";
        }
    }
    if (core_ok && !model_ok) {
        report.add(where + ": the core accepts a header that the model refuses (" +
                   (parsed ? std::string("bits after the padding") : parsed.error()) + ")");
    } else if (model_ok && !core_ok) {
        const std::string reason =
            core_refusal_reason(in, *parsed, corecube::region_count_of(in, c));
        if (reason.empty()) {
            report.add(where + ": the core refuses a header that the model reads (status " +
                       text(static_cast<int>(read.status)) + ")");
        }
        return "core stricter: " + reason;
    } else if (model_ok && core_ok) {
        same_fields(in, *parsed, read, where, report);
        if (in.transform == 2U) {
            same_pot_side(in, *parsed, read, core, where, report);
        } else if (in.transform == 3U) {
            same_aat_side(in, *parsed, read, where, report);
        }
        return "both accept";
    }
    return "both refuse";
}

/// @param[in] data an input of fuzz_header_vs_reference.
/// @return the output: what was compared. The program ends when the core and the model differ.
[[nodiscard]] inline std::string header_vs_reference_output(std::span<const std::uint8_t> data) {
    const CubeInput in = inputfmt::cube::parse(data);
    if (in.layout_only) {
        return layout_output(in);
    }
    if (in.transform == 3U && !inputfmt::cube::aat_within_range(in)) {
        return "skipped: an output of the AAT would not fit the downshift\n";
    }
    Report report;
    const ref::Params p = ref_params(in);
    const std::expected<ref::EncodeResult, std::string> model =
        ref::encode_cube(p, ref_image(in), ref_switches(in));
    corecube::Encoded core = corecube::encode_samples(in);
    if (core.status == ccsds122x1::Status::Ok) {
        corecube::write_headers(in, core);
    }
    const bool core_ok = core.status == ccsds122x1::Status::Ok;
    if (model.has_value() != core_ok) {
        report.add(
            std::string("the model ") + (model ? "accepts" : ("refuses (" + model.error() + ")")) +
            " and the core " +
            (core_ok ? "accepts" : "refuses with status " + text(static_cast<int>(core.status))));
        report.finish("fuzz_header_vs_reference");
    }
    if (!core_ok) {
        return "refused by both\n";
    }
    // 1. The bits of every header.
    const bool same_bits = !(in.full32 && in.transform == 3U); // a different width
    if (model->headers.size() != core.headers.size()) {
        report.add("the number of headers: " + text(model->headers.size()) + " in the model, " +
                   text(core.headers.size()) + " in the core");
        report.finish("fuzz_header_vs_reference");
    }
    std::vector<ref::Bits> core_bits;
    for (std::size_t c = 0; c < core.headers.size(); ++c) {
        core_bits.push_back(corecube::bit_string(core.headers[c], core.header_bits[c]));
        if (same_bits && core_bits[c] != model->headers[c]) {
            std::size_t at = 0;
            while (at < core_bits[c].size() && at < model->headers[c].size() &&
                   core_bits[c][at] == model->headers[c][at]) {
                ++at;
            }
            report.add("header of collection " + text(c) + ": the bits differ, the first at " +
                       text(at) + " (the model has " + text(model->headers[c].size()) +
                       " bits, the core " + text(core_bits[c].size()) + ")");
        }
    }
    // 2. The model reads the headers of the core.
    const std::expected<std::vector<ref::ParsedHeader>, std::string> model_reads_core =
        ref::read_headers(p, core_bits);
    if (!model_reads_core) {
        report.add("the model refuses the headers of the core: " + model_reads_core.error());
    }
    // 3. The core reads the headers of the model.
    std::vector<std::vector<std::uint8_t>> model_bytes;
    for (const ref::Bits &bits : model->headers) {
        model_bytes.push_back(corecube::bytes_of(bits));
    }
    const corecube::Decoded decoded =
        corecube::decode(in, model_bytes, core.downshifted, core.detail_index);
    const std::expected<std::vector<ref::ParsedHeader>, std::string> model_reads_model =
        ref::read_headers(p, model->headers);
    if (decoded.status != ccsds122x1::Status::Ok) {
        report.add("the core refuses the headers of the model (status " +
                   text(static_cast<int>(decoded.status)) + " " + decoded.note + ")");
    } else if (!model_reads_model) {
        report.add("the model refuses its own headers: " + model_reads_model.error());
    } else {
        for (std::size_t c = 0; c < decoded.headers.size(); ++c) {
            const std::string where = "collection " + text(c);
            same_fields(in, (*model_reads_model)[c], decoded.headers[c], where, report);
            if (in.transform == 2U) {
                same_pot_side(in, (*model_reads_model)[c], decoded.headers[c], core, where, report);
            } else if (in.transform == 3U) {
                same_aat_side(in, (*model_reads_model)[c], decoded.headers[c], where, report);
            }
        }
        if (in.transform != 3U) {
            const std::expected<ref::Cube, std::string> model_image =
                ref::decode_cube(p, model->headers, model->downshifted);
            if (!model_image) {
                report.add("the model does not decode its own output: " + model_image.error());
            } else if (decoded.fits) {
                same(report, "image decoded through the headers", model_image->v, decoded.image);
                if (in.downshift == 0U) {
                    same(report, "lossless (D = 0) through the headers", in.samples, decoded.image);
                }
            }
        }
    }
    std::string tamper;
    if (in.tamper || in.cut) {
        tamper = ", tampered: " + check_tamper(in, p, *model, core, report);
    }
    report.finish("fuzz_header_vs_reference");
    return "transform " + text(in.transform) + " collections " + text(core.headers.size()) +
           " compared" + tamper + "\n";
}

} // namespace cubecmp
} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_OUTPUT_CUBE_HPP
