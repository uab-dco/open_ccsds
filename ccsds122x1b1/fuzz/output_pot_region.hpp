// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The outputs of fuzz_pot_plan and fuzz_pot_region for an input, computed with the core
// (`*_output`) and with the reference of reference_pot.hpp (`*_reference_output`). See
// output_wide.hpp. Test code, not library code.
//
//   fuzz_pot_plan    "bands=NZ levels=L operations=NZ-1"; for NZ up to 24 also one line per
//   operation,
//                    "op l=.. i=.. primary=.. secondary=.. balanced|unbalanced detail=R(z)", with
//                    the slots, and the line "outputs" with the slot of each R(z); "exhaustive" for
//                    the grid mode
//   fuzz_pot_region  per region: "region r", the means, B, C and the flip of each operation (in the
//                    order the operations run), and each output sequence R(z), in full up to 16
//                    samples, else its number of samples, its sum and its first four samples
// Test code: plain loops read more clearly than the algorithms that cppcheck suggests.
// cppcheck-suppress-file useStlAlgorithm
#ifndef CCSDS122X1B1_FUZZ_OUTPUT_POT_REGION_HPP
#define CCSDS122X1B1_FUZZ_OUTPUT_POT_REGION_HPP

#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/pot_plan.hpp>
#include <ccsds122x1b1/core/pot_region.hpp>

#include "format_pot_region.hpp"
#include "output_pairwise.hpp"
#include "reference_pot.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace testing122x1 {

/// The memory of a plan.
struct PlanMemory {
    std::vector<ccsds122x1::PotOperation> operations;
    std::vector<std::uint32_t> slots;
    std::vector<std::uint32_t> scratch;
    ccsds122x1::PotPlan plan;

    /// @param[in] bands NZ.
    explicit PlanMemory(std::uint32_t bands)
        : operations(bands), slots(bands), scratch(ccsds122x1::pot_plan_scratch_size(bands)) {
        plan = ccsds122x1::build_pot_plan(
            bands,
            ccsds122x1::ArrayView<ccsds122x1::PotOperation>(operations.data(), operations.size()),
            ccsds122x1::ArrayView<std::uint32_t>(slots.data(), slots.size()),
            ccsds122x1::ArrayView<std::uint32_t>(scratch.data(), scratch.size()));
    }
};

/// @param[in] bands NZ.
/// @param[in] ops the operations as (level, index, primary, secondary, unbalanced, detail output).
/// @param[in] slots the slot of each R(z).
/// @return the text of fuzz_pot_plan.
[[nodiscard]] inline std::string plan_text(std::uint32_t bands, std::uint32_t levels,
                                           const std::vector<std::vector<std::uint32_t>> &ops,
                                           const std::vector<std::uint32_t> &slots) {
    std::string out = "bands=" + std::to_string(bands) + " levels=" + std::to_string(levels) +
                      " operations=" + std::to_string(bands - 1U) + "\n";
    if (bands > 24U) {
        return out;
    }
    for (const std::vector<std::uint32_t> &op : ops) {
        out += "op l=" + std::to_string(op[0]) + " i=" + std::to_string(op[1]) +
               " primary=" + std::to_string(op[2]) + " secondary=" + std::to_string(op[3]) +
               (op[4] != 0U ? " unbalanced" : " balanced") + " detail=" + std::to_string(op[5]) +
               "\n";
    }
    out += "outputs";
    for (const std::uint32_t slot : slots) {
        out += " " + std::to_string(slot);
    }
    return out + "\n";
}

/// @param[in] data an input of fuzz_pot_plan.
/// @return the output, computed by the core.
[[nodiscard]] inline std::string plan_output(std::span<const std::uint8_t> data) {
    const inputfmt::pot::PlanInput in = inputfmt::pot::parse_plan(data);
    if (in.every) {
        return "exhaustive\n";
    }
    const PlanMemory memory(in.bands);
    std::vector<std::vector<std::uint32_t>> ops;
    for (std::size_t k = 0; k < memory.plan.operations.size(); ++k) {
        const ccsds122x1::PotOperation &op = memory.plan.operations[k];
        ops.push_back({op.level, op.index, op.primary, op.secondary, op.unbalanced ? 1U : 0U,
                       op.detail_output});
    }
    return plan_text(in.bands, ccsds122x1::pot_level_count(in.bands), ops,
                     std::vector<std::uint32_t>(memory.slots.begin(), memory.slots.end()));
}

