// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The outputs of fuzz_side_pot and fuzz_side_aat for an input, computed with the core
// (`*_output`) and with the reference (`*_reference_output`). See output_wide.hpp. Test code.
//
//   fuzz_side_pot  the regions of the input are transformed (core or reference) and cut into
//                  collections; for each: "collection c regions K bits N" and "bytes <hex>" of its
//                  side information, as written by the core or as the reference builds it from
//                  tables 5-3 to 5-5. The core output also reads each collection back and requires
//                  the same values, and derives the flips of the collection from B, C and the flips
//                  of the last region and requires the flips of the encoder.
//   fuzz_side_aat  the same for the side information of the AAT.
#ifndef CCSDS122X1B1_FUZZ_OUTPUT_SIDE_HPP
#define CCSDS122X1B1_FUZZ_OUTPUT_SIDE_HPP

#include <ccsds122x1b1/core/aat.hpp>
#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/pot_flips.hpp>
#include <ccsds122x1b1/core/side_info_aat.hpp>
#include <ccsds122x1b1/core/side_info_pot.hpp>

#include "format_header.hpp"
#include "format_pot_region.hpp"
#include "output_pot_region.hpp"
#include "reference_header.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace testing122x1 {

/// The side information of one region as the encoder holds it, by operation.
struct EncodedRegion {
    std::vector<std::int64_t> means;
    std::vector<std::int32_t> b;
    std::vector<std::int32_t> c;
    std::vector<std::uint8_t> flip;
};

/// The collections of an input of fuzz_side_pot.
struct PotRun {
    PlanMemory plan;
    std::vector<EncodedRegion> regions;
    std::vector<std::uint32_t> detail_index;
    unsigned region_height = 1;

    /// @param[in] in the input.
    explicit PotRun(const inputfmt::pot::RegionInput &in)
        : plan(in.bands), detail_index(in.bands), region_height(1U << (in.seed % 6U)) {
        using namespace ccsds122x1;
        build_detail_index(plan.plan,
                           ArrayView<std::uint32_t>(detail_index.data(), detail_index.size()));
        const std::vector<std::vector<Sequence>> samples = inputfmt::pot::region_samples(in);
        const std::size_t operations = plan.plan.operations.size();
        const FlipMode mode = in.stable ? FlipMode::Stable : FlipMode::Bypass;
        for (unsigned r = 0; r < in.regions; ++r) {
            std::vector<std::int64_t> data;
            for (const Sequence &sequence : samples[r]) {
                data.insert(data.end(), sequence.begin(), sequence.end());
            }
            EncodedRegion region;
            region.means.resize(in.bands);
            region.b.resize(operations);
            region.c.resize(operations);
            region.flip.resize(operations);
            const PotSideInfo info{
                .means = ArrayView<std::int64_t>(region.means.data(), region.means.size()),
                .b = ArrayView<std::int32_t>(region.b.data(), region.b.size()),
                .c = ArrayView<std::int32_t>(region.c.data(), region.c.size()),
                .flip = ArrayView<std::uint8_t>(region.flip.data(), region.flip.size())};
            PotSideInfo previous = info;
            if (r > 0) {
                EncodedRegion &before = regions[r - 1U];
                previous = PotSideInfo{
                    .means = ArrayView<std::int64_t>(before.means.data(), before.means.size()),
                    .b = ArrayView<std::int32_t>(before.b.data(), before.b.size()),
                    .c = ArrayView<std::int32_t>(before.c.data(), before.c.size()),
                    .flip = ArrayView<std::uint8_t>(before.flip.data(), before.flip.size())};
            }
            require(pot_region_forward(plan.plan, ArrayView<std::int64_t>(data.data(), data.size()),
                                       in.length, in.omega, mode, r > 0 ? &previous : nullptr,
                                       info) == Status::Ok);
            regions.push_back(region);
        }
    }
};

/// The number of collections and the regions of collection c.
///
/// @param[in] in the input.
/// @param[in] c the collection.
/// @return the first region and the number of regions.
[[nodiscard]] inline std::pair<unsigned, unsigned>
collection_regions(const inputfmt::pot::RegionInput &in, unsigned c) {
    const unsigned first = c * in.per_collection;
    return {first, std::min(in.per_collection, in.regions - first)};
}

/// @param[in] in the input.
/// @return the number of collections.
[[nodiscard]] inline unsigned collection_total(const inputfmt::pot::RegionInput &in) {
    return (in.regions + in.per_collection - 1U) / in.per_collection;
}

