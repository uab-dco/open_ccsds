// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_POT_PLAN_HPP
#define CCSDS122X1B1_CORE_POT_PLAN_HPP

// Hardware-ready core (C++17). The multilevel structure of the POT (4.5.5) for NZ input sequences,
// as a table: the NZ - 1 pairwise operations in the order in which they run, which sequence is the
// primary and which the secondary input of each, whether it is balanced or unbalanced, and which
// output sequence R(z) holds the detail of each (equations 59 to 73).
//
// The sequences live in NZ slots. Slot z holds the input S(z) at first. A pairwise operation
// replaces the sequence in its primary slot by its principal output and the one in its secondary
// slot by its detail output, so no sequence is ever copied. When all the operations have run, the
// output sequence R(z) is in the slot `output_slots[z]`.

#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/contracts.hpp>
#include <ccsds122x1b1/core/limits.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>

namespace ccsds122x1 {

/// One pairwise operation of the multilevel structure.
struct PotOperation {
    std::uint32_t level = 0;     ///< l, 1 to the number of levels
    std::uint32_t index = 0;     ///< i, 0 to p_l - 1
    std::uint32_t primary = 0;   ///< the slot of the primary input, which gets the principal output
    std::uint32_t secondary = 0; ///< the slot of the secondary input, which gets the detail output
    std::uint32_t detail_output = 0; ///< z, the detail output is R(z), 1 to NZ - 1
    bool unbalanced = false;         ///< whether the operation takes the unpaired sequence
};

/// The multilevel structure for NZ sequences. It refers to memory that the caller provided to
/// build_pot_plan() and must outlive it.
struct PotPlan {
    std::uint32_t bands = 0;                     ///< NZ
    ArrayView<const PotOperation> operations;    ///< NZ - 1 operations, in the order they run
    ArrayView<const std::uint32_t> output_slots; ///< NZ values: the slot of R(z)
};

/// @req 4.5.5.2.3 The number of levels.
/// @param[in] bands NZ, 1 to 2^16.
/// @return ceil(log2 NZ) for NZ > 1, and 0 for NZ = 1.
[[nodiscard]] constexpr std::uint32_t pot_level_count(std::uint32_t bands) noexcept {
    std::uint32_t levels = 0;
    for (std::uint32_t inputs = bands; inputs > 1U; inputs = (inputs + 1U) / 2U) {
        ++levels;
    }
    return levels;
}

/// @param[in] bands NZ.
/// @return the number of `uint32_t` of scratch memory that build_pot_plan() needs.
[[nodiscard]] constexpr std::size_t pot_plan_scratch_size(std::uint32_t bands) noexcept {
    return 2U * static_cast<std::size_t>(bands);
}

namespace internal {

// NOLINTBEGIN(bugprone-easily-swappable-parameters): the sizes of the arguments of build_pot_plan()
/// Asserts the arguments of build_pot_plan().
///
/// @param[in] bands NZ; must be 1 to 2^16.
/// @param[in] operations_size the number of operations that fit; must be at least NZ - 1.
/// @param[in] slots_size the number of output slots that fit; must be at least NZ.
/// @param[in] scratch_size the scratch size; must be at least pot_plan_scratch_size().
constexpr void assert_plan_memory([[maybe_unused]] std::uint32_t bands,
                                  [[maybe_unused]] std::size_t operations_size,
                                  [[maybe_unused]] std::size_t slots_size,
                                  [[maybe_unused]] std::size_t scratch_size) noexcept {
    assert(bands >= 1U && bands <= kMaxBands);
    assert(operations_size >= (bands - 1U));
    assert(slots_size >= bands);
    assert(scratch_size >= pot_plan_scratch_size(bands));
}
// NOLINTEND(bugprone-easily-swappable-parameters)

/// Gives each operation the index of its detail output (equation 73): all the details, level by
/// level from the last to the first, each level in increasing operation index.
///
/// @param[in,out] operations the operations in the order they run, ascending by level.
/// @param[in] count the number of operations.
inline void number_detail_outputs(ArrayView<PotOperation> operations,
                                  std::uint32_t count) noexcept {
    std::uint32_t next = 1;
    std::uint32_t end = count;
    while (end > 0U) { // each pass takes one whole level, from the last one
        const std::uint32_t level = operations[end - 1U].level;
        std::uint32_t begin = end;
        while (begin > 0U && operations[begin - 1U].level == level) {
            --begin;
        }
        for (std::uint32_t k = begin; k < end; ++k) {
            operations[k].detail_output = next;
            ++next;
        }
        end = begin;
    }
}

} // namespace internal

/// Builds the multilevel structure for NZ sequences.
///
/// @req 4.5.5 Equations 59 to 73.
/// @param[in] bands NZ, 1 to 2^16.
/// @param[out] operations at least NZ - 1 operations; they receive the plan.
/// @param[out] output_slots at least NZ values; they receive the slot of each R(z).
/// @param[out] scratch at least pot_plan_scratch_size(NZ) values; the content is lost.
/// @return the plan, which refers to `operations` and `output_slots`.
inline PotPlan build_pot_plan(std::uint32_t bands, ArrayView<PotOperation> operations,
                              ArrayView<std::uint32_t> output_slots,
                              ArrayView<std::uint32_t> scratch) noexcept {
    internal::assert_plan_memory(bands, operations.size(), output_slots.size(), scratch.size());
    const ArrayView<std::uint32_t> current(scratch.data(), bands);
    const ArrayView<std::uint32_t> following(scratch.data() + bands, bands);
    for (std::uint32_t z = 0; z < bands; ++z) {
        current[z] = z; // the sequences of the first level are the inputs
    }
    std::uint32_t inputs = bands;   // M_l
    std::uint32_t carried = inputs; // index of the unpaired input with b true, or none
    std::uint32_t count = 0;        // operations made
    for (std::uint32_t level = 1; inputs > 1U; ++level) {
        const bool odd = (inputs % 2U) == 1U;
        const std::uint32_t pairs = inputs / 2U;
        const std::uint32_t first = (level % 2U == 0U && odd) ? 1U : 0U; // equation 65
        for (std::uint32_t i = 0; i < pairs; ++i) {
            const std::uint32_t j = (2U * i) + first;
            const bool secondary_first = j == carried; // b(j): I(j) is the secondary input
            PotOperation &op = operations[count];
            op.level = level;
            op.index = i;
            op.primary = secondary_first ? current[j + 1U] : current[j];
            op.secondary = secondary_first ? current[j] : current[j + 1U];
            op.unbalanced = j == carried || (j + 1U) == carried;
            ++count;
        }
        // The inputs of the next level, equations 67 and 70.
        const std::uint32_t outputs = (inputs + 1U) / 2U; // M_(l+1)
        const std::uint32_t unpaired = (level % 2U == 0U) ? current[0] : current[inputs - 1U];
        const std::uint32_t next_level = level + 1U;
        carried = outputs; // none
        for (std::uint32_t i = 0; i < outputs; ++i) {
            // The unpaired sequence goes last to an even level and first to an odd one.
            const std::uint32_t unpaired_at = (next_level % 2U == 0U) ? outputs - 1U : 0U;
            const bool takes_unpaired = odd && i == unpaired_at;
            if (takes_unpaired) {
                following[i] = unpaired;
                carried = i;
            } else if (odd && next_level % 2U == 1U) {
                following[i] = operations[count - pairs + (i - 1U)].primary;
            } else {
                following[i] = operations[count - pairs + i].primary;
            }
        }
        for (std::uint32_t i = 0; i < outputs; ++i) {
            current[i] = following[i];
        }
        inputs = outputs;
    }
    assert(count == (bands - 1U));
    internal::number_detail_outputs(operations, count);
    output_slots[0] = count == 0U ? 0U : operations[count - 1U].primary; // R(0), equation 72
    for (std::uint32_t k = 0; k < count; ++k) {
        output_slots[operations[k].detail_output] = operations[k].secondary;
    }
    PotPlan plan;
    plan.bands = bands;
    plan.operations = ArrayView<const PotOperation>(operations.data(), count);
    plan.output_slots = ArrayView<const std::uint32_t>(output_slots.data(), bands);
    return plan;
}

/// For each output sequence R(z), z = 1 to NZ - 1, the position among the operations of the
/// operation that has it as detail output (the position in `plan.operations`). The header lists the
/// pairs (B, C) in the order of z (table 5-4), the transform keeps them in the order of the
/// operations; this is the map between the two.
///
/// @req 5.4.4.3.4 Table 5-4
/// @param[in] plan the plan.
/// @param[out] index NZ values; index[z] for z >= 1 is the position of the operation whose detail
///             output is R(z); index[0] is set to 0 and means nothing.
inline void build_detail_index(const PotPlan &plan, ArrayView<std::uint32_t> index) noexcept {
    assert(index.size() >= plan.bands);
    index[0] = 0U;
    for (std::size_t k = 0; k < plan.operations.size(); ++k) {
        index[plan.operations[k].detail_output] = static_cast<std::uint32_t>(k);
    }
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_POT_PLAN_HPP