/// The slot of every identity of a reference structure: inputs are in their own slots, a principal
/// output takes the slot of the primary input and a detail output the slot of the secondary input.
///
/// @param[in] structure the structure.
/// @return the slot of each identity.
[[nodiscard]] inline std::map<int, std::uint32_t> reference_slots(const RefStructure &structure) {
    std::map<int, std::uint32_t> slot;
    for (std::size_t z = 0; z < structure.outputs.size(); ++z) {
        slot[static_cast<int>(z)] = static_cast<std::uint32_t>(z);
    }
    for (const RefOperation &op : structure.operations) {
        slot[op.principal] = slot.at(op.primary);
        slot[op.detail] = slot.at(op.secondary);
    }
    return slot;
}

/// @param[in] data an input of fuzz_pot_plan.
/// @return the output, computed by the reference.
[[nodiscard]] inline std::string plan_reference_output(std::span<const std::uint8_t> data) {
    const inputfmt::pot::PlanInput in = inputfmt::pot::parse_plan(data);
    if (in.every) {
        return "exhaustive\n";
    }
    const RefStructure structure = reference_structure(static_cast<int>(in.bands));
    const std::map<int, std::uint32_t> slot = reference_slots(structure);
    std::map<int, std::uint32_t> detail_number;
    for (std::size_t z = 1; z < structure.outputs.size(); ++z) {
        detail_number[structure.outputs[z]] = static_cast<std::uint32_t>(z);
    }
    std::vector<std::vector<std::uint32_t>> ops;
    for (const RefOperation &op : structure.operations) {
        ops.push_back({static_cast<std::uint32_t>(op.level), static_cast<std::uint32_t>(op.index),
                       slot.at(op.primary), slot.at(op.secondary), op.unbalanced ? 1U : 0U,
                       detail_number.at(op.detail)});
    }
    std::vector<std::uint32_t> outputs;
    for (const int id : structure.outputs) {
        outputs.push_back(slot.at(id));
    }
    return plan_text(in.bands, static_cast<std::uint32_t>(structure.levels), ops, outputs);
}

/// @param[in] values a sequence.
/// @return all of it up to 16 samples, else its size, sum and first four samples.
[[nodiscard]] inline std::string region_sequence_text(const Sequence &values) {
    if (values.size() <= 16) {
        return list_text(values);
    }
    std::int64_t sum = 0;
    for (const std::int64_t value : values) {
        sum += value;
    }
    return "N=" + std::to_string(values.size()) + " sum=" + std::to_string(sum) +
           " head=" + list_text(Sequence(values.begin(), values.begin() + 4));
}

/// @param[in] r the region index.
/// @param[in] means the means.
/// @param[in] b B of each operation, in the order they run.
/// @param[in] c C of each operation.
/// @param[in] flip the flips.
/// @param[in] outputs R(z).
/// @return the text of one region.
[[nodiscard]] inline std::string region_text(unsigned r, const Sequence &means, const Sequence &b,
                                             const Sequence &c, const Sequence &flip,
                                             const std::vector<Sequence> &outputs) {
    std::string out = "region " + std::to_string(r) + "\nmeans " + list_text(means) + "\nb " +
                      list_text(b) + "\nc " + list_text(c) + "\nflip " + list_text(flip) + "\n";
    for (std::size_t z = 0; z < outputs.size(); ++z) {
        out += "R(" + std::to_string(z) + ") " + region_sequence_text(outputs[z]) + "\n";
    }
    return out;
}

