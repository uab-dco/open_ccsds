// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the multilevel structure of the POT (core/pot_plan.hpp). Input format:
// format_pot_region.hpp.
//
// Properties, for every NZ from 1 to 65536:
//   - the plan equals the reference structure of reference_pot.hpp (equations 62 to 73 written with
//     a fresh identity for every output sequence): the same operations in the same order, the same
//     primary and secondary inputs, balanced or unbalanced, the same detail outputs R(z) and the
//     same slot for every R(z); the output texts agree (NZ = 5 and 8 by hand);
//   - there are NZ - 1 operations and ceil(log2 NZ) levels, with floor(M_l / 2) operations at level
//     l; each sequence is consumed once (a slot that has become a detail output is never used
//     again) and the output slots are a permutation of the slots;
//   - the rate-allocation weights that the structure implies (2^L for R(0), 2^(l-2) for the detail
//   of
//     a balanced operation of level l, 2^(l-3) for an unbalanced one) equal the function of annex
//     F3 and, for NZ up to 16, the literal table F-2;
//   - exhaustive mode (first byte 0xFF): all of the above for every NZ from 1 to 300 and for
//     511 to 513, 1000, 4095 to 4097 and 65535, 65536.
//
// @req 4.5.5, annex F3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x1b1/core/pot_plan.hpp>
#include <devtool/fuzz.hpp>

#include "format_pot_region.hpp"
#include "output_pot_region.hpp"
#include "test_support.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <set>
#include <span>
#include <vector>

namespace {

using testing122x1::require;

/// All the properties of the plan of one NZ.
///
/// @param[in] bands NZ.
void check_plan(std::uint32_t bands) {
    const testing122x1::PlanMemory memory(bands);
    const ccsds122x1::PotPlan &plan = memory.plan;
    const testing122x1::RefStructure ref =
        testing122x1::reference_structure(static_cast<int>(bands));
    require(plan.operations.size() == bands - 1U && plan.output_slots.size() == bands);
    require(ref.operations.size() == bands - 1U &&
            ref.levels == static_cast<int>(ccsds122x1::pot_level_count(bands)));
    const std::map<int, std::uint32_t> slot = testing122x1::reference_slots(ref);
    std::map<int, std::uint32_t> detail_number;
    for (std::size_t z = 1; z < ref.outputs.size(); ++z) {
        detail_number[ref.outputs[z]] = static_cast<std::uint32_t>(z);
    }
    std::set<std::uint32_t> retired;
    std::vector<std::uint32_t> per_level(static_cast<std::size_t>(ref.levels) + 1U, 0U);
    for (std::size_t k = 0; k < plan.operations.size(); ++k) {
        const ccsds122x1::PotOperation &op = plan.operations[k];
        const testing122x1::RefOperation &want = ref.operations[k];
        require(op.level == static_cast<std::uint32_t>(want.level) &&
                op.index == static_cast<std::uint32_t>(want.index));
        require(op.primary == slot.at(want.primary) && op.secondary == slot.at(want.secondary));
        require(op.unbalanced == want.unbalanced &&
                op.detail_output == detail_number.at(want.detail));
        require(retired.count(op.primary) == 0U && retired.count(op.secondary) == 0U &&
                op.primary != op.secondary);
        retired.insert(op.secondary);
        ++per_level[op.level];
    }
    std::uint32_t inputs = bands;
    for (std::uint32_t level = 1; level <= static_cast<std::uint32_t>(ref.levels); ++level) {
        require(per_level[level] == inputs / 2U);
        inputs = (inputs + 1U) / 2U;
    }
    std::set<std::uint32_t> seen;
    for (std::uint32_t z = 0; z < bands; ++z) {
        require(plan.output_slots[z] == slot.at(ref.outputs[z]) && plan.output_slots[z] < bands);
        seen.insert(plan.output_slots[z]);
    }
    require(seen.size() == bands);
    require(retired.count(plan.output_slots[0]) == 0U && retired.size() == bands - 1U);
    // The weights.
    std::vector<double> weights(bands, 0.0);
    weights[0] = std::pow(2.0, ref.levels);
    for (std::size_t k = 0; k < plan.operations.size(); ++k) {
        const ccsds122x1::PotOperation &op = plan.operations[k];
        weights[op.detail_output] =
            std::pow(2.0, static_cast<int>(op.level) - (op.unbalanced ? 3 : 2));
    }
    require(weights == testing122x1::structure_weights(ref));
    require(weights == testing122x1::reference_potweights(static_cast<int>(bands)));
    if (bands <= 16) {
        require(weights == testing122x1::table_f2(static_cast<int>(bands)));
    }
    // Figure E-3 of G120.3 (two levels and five inputs, three levels in all with the
    // unbalanced one), typed from the figure: the inputs weigh 2^0; the two balanced operations
    // give the details 2^-1 and the principals 2^1; the unbalanced operation of level 2 (primary
    // 2^1, secondary 2^0, read with q = 1) gives the detail 2^-1 and the principal 2^2; the one
    // of level 3 (primary 2^2, secondary 2^1, q = 2) gives the detail 2^0 and the principal 2^3.
    // The output R(0) has the weight 2^3, then R(1) = 2^0, R(2), R(3), R(4) = 2^-1.
    if (bands == 5) {
        require(weights == (std::vector<double>{8.0, 1.0, 0.5, 0.5, 0.5}));
    }
    if (bands == 3) {
        require(weights == (std::vector<double>{4.0, 0.5, 0.5}));
    }
    if (bands == 2) {
        require(weights == (std::vector<double>{2.0, 0.5}));
    }
}

/// Every NZ of the exhaustive mode.
void check_exhaustive() {
    for (std::uint32_t bands = 1; bands <= 300; ++bands) {
        check_plan(bands);
    }
    for (const std::uint32_t bands :
         {511U, 512U, 513U, 1000U, 4095U, 4096U, 4097U, 65535U, 65536U}) {
        check_plan(bands);
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    require(testing122x1::plan_output(input) == testing122x1::plan_reference_output(input));
    const inputfmt::pot::PlanInput in = inputfmt::pot::parse_plan(input);
    if (in.every) {
        check_exhaustive();
    } else {
        check_plan(in.bands);
    }
    return 0;
}
