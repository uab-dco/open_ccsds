// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the POT side information of a collection header (core/side_info_pot.hpp,
// core/pot_flips.hpp). Input format: format_pot_region.hpp (regions of NZ bands transformed by the
// POT, in both flip modes, cut into collections of 1 to 4 regions).
//
// Properties:
//   - the side information that the core writes for each collection (tables 5-3, 5-4 and 5-5: K, F,
//     Omega, the flip mode, then for every region the NZ means in n + U bits and the NZ - 1 pairs
//     E = 2 C + (1 - B) / 2 in Omega bits in the order R(1), R(2), ..., then in stable mode the
//     flips of the last region in the same order) equals the bits that the reference builds from
//     the reference transform and the reference structure, which orders the pairs by the output
//     sequence, not by the operation;
//   - the reader returns the same fields, means, B and C, and the last flips;
//   - derive_collection_flips gives, from B and C of the
//   collection
//     and the flips of its last region, the flips that the encoder used for every region, with the
//     first collection starting from a first region whose flip is false and every other collection
//     continuing the previous one; a flip of the last region that is wrong is refused (the
//     collection does not agree with its predecessor, or its first region would not be false);
//   - the reader refuses: a reserved bit that is set, a Region Height of 6 or 7, K = 0, and reports
//     truncated data for every shorter length and too small a memory; the writer refuses K of 0 or
//     above 65535, F that is not a power of two up to 32, Omega out of range, a mean that does not
//     fit n + U bits, B that is not -1 or 1 and C out of range; reader and writer refuse a width
//     n + U of 0 or 32 (no header gives it) without touching a bit.
//
// @req 5.4.4.3, 4.5.7.5
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "format_pot_region.hpp"
#include "output_side.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace {

using namespace ccsds122x1;
using testing122x1::require;