/// Runs the core forward and inverse on every region of an input.
///
/// @tparam Sample int32_t or int64_t.
/// @param[in] in the input.
/// @return the text of the regions.
template <typename Sample>
[[nodiscard]] inline std::string core_region_output(const inputfmt::pot::RegionInput &in) {
    using namespace ccsds122x1;
    const PlanMemory memory(in.bands);
    const PotPlan &plan = memory.plan;
    const std::size_t operations = plan.operations.size();
    const std::vector<std::vector<Sequence>> samples = inputfmt::pot::region_samples(in);
    const FlipMode mode = in.stable ? FlipMode::Stable : FlipMode::Bypass;
    std::vector<std::vector<std::int64_t>> means(in.regions, std::vector<std::int64_t>(in.bands));
    std::vector<std::vector<std::int32_t>> b(in.regions, std::vector<std::int32_t>(operations));
    std::vector<std::vector<std::int32_t>> c(in.regions, std::vector<std::int32_t>(operations));
    std::vector<std::vector<std::uint8_t>> flip(in.regions, std::vector<std::uint8_t>(operations));
    const auto info_of = [&](unsigned r) {
        return PotSideInfo{.means = ArrayView<std::int64_t>(means[r].data(), means[r].size()),
                           .b = ArrayView<std::int32_t>(b[r].data(), b[r].size()),
                           .c = ArrayView<std::int32_t>(c[r].data(), c[r].size()),
                           .flip = ArrayView<std::uint8_t>(flip[r].data(), flip[r].size())};
    };
    std::string text;
    for (unsigned r = 0; r < in.regions; ++r) {
        std::vector<Sample> data;
        for (const Sequence &sequence : samples[r]) {
            data.insert(data.end(), sequence.begin(), sequence.end());
        }
        const std::vector<Sample> original = data;
        const PotSideInfo info = info_of(r);
        const PotSideInfo previous = r > 0 ? info_of(r - 1U) : info;
        require(pot_region_forward(plan, ArrayView<Sample>(data.data(), data.size()), in.length,
                                   in.omega, mode, r > 0 ? &previous : nullptr,
                                   info) == Status::Ok);
        std::vector<Sequence> outputs;
        for (std::uint32_t z = 0; z < in.bands; ++z) {
            const std::size_t at = static_cast<std::size_t>(plan.output_slots[z]) * in.length;
            outputs.emplace_back(data.begin() + static_cast<std::ptrdiff_t>(at),
                                 data.begin() + static_cast<std::ptrdiff_t>(at + in.length));
        }
        text += region_text(r, means[r], Sequence(b[r].begin(), b[r].end()),
                            Sequence(c[r].begin(), c[r].end()),
                            Sequence(flip[r].begin(), flip[r].end()), outputs);
        // The flips that a decoder derives from B and C are the ones the encoder used.
        std::vector<std::uint8_t> derived(operations);
        const PotSideInfo again{.means = info.means,
                                .b = info.b,
                                .c = info.c,
                                .flip = ArrayView<std::uint8_t>(derived.data(), derived.size())};
        pot_derive_flips(plan, mode, r > 0 ? &previous : nullptr, again);
        require(derived == flip[r]);
        require(pot_region_inverse(plan, ArrayView<Sample>(data.data(), data.size()), in.length,
                                   in.omega, info) == Status::Ok);
        require(data == original);
    }
    return text;
}

/// @param[in] data an input of fuzz_pot_region.
/// @return the output, computed by the core.
[[nodiscard]] inline std::string region_output(std::span<const std::uint8_t> data) {
    const inputfmt::pot::RegionInput in = inputfmt::pot::parse_region(data);
    return in.wide ? core_region_output<std::int64_t>(in) : core_region_output<std::int32_t>(in);
}

/// @param[in] data an input of fuzz_pot_region.
/// @return the output, computed by the reference (forward, inverse and the order of the
/// operations).
[[nodiscard]] inline std::string region_reference_output(std::span<const std::uint8_t> data) {
    const inputfmt::pot::RegionInput in = inputfmt::pot::parse_region(data);
    const RefStructure structure = reference_structure(static_cast<int>(in.bands));
    const std::vector<std::vector<Sequence>> samples = inputfmt::pot::region_samples(in);
    std::string text;
    RefRegionInfo previous;
    for (unsigned r = 0; r < in.regions; ++r) {
        RefRegionInfo info;
        const std::vector<Sequence> outputs = reference_region_forward(
            structure, samples[r], in.omega, in.stable, r > 0 ? &previous : nullptr, info);
        Sequence b;
        Sequence c;
        Sequence flip;
        for (const RefOperation &op : structure.operations) {
            const RefOperationInfo &data_of = info.operations.at({op.level, op.index});
            b.push_back(data_of.b);
            c.push_back(data_of.c);
            flip.push_back(data_of.flip ? 1 : 0);
        }
        text += region_text(r, info.means, b, c, flip, outputs);
        require(reference_region_inverse(structure, outputs, in.omega, info) == samples[r]);
        previous = info;
    }
    return text;
}

} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_OUTPUT_POT_REGION_HPP
