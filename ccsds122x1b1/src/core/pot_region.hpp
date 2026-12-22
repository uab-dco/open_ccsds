// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_POT_REGION_HPP
#define CCSDS122X1B1_CORE_POT_REGION_HPP

// Hardware-ready core (C++17). The POT of one region (4.5.6, 4.5.7, 4.5.9): the mean subtraction of
// each of the NZ sequences, then the pairwise operations of the multilevel structure in the order
// of the plan, each trained on the sequences it receives (so the flips of a level are known before
// the parameters of the next level, 4.5.7.1), and the inverse.
//
// The region is NZ sequences of `length` = f_r N_X samples (equation 75) in one array, sequence
// after sequence: sequence in slot z is data[z * length .. (z + 1) * length). After the forward
// transform the output sequence R(z) is in slot `plan.output_slots[z]`; the inverse takes its input
// the same way. The side information of the region (4.5.8) is kept by operation, in the order in
// which the operations run (the order of `plan.operations`); the header module puts the pairs in
// the order of the output sequences with `PotOperation::detail_output`.

#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/contracts.hpp>
#include <ccsds122x1b1/core/mean_subtract.hpp>
#include <ccsds122x1b1/core/pairwise_op.hpp>
#include <ccsds122x1b1/core/pairwise_training.hpp>
#include <ccsds122x1b1/core/pairwise_weights.hpp>
#include <ccsds122x1b1/core/pot_plan.hpp>
#include <ccsds122x1b1/core/status.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>