/// The refusals of the reader and the writer on the first collection of an input.
///
/// @param[in] in the input.
// NOLINTNEXTLINE(readability-function-size): a list of refusals, one per line
void check_refusals(const inputfmt::pot::RegionInput &in) {
    const testing122x1::PotRun run(in);
    if (!testing122x1::all_means_fit(run.regions, in)) {
        return; // given samples out of the range of the depth: the means cannot be written
    }
    const PotSideContext context = testing122x1::pot_context(in);
    const ArrayView<const std::uint32_t> detail(run.detail_index.data(), run.detail_index.size());
    const auto [first, count] = testing122x1::collection_regions(in, 0);
    testing122x1::FlatPot flat = testing122x1::flatten(run, first, count);
    const PotSideFields fields{.region_height = run.region_height,
                               .omega = in.omega,
                               .flip_mode = in.stable ? FlipMode::Stable : FlipMode::Bypass,
                               .regions = count};
    std::vector<std::uint8_t> bytes(pot_side_info_bits(context, fields) / 8U + 8U);
    BitWriter writer(ArrayView<std::uint8_t>(bytes.data(), bytes.size()));
    require(write_pot_side_info(writer, context, fields, detail, testing122x1::pot_info_of(flat)) ==
            Status::Ok);
    const std::uint64_t bits = writer.bit_count();
    const std::size_t length = (bits + 7U) / 8U;
    testing122x1::FlatPot back = flat;
    const auto read = [&](const std::vector<std::uint8_t> &data, testing122x1::FlatPot &into) {
        PotSideFields out;
        BitReader reader(ArrayView<const std::uint8_t>(data.data(), data.size()));
        return read_pot_side_info(reader, context, detail, out, testing122x1::pot_info_of(into));
    };
    // every shorter length
    for (std::size_t cut = 0; cut < length; ++cut) {
        const std::vector<std::uint8_t> shorter(bytes.begin(),
                                                bytes.begin() + static_cast<std::ptrdiff_t>(cut));
        require(read(shorter, back) == Status::TruncatedData);
    }
    // a bit of the last byte beyond the length is not part of the data: exactly `length` bytes read
    const std::vector<std::uint8_t> exact(bytes.begin(),
                                          bytes.begin() + static_cast<std::ptrdiff_t>(length));
    require(read(exact, back) == Status::Ok);
    // reserved bit (bit 23), Region Height 6 and 7 (bits 16 to 18), K = 0 (bits 0 to 15)
    std::vector<std::uint8_t> changed = exact;
    changed[2] ^= 0x01U;
    require(read(changed, back) == Status::InvalidCodedData);
    for (const unsigned code : {6U, 7U}) {
        changed = exact;
        changed[2] = static_cast<std::uint8_t>((changed[2] & 0x1FU) | (code << 5U));
        require(read(changed, back) == Status::InvalidCodedData);
    }
    changed = exact;
    changed[0] = 0;
    changed[1] = 0;
    require(read(changed, back) == Status::InvalidCodedData);
    // memory: a collection of one region fewer
    if (count > 1U) {
        testing122x1::FlatPot small = flat;
        small.means.resize(small.means.size() - in.bands);
        require(read(exact, small) == Status::InsufficientMemory);
    }
    // memory for the pairs and the flips
    if (in.bands > 1U) {
        testing122x1::FlatPot small = flat;
        small.b.pop_back();
        require(read(exact, small) == Status::InsufficientMemory);
        small = flat;
        small.c.pop_back();
        require(read(exact, small) == Status::InsufficientMemory);
        small = flat;
        small.last_flips.pop_back();
        require(read(exact, small) == Status::InsufficientMemory);
    }
    // a wrong flip of the last region is refused: the flips of the collection move with it
    if (in.stable && in.bands > 1U) {
        std::vector<std::uint8_t> derived(static_cast<std::size_t>(count) * (in.bands - 1U));
        std::vector<std::uint8_t> wrong = flat.last_flips;
        wrong[0] ^= 1U;
        require(derive_collection_flips(run.plan.plan, FlipMode::Stable, count,
                                        ArrayView<const std::int32_t>(flat.b.data(), flat.b.size()),
                                        ArrayView<const std::int32_t>(flat.c.data(), flat.c.size()),
                                        ArrayView<const std::uint8_t>(wrong.data(), wrong.size()),
                                        FlipContinuity::First, nullptr,
                                        ArrayView<std::uint8_t>(derived.data(), derived.size())) ==
                    Status::InvalidCodedData ||
                derived[0] == 0U);
        require(derive_collection_flips(run.plan.plan, FlipMode::Stable, count,
                                        ArrayView<const std::int32_t>(flat.b.data(), flat.b.size()),
                                        ArrayView<const std::int32_t>(flat.c.data(), flat.c.size()),
                                        ArrayView<const std::uint8_t>(wrong.data(), wrong.size()),
                                        FlipContinuity::Unknown, nullptr,
                                        ArrayView<std::uint8_t>(derived.data(), derived.size())) ==
                Status::Ok);
        // the flips of a collection that continues a previous one: of the two possible flips of
        // the previous region, one agrees with equation 81 and the other is refused
        const std::size_t operations = in.bands - 1U;
        std::vector<std::int32_t> previous_b(
            flat.b.begin(), flat.b.begin() + static_cast<std::ptrdiff_t>(operations));
        std::vector<std::int32_t> previous_c(
            flat.c.begin(), flat.c.begin() + static_cast<std::ptrdiff_t>(operations));
        unsigned accepted = 0;
        for (const std::uint8_t previous_flip : {std::uint8_t{0}, std::uint8_t{1}}) {
            std::vector<std::uint8_t> previous_flips(operations, previous_flip);
            const PotSideInfo previous{
                .means = ArrayView<std::int64_t>(),
                .b = ArrayView<std::int32_t>(previous_b.data(), previous_b.size()),
                .c = ArrayView<std::int32_t>(previous_c.data(), previous_c.size()),
                .flip = ArrayView<std::uint8_t>(previous_flips.data(), previous_flips.size())};
            const Status status = derive_collection_flips(
                run.plan.plan, FlipMode::Stable, count,
                ArrayView<const std::int32_t>(flat.b.data(), flat.b.size()),
                ArrayView<const std::int32_t>(flat.c.data(), flat.c.size()),
                ArrayView<const std::uint8_t>(flat.last_flips.data(), flat.last_flips.size()),
                FlipContinuity::Continues, &previous,
                ArrayView<std::uint8_t>(derived.data(), derived.size()));
            accepted += status == Status::Ok ? 1U : 0U;
        }
        require(accepted <= 1U);
    }
    // the writer
    PotCollectionInfo info = testing122x1::pot_info_of(flat);
    const auto refuse = [&](const PotSideFields &f) {
        BitWriter w(ArrayView<std::uint8_t>(bytes.data(), bytes.size()));
        return write_pot_side_info(w, context, f, detail, info) == Status::InvalidParameter &&
               w.bit_count() == 0;
    };
    // a width n + U that no header gives, 0 or 32: reader and writer refuse it and touch no bit
    for (const unsigned bad_bits : {0U, 32U}) {
        PotSideContext bad_context = context;
        bad_context.mean_bits = bad_bits;
        BitWriter w(ArrayView<std::uint8_t>(bytes.data(), bytes.size()));
        require(write_pot_side_info(w, bad_context, fields, detail, info) ==
                    Status::InvalidParameter &&
                w.bit_count() == 0);
        PotSideFields out;
        BitReader reader(ArrayView<const std::uint8_t>(bytes.data(), bytes.size()));
        require(read_pot_side_info(reader, bad_context, detail, out, info) ==
                    Status::InvalidParameter &&
                reader.bit_count() == 0);
    }
    // NZ = 0 would make NZ - 1 wrap: reader and writer refuse it and touch no bit
    {
        PotSideContext no_bands = context;
        no_bands.bands = 0;
        BitWriter w(ArrayView<std::uint8_t>(bytes.data(), bytes.size()));
        require(write_pot_side_info(w, no_bands, fields, detail, info) ==
                    Status::InvalidParameter &&
                w.bit_count() == 0);
        PotSideFields out;
        BitReader reader(ArrayView<const std::uint8_t>(bytes.data(), bytes.size()));
        require(read_pot_side_info(reader, no_bands, detail, out, info) ==
                    Status::InvalidParameter &&
                reader.bit_count() == 0);
    }
    PotSideFields bad = fields;
    bad.regions = 0;
    require(refuse(bad));
    bad = fields;
    bad.regions = 65536;
    require(refuse(bad));
    for (const unsigned height : {0U, 3U, 64U}) {
        bad = fields;
        bad.region_height = height;
        require(refuse(bad));
    }
    for (const unsigned omega : {8U, 17U}) {
        bad = fields;
        bad.omega = omega;
        require(refuse(bad));
    }
    if (in.bands > 1U) {
        const std::int32_t b = flat.b[0];
        const std::int32_t c = flat.c[0];
        flat.b[0] = 0;
        require(refuse(fields));
        flat.b[0] = b;
        flat.c[0] = max_training_c(in.omega) + 1;
        require(refuse(fields));
        flat.c[0] = c;
    }
    const std::int64_t mean = flat.means[0];
    flat.means[0] = in.is_unsigned ? -1 : testing122x1::pow2_i64(in.depth - 1U);
    require(refuse(fields));
    flat.means[0] = in.is_unsigned ? testing122x1::pow2_i64(in.depth)
                                   : -testing122x1::pow2_i64(in.depth - 1U) - 1;
    require(refuse(fields));
    flat.means[0] = mean;
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    require(testing122x1::side_pot_output(input) == testing122x1::side_pot_reference_output(input));
    check_refusals(inputfmt::pot::parse_region(input));
    return 0;
}