/// The arrays of one collection, flat, as the writer takes them.
struct FlatPot {
    std::vector<std::int64_t> means;
    std::vector<std::int32_t> b;
    std::vector<std::int32_t> c;
    std::vector<std::uint8_t> last_flips;
};

/// @param[in] run the encoded regions.
/// @param[in] first the first region of the collection.
/// @param[in] count its regions.
/// @return the arrays.
[[nodiscard]] inline FlatPot flatten(const PotRun &run, unsigned first, unsigned count) {
    FlatPot out;
    for (unsigned r = first; r < first + count; ++r) {
        out.means.insert(out.means.end(), run.regions[r].means.begin(), run.regions[r].means.end());
        out.b.insert(out.b.end(), run.regions[r].b.begin(), run.regions[r].b.end());
        out.c.insert(out.c.end(), run.regions[r].c.begin(), run.regions[r].c.end());
    }
    out.last_flips = run.regions[first + count - 1U].flip;
    return out;
}

/// @param[in] flat the arrays.
/// @return the views of the writer.
[[nodiscard]] inline ccsds122x1::PotCollectionInfo pot_info_of(FlatPot &flat) {
    using namespace ccsds122x1;
    return PotCollectionInfo{
        .means = ArrayView<std::int64_t>(flat.means.data(), flat.means.size()),
        .b = ArrayView<std::int32_t>(flat.b.data(), flat.b.size()),
        .c = ArrayView<std::int32_t>(flat.c.data(), flat.c.size()),
        .last_flips = ArrayView<std::uint8_t>(flat.last_flips.data(), flat.last_flips.size())};
}

/// @param[in] in the input.
/// @return the context of the reader and the writer.
[[nodiscard]] inline ccsds122x1::PotSideContext pot_context(const inputfmt::pot::RegionInput &in) {
    return ccsds122x1::PotSideContext{
        .bands = in.bands, .mean_bits = in.depth, .is_signed = !in.is_unsigned};
}

/// @param[in] bytes the bytes of one piece of side information.
/// @param[in] bits its length.
/// @return "bits N" and the hex lines.
[[nodiscard]] inline std::string side_text(unsigned c, unsigned regions, std::uint64_t bits,
                                           const std::vector<std::uint8_t> &bytes) {
    return "collection " + std::to_string(c) + " regions " + std::to_string(regions) + " bits " +
           std::to_string(bits) + "\nbytes " + hex_text(bytes) + "\n";
}

/// @param[in] mean a mean.
/// @param[in] in the input.
/// @return whether the mean fits n + U bits as the side information needs. Samples that are given
///         (literal inputs) may be out of the range of the depth, and then the means may not fit.
[[nodiscard]] inline bool mean_fits(std::int64_t mean, const inputfmt::pot::RegionInput &in) {
    return in.is_unsigned ? mean >= 0 && mean < pow2_i64(in.depth)
                          : mean >= -pow2_i64(in.depth - 1U) && mean < pow2_i64(in.depth - 1U);
}

/// @tparam Region a type with a member `means`, a sequence of nominal means.
/// @param[in] regions the regions of an image.
/// @param[in] in the input (the sample type, hence the range of a mean).
/// @return whether every mean of every region fits n + U bits.
template <typename Region>
[[nodiscard]] inline bool all_means_fit(const std::vector<Region> &regions,
                                        const inputfmt::pot::RegionInput &in) {
    return std::all_of(regions.begin(), regions.end(), [&in](const Region &region) {
        return std::all_of(region.means.begin(), region.means.end(),
                           [&in](std::int64_t mean) { return mean_fits(mean, in); });
    });
}