namespace ccsds122x1 {

/// @req 4.5.7.2 How the flip inputs are chosen.
enum class FlipMode : std::uint8_t { Bypass, Stable };

/// The side information of one region (4.5.8), in caller memory.
struct PotSideInfo {
    ArrayView<std::int64_t> means; ///< NZ nominal means m, by input sequence
    ArrayView<std::int32_t> b;     ///< NZ - 1 training parameters B, by operation
    ArrayView<std::int32_t> c;     ///< NZ - 1 training parameters C, by operation
    ArrayView<std::uint8_t> flip;  ///< NZ - 1 flip inputs (0 or 1), by operation
};

/// @req 4.5.7.4, 4.5.7.5 Equations 80 and 81.
/// @param[in] mode bypass or stable.
/// @param[in] has_previous whether there is a region before this one (r > 0).
/// @param[in] previous_b B of the same operation in the previous region.
/// @param[in] previous_c C of the same operation in the previous region.
/// @param[in] previous_flip its flip input.
/// @param[in] b B of the operation in this region.
/// @param[in] c C of the operation in this region.
/// @return the flip input of the operation in this region.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the values of equation 81
[[nodiscard]] constexpr bool next_flip(FlipMode mode, bool has_previous, std::int32_t previous_b,
                                       std::int32_t previous_c, bool previous_flip, std::int32_t b,
                                       std::int32_t c) noexcept {
    if (mode == FlipMode::Bypass || !has_previous) {
        return false;
    }
    const bool both_negative = b == -1 && previous_b == -1;
    const bool sign_change = (c < 0) != (previous_c < 0);
    return (both_negative && sign_change) ? !previous_flip : previous_flip;
}
// NOLINTEND(bugprone-easily-swappable-parameters)

namespace internal {

/// Asserts the memory of a region.
///
/// @param[in] plan the plan.
/// @param[in] data_size the samples of the region array.
/// @param[in] length the samples of one sequence.
/// @param[in] info the side information.
inline void assert_region_memory([[maybe_unused]] const PotPlan &plan,
                                 [[maybe_unused]] std::size_t data_size,
                                 [[maybe_unused]] std::size_t length,
                                 [[maybe_unused]] const PotSideInfo &info) noexcept {
    assert(length >= 1U && data_size >= static_cast<std::size_t>(plan.bands) * length);
    assert(info.means.size() >= plan.bands);
    assert(info.b.size() >= plan.operations.size() && info.c.size() >= plan.operations.size());
    assert(info.flip.size() >= plan.operations.size());
}

/// @tparam Sample int32_t or int64_t.
/// @param[in] data the array of the region.
/// @param[in] slot the slot of a sequence.
/// @param[in] length the number of samples of a sequence.
/// @return the sequence.
template <typename Sample>
[[nodiscard]] inline ArrayView<Sample> sequence_view(ArrayView<Sample> data, std::uint32_t slot,
                                                     std::size_t length) noexcept {
    return ArrayView<Sample>(data.data() + (static_cast<std::size_t>(slot) * length), length);
}

} // namespace internal

/// The forward transform of one region.
///
/// @tparam Sample int32_t or int64_t.
/// @req 4.5.5.4, 4.5.6, 4.5.7 with the training of 4.5.4.3.3 and the nominal mean of equation 34.
/// @param[in] plan the multilevel structure of NZ sequences.
/// @param[in,out] data the NZ sequences S(z) on entry; the output sequences, in the slots of
///                `plan.output_slots`, on return. Every sample and intermediate value must be below
///                2^35 in magnitude.
/// @param[in] length the samples of one sequence, f_r N_X, 1 to 2^21.
/// @param[in] omega the arithmetic precision, 9 to 16.
/// @param[in] mode bypass or stable.
/// @param[in] previous the side information of the previous region of the image (the one with the
///            index r - 1) in stable mode, or null for the first region and for the bypass mode.
/// @param[out] info the side information of this region.
/// @return Ok, or InvalidParameter when Omega is out of range (nothing changes).
template <typename Sample>
[[nodiscard]] inline Status
pot_region_forward(const PotPlan &plan, ArrayView<Sample> data, std::size_t length, unsigned omega,
                   FlipMode mode, const PotSideInfo *previous, const PotSideInfo &info) noexcept {
    static_assert(is_transform_sample<Sample>);
    if (!is_valid_omega(omega)) {
        return Status::InvalidParameter;
    }
    internal::assert_region_memory(plan, data.size(), length, info);
    for (std::uint32_t z = 0; z < plan.bands; ++z) {
        const ArrayView<Sample> sequence = internal::sequence_view(data, z, length);
        info.means[z] = nominal_mean(ArrayView<const Sample>(sequence.data(), length));
        subtract_mean(sequence, info.means[z]);
    }
    for (std::size_t k = 0; k < plan.operations.size(); ++k) {
        const PotOperation &step = plan.operations[k];
        const ArrayView<Sample> primary = internal::sequence_view(data, step.primary, length);
        const ArrayView<Sample> secondary = internal::sequence_view(data, step.secondary, length);
        const PairKind kind = step.unbalanced ? PairKind::Unbalanced : PairKind::Balanced;
        const PairTraining training =
            train_pair_sequences(ArrayView<const Sample>(primary.data(), length),
                                 ArrayView<const Sample>(secondary.data(), length), omega, kind);
        const bool flip = previous == nullptr
                              ? next_flip(mode, false, 1, 0, false, training.b, training.c)
                              : next_flip(mode, true, previous->b[k], previous->c[k],
                                          previous->flip[k] != 0U, training.b, training.c);
        info.b[k] = training.b;
        info.c[k] = training.c;
        info.flip[k] = flip ? 1U : 0U;
        pairwise_forward(make_pairwise_operation(omega, training.b, training.c, flip, kind),
                         primary, secondary);
    }
    return Status::Ok;
}

/// The flip inputs that the side information implies (equation 81), for a decoder that has the
/// training parameters but not the flips of every region.
///
/// @req 4.5.7.5 Equation 81.
/// @param[in] plan the multilevel structure.
/// @param[in] mode bypass or stable.
/// @param[in] previous the side information of the previous region, or null for the first region
///            and for the bypass mode. Its flips must be right.
/// @param[in,out] info the side information of this region: B and C on entry; the flips are set.
inline void pot_derive_flips(const PotPlan &plan, FlipMode mode, const PotSideInfo *previous,
                             const PotSideInfo &info) noexcept {
    for (std::size_t k = 0; k < plan.operations.size(); ++k) {
        const bool flip = previous == nullptr
                              ? next_flip(mode, false, 1, 0, false, info.b[k], info.c[k])
                              : next_flip(mode, true, previous->b[k], previous->c[k],
                                          previous->flip[k] != 0U, info.b[k], info.c[k]);
        info.flip[k] = flip ? 1U : 0U;
    }
}

/// The inverse transform of one region.
///
/// @tparam Sample int32_t or int64_t.
/// @req 4.5.9 The pairwise operations are inverted in the opposite order (4.5.4.6), then the mean
/// subtractions (4.5.3.4).
/// @param[in] plan the multilevel structure of NZ sequences.
/// @param[in,out] data the output sequences, in the slots of `plan.output_slots`, on entry; the
///                input sequences S(z) on return.
/// @param[in] length the samples of one sequence.
/// @param[in] omega the arithmetic precision, 9 to 16.
/// @param[in] info the side information of the region, with the flips.
/// @return Ok, or InvalidParameter when Omega, a B or a C is out of range (nothing changes).
template <typename Sample>
[[nodiscard]] inline Status pot_region_inverse(const PotPlan &plan, ArrayView<Sample> data,
                                               std::size_t length, unsigned omega,
                                               const PotSideInfo &info) noexcept {
    static_assert(is_transform_sample<Sample>);
    internal::assert_region_memory(plan, data.size(), length, info);
    if (!is_valid_omega(omega)) {
        return Status::InvalidParameter;
    }
    for (std::size_t k = 0; k < plan.operations.size(); ++k) {
        if (validate_pairwise_params(omega, info.b[k], info.c[k]) != Status::Ok) {
            return Status::InvalidParameter;
        }
    }
    for (std::size_t step = plan.operations.size(); step > 0; --step) {
        const std::size_t k = step - 1U;
        const PotOperation &op = plan.operations[k];
        const PairKind kind = op.unbalanced ? PairKind::Unbalanced : PairKind::Balanced;
        pairwise_inverse(
            make_pairwise_operation(omega, info.b[k], info.c[k], info.flip[k] != 0U, kind),
            internal::sequence_view(data, op.primary, length),
            internal::sequence_view(data, op.secondary, length));
    }
    for (std::uint32_t z = 0; z < plan.bands; ++z) {
        add_mean(internal::sequence_view(data, z, length), info.means[z]);
    }
    return Status::Ok;
}

/// Largest magnitude, in bits, of an input of an inverse pairwise operation that
/// pot_region_inverse_checked() accepts: |value| < 2^34. A compressor never produces a larger one
/// (a sample of n + U <= 31 bits grows by at most 3 bits through the structure, G120.3 table 5-2),
/// and below it no intermediate value of the inverse leaves the range of the lifting (the
/// weights have at most Omega + 2 bits, so a lifting step grows a value at most nine times and the
/// four steps of the inverse by less than 2^10).
inline constexpr unsigned kInverseInputBits = 34U;

namespace internal {

/// @tparam Sample int32_t or int64_t.
/// @param[in] value any value.
/// @return whether it fits Sample.
template <typename Sample> [[nodiscard]] constexpr bool fits_sample(std::int64_t value) noexcept {
    return value >= static_cast<std::int64_t>(std::numeric_limits<Sample>::min()) &&
           value <= static_cast<std::int64_t>(std::numeric_limits<Sample>::max());
}

/// @tparam Sample int32_t or int64_t.
/// @param[in] op the operation that made the outputs.
/// @param[in,out] principal the principal output on entry, the primary input on return.
/// @param[in,out] detail the detail output on entry, the secondary input on return.
/// @return whether every input was within kInverseInputBits and every output fits Sample.
template <typename Sample>
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the principal and detail outputs
[[nodiscard]] inline bool pairwise_inverse_checked(const PairwiseOperation &op,
                                                   ArrayView<Sample> principal,
                                                   ArrayView<Sample> detail) noexcept {
    // An int32 input is below the limit by its type; inputs below the limit give int64 outputs.
    constexpr bool kWide = std::is_same_v<Sample, std::int64_t>;
    for (std::size_t i = 0; i < principal.size(); ++i) {
        const std::int64_t p = principal[i];
        const std::int64_t d = detail[i];
        if constexpr (kWide) {
            constexpr std::int64_t limit = power_of_two(kInverseInputBits);
            if (p <= -limit || p >= limit || d <= -limit || d >= limit) {
                return false;
            }
        }
        const PairwiseSamples out = pairwise_inverse_sample(op, p, d);
        if constexpr (!kWide) {
            if (!fits_sample<Sample>(out.principal) || !fits_sample<Sample>(out.detail)) {
                return false;
            }
        }
        principal[i] = static_cast<Sample>(out.principal);
        detail[i] = static_cast<Sample>(out.detail);
    }
    return true;
}
// NOLINTEND(bugprone-easily-swappable-parameters)

} // namespace internal

/// The inverse transform of one region, for output sequences that may come from a stream that no
/// compressor wrote (a decoder): the same result as pot_region_inverse() for every region that a
/// compressor can produce, and a refusal instead of an assert for the others.
///
/// @tparam Sample int32_t or int64_t.
/// @req 4.5.9 As pot_region_inverse().
/// @param[in] plan the multilevel structure of NZ sequences.
/// @param[in,out] data the output sequences, in the slots of `plan.output_slots`, on entry; the
///                input sequences S(z) on return when Ok; unspecified on InvalidCodedData.
/// @param[in] length the samples of one sequence.
/// @param[in] omega the arithmetic precision, 9 to 16.
/// @param[in] info the side information of the region, with the flips.
/// @return Ok; InvalidParameter when Omega, a B or a C is out of range (nothing changes);
///         InvalidCodedData when a value of the sequences is not below 2^kInverseInputBits at the
///         input of an operation or an output does not fit Sample.
template <typename Sample>
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the arguments of pot_region_inverse()
[[nodiscard]] inline Status pot_region_inverse_checked(const PotPlan &plan, ArrayView<Sample> data,
                                                       std::size_t length, unsigned omega,
                                                       const PotSideInfo &info) noexcept {
    static_assert(is_transform_sample<Sample>);
    internal::assert_region_memory(plan, data.size(), length, info);
    if (!is_valid_omega(omega)) {
        return Status::InvalidParameter;
    }
    for (std::size_t k = 0; k < plan.operations.size(); ++k) {
        if (validate_pairwise_params(omega, info.b[k], info.c[k]) != Status::Ok) {
            return Status::InvalidParameter;
        }
    }
    for (std::size_t step = plan.operations.size(); step > 0; --step) {
        const std::size_t k = step - 1U;
        const PotOperation &op = plan.operations[k];
        const PairKind kind = op.unbalanced ? PairKind::Unbalanced : PairKind::Balanced;
        const PairwiseOperation operation =
            make_pairwise_operation(omega, info.b[k], info.c[k], info.flip[k] != 0U, kind);
        if (!internal::pairwise_inverse_checked<Sample>(
                operation, internal::sequence_view(data, op.primary, length),
                internal::sequence_view(data, op.secondary, length))) {
            return Status::InvalidCodedData;
        }
    }
    for (std::uint32_t z = 0; z < plan.bands; ++z) {
        const ArrayView<Sample> sequence = internal::sequence_view(data, z, length);
        for (std::size_t i = 0; i < length; ++i) {
            const std::int64_t value = static_cast<std::int64_t>(sequence[i]) + info.means[z];
            if constexpr (std::is_same_v<Sample, std::int32_t>) { // any int64 fits int64
                if (!internal::fits_sample<Sample>(value)) {
                    return Status::InvalidCodedData;
                }
            }
            sequence[i] = static_cast<Sample>(value);
        }
    }
    return Status::Ok;
}
// NOLINTEND(bugprone-easily-swappable-parameters)

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_POT_REGION_HPP