/// @param[in] data an input of fuzz_side_pot.
/// @return the output, computed by the core (which also reads back and derives the flips).
[[nodiscard]] inline std::string side_pot_output(std::span<const std::uint8_t> data) {
    using namespace ccsds122x1;
    const inputfmt::pot::RegionInput in = inputfmt::pot::parse_region(data);
    const PotRun run(in);
    if (!all_means_fit(run.regions, in)) {
        return "means do not fit\n";
    }
    const PotSideContext context = pot_context(in);
    const std::size_t operations = in.bands - 1U;
    std::string text;
    const ArrayView<const std::uint32_t> detail(run.detail_index.data(), run.detail_index.size());
    for (unsigned c = 0; c < collection_total(in); ++c) {
        const auto [first, count] = collection_regions(in, c);
        FlatPot flat = flatten(run, first, count);
        const PotSideFields fields{.region_height = run.region_height,
                                   .omega = in.omega,
                                   .flip_mode = in.stable ? FlipMode::Stable : FlipMode::Bypass,
                                   .regions = count};
        std::vector<std::uint8_t> bytes(pot_side_info_bits(context, fields) / 8U + 8U, 0xCC);
        BitWriter writer(ArrayView<std::uint8_t>(bytes.data(), bytes.size()));
        require(write_pot_side_info(writer, context, fields, detail, pot_info_of(flat)) ==
                Status::Ok);
        require(!writer.overflowed() && writer.bit_count() == pot_side_info_bits(context, fields));
        bytes.resize((writer.bit_count() + 7U) / 8U);
        text += side_text(c, count, writer.bit_count(), bytes);
        // read back
        FlatPot back;
        back.means.resize(flat.means.size());
        back.b.resize(flat.b.size());
        back.c.resize(flat.c.size());
        back.last_flips.resize(flat.last_flips.size());
        PotSideFields read_fields;
        BitReader reader(ArrayView<const std::uint8_t>(bytes.data(), bytes.size()));
        require(read_pot_side_info(reader, context, detail, read_fields, pot_info_of(back)) ==
                Status::Ok);
        require(read_fields.regions == count && read_fields.region_height == run.region_height &&
                read_fields.omega == in.omega && read_fields.flip_mode == fields.flip_mode);
        require(back.means == flat.means && back.b == flat.b && back.c == flat.c);
        require(!in.stable || back.last_flips == flat.last_flips);
        // the flips of the collection, from B, C and the last flips
        std::vector<std::uint8_t> derived(static_cast<std::size_t>(count) * operations);
        PotSideInfo previous_last;
        std::vector<std::int32_t> pb;
        std::vector<std::int32_t> pc;
        std::vector<std::uint8_t> pf;
        FlipContinuity continuity = FlipContinuity::First;
        if (c > 0) {
            const EncodedRegion &before = run.regions[first - 1U];
            pb = before.b;
            pc = before.c;
            pf = before.flip;
            previous_last = PotSideInfo{.means = ArrayView<std::int64_t>(),
                                        .b = ArrayView<std::int32_t>(pb.data(), pb.size()),
                                        .c = ArrayView<std::int32_t>(pc.data(), pc.size()),
                                        .flip = ArrayView<std::uint8_t>(pf.data(), pf.size())};
            continuity = FlipContinuity::Continues;
        }
        require(derive_collection_flips(
                    run.plan.plan, fields.flip_mode, count,
                    ArrayView<const std::int32_t>(back.b.data(), back.b.size()),
                    ArrayView<const std::int32_t>(back.c.data(), back.c.size()),
                    ArrayView<const std::uint8_t>(back.last_flips.data(), back.last_flips.size()),
                    continuity, c > 0 ? &previous_last : nullptr,
                    ArrayView<std::uint8_t>(derived.data(), derived.size())) == Status::Ok);
        for (unsigned r = 0; r < count; ++r) {
            const std::vector<std::uint8_t> &want = run.regions[first + r].flip;
            require(std::equal(want.begin(), want.end(),
                               derived.begin() + static_cast<std::ptrdiff_t>(r * operations)));
        }
    }
    return text;
}

/// @param[in] data an input of fuzz_side_pot.
/// @return the output, computed by the reference.
[[nodiscard]] inline std::string side_pot_reference_output(std::span<const std::uint8_t> data) {
    const inputfmt::pot::RegionInput in = inputfmt::pot::parse_region(data);
    const RefStructure structure = reference_structure(static_cast<int>(in.bands));
    const std::vector<std::vector<Sequence>> samples = inputfmt::pot::region_samples(in);
    std::vector<RefRegionInfo> infos;
    for (unsigned r = 0; r < in.regions; ++r) {
        RefRegionInfo info;
        static_cast<void>(reference_region_forward(structure, samples[r], in.omega, in.stable,
                                                   r > 0 ? &infos[r - 1U] : nullptr, info));
        infos.push_back(info);
    }
    if (!all_means_fit(infos, in)) {
        return "means do not fit\n";
    }
    // the operation that has R(z) as detail output
    std::map<int, const RefOperation *> by_detail;
    for (const RefOperation &op : structure.operations) {
        by_detail[op.detail] = &op;
    }
    std::string text;
    for (unsigned c = 0; c < collection_total(in); ++c) {
        const auto [first, count] = collection_regions(in, c);
        std::vector<std::vector<std::int64_t>> means;
        std::vector<std::vector<std::pair<int, int>>> pairs;
        for (unsigned r = first; r < first + count; ++r) {
            means.push_back(infos[r].means);
            std::vector<std::pair<int, int>> row;
            for (std::size_t z = 1; z < structure.outputs.size(); ++z) {
                const RefOperation &op = *by_detail.at(structure.outputs[z]);
                const RefOperationInfo &data_of = infos[r].operations.at({op.level, op.index});
                row.emplace_back(data_of.b, data_of.c);
            }
            pairs.push_back(row);
        }
        std::vector<int> last_flips;
        for (std::size_t z = 1; z < structure.outputs.size(); ++z) {
            const RefOperation &op = *by_detail.at(structure.outputs[z]);
            last_flips.push_back(
                infos[first + count - 1U].operations.at({op.level, op.index}).flip ? 1 : 0);
        }
        BitList list;
        reference_pot_side(list, count, 1U << (in.seed % 6U), in.omega, in.stable, in.depth,
                           !in.is_unsigned, means, pairs, last_flips);
        text += side_text(c, count, list.bits.size(), list.bytes());
    }
    return text;
}

// ---------------------------------------------------------------------------------------------

/// @param[in] in the input.
/// @param[in] c the collection.
/// @return the fields of its first piece.
[[nodiscard]] inline ccsds122x1::AatSideFields aat_fields(const inputfmt::header::AatSideInput &in,
                                                          std::size_t c) {
    return ccsds122x1::AatSideFields{.region_height = in.region_height,
                                     .psi = in.psi,
                                     .repeat = in.repeat,
                                     .regions = in.collections[c].regions};
}

/// @param[in] data an input of fuzz_side_aat.
/// @return the output, computed by the core (which also reads back).
[[nodiscard]] inline std::string side_aat_output(std::span<const std::uint8_t> data) {
    using namespace ccsds122x1;
    const inputfmt::header::AatSideInput in = inputfmt::header::parse_aat_side(data);
    const AatSideContext context{.bands = static_cast<std::uint32_t>(in.bands),
                                 .outputs = static_cast<std::uint32_t>(in.outputs)};
    std::string text;
    for (std::size_t c = 0; c < in.collections.size(); ++c) {
        const AatSideFields fields = aat_fields(in, c);
        std::vector<std::int32_t> vectors = in.collections[c].vectors;
        std::vector<std::int32_t> matrices = in.collections[c].matrices;
        const AatCollectionInfo info{
            .vectors = ArrayView<std::int32_t>(vectors.data(), vectors.size()),
            .matrices = ArrayView<std::int32_t>(matrices.data(), matrices.size())};
        std::vector<std::uint8_t> bytes(aat_side_info_bits(context, fields, info) / 8U + 8U, 0xCC);
        BitWriter writer(ArrayView<std::uint8_t>(bytes.data(), bytes.size()));
        require(write_aat_side_info(writer, context, fields, info) == Status::Ok);
        require(!writer.overflowed() &&
                writer.bit_count() == aat_side_info_bits(context, fields, info));
        bytes.resize((writer.bit_count() + 7U) / 8U);
        text += side_text(static_cast<unsigned>(c), fields.regions, writer.bit_count(), bytes);
        std::vector<std::int32_t> back_vectors(vectors.size());
        std::vector<std::int32_t> back_matrices(matrices.size());
        const AatCollectionInfo back{
            .vectors = ArrayView<std::int32_t>(back_vectors.data(), back_vectors.size()),
            .matrices = ArrayView<std::int32_t>(back_matrices.data(), back_matrices.size())};
        AatSideFields read_fields;
        BitReader reader(ArrayView<const std::uint8_t>(bytes.data(), bytes.size()));
        require(read_aat_side_info(reader, context, read_fields, back) == Status::Ok);
        require(read_fields.regions == fields.regions &&
                read_fields.region_height == fields.region_height &&
                read_fields.psi == fields.psi && read_fields.repeat == fields.repeat);
        require(back_vectors == vectors && back_matrices == matrices);
    }
    return text;
}

/// @param[in] data an input of fuzz_side_aat.
/// @return the output, computed by the reference.
[[nodiscard]] inline std::string side_aat_reference_output(std::span<const std::uint8_t> data) {
    const inputfmt::header::AatSideInput in = inputfmt::header::parse_aat_side(data);
    std::string text;
    for (std::size_t c = 0; c < in.collections.size(); ++c) {
        BitList list;
        reference_aat_side(list, in.collections[c].regions, in.region_height, in.psi, in.bands,
                           in.repeat, in.collections[c].vectors, in.collections[c].matrices,
                           in.outputs * in.bands);
        text += side_text(static_cast<unsigned>(c), in.collections[c].regions, list.bits.size(),
                          list.bytes());
    }
    return text;
}

} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_OUTPUT_SIDE_HPP
