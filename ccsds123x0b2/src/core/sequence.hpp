// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_SEQUENCE_HPP
#define CCSDS123X0B2_CORE_SEQUENCE_HPP

// Hardware-ready core (C++17). The processing order, kept apart from every calculation: the order
// of the entropy coder input sequence of 5.4.2, as a cursor that steps through its slots. The
// nested loops of the standard become a state machine, so that it can be paused at any slot and
// can also run backwards (the hybrid decoder needs the reverse order, 5.4.3.3.1).

#include <ccsds123x0b2/core/encoding_params.hpp>
#include <ccsds123x0b2/core/image_params.hpp>
#include <ccsds123x0b2/core/predictor_params.hpp>
#include <ccsds123x0b2/core/symbol.hpp>

#include <cstdint>

namespace ccsds123 {

/// Everything that determines the entropy coder input sequence.
struct SequenceParams {
    std::uint32_t nx = 1;
    std::uint32_t ny = 1;
    std::uint32_t nz = 1;
    SampleOrder order = SampleOrder::BandInterleaved;
    std::uint32_t interleaving_depth = 1;    ///< M, used with BI order
    bool periodic_update = false;            ///< whether error limits are part of the sequence
    std::uint8_t update_period_exponent = 0; ///< u
    bool absolute_limits = false;            ///< whether absolute error limits are used
    bool relative_limits = false;            ///< whether relative error limits are used
    bool absolute_band_dependent = false;
    bool relative_band_dependent = false;
};

/// @param[in] image a valid image.
/// @param[in] predictor valid predictor parameters.
/// @param[in] encoding valid encoder parameters.
/// @return the sequence parameters that they imply.
[[nodiscard]] inline SequenceParams make_sequence_params(const ImageParams &image,
                                                         const PredictorParams &predictor,
                                                         const EncodingParams &encoding) noexcept {
    const FidelityParams &fidelity = predictor.fidelity;
    SequenceParams params;
    params.nx = image.nx;
    params.ny = image.ny;
    params.nz = image.nz;
    params.order = encoding.order;
    params.interleaving_depth = encoding.interleaving_depth;
    params.periodic_update = fidelity.periodic_update;
    params.update_period_exponent = fidelity.update_period_exponent;
    params.absolute_limits = uses_absolute_limits(fidelity.method);
    params.relative_limits = uses_relative_limits(fidelity.method);
    params.absolute_band_dependent =
        fidelity.absolute.assignment == ErrorLimitAssignment::BandDependent;
    params.relative_band_dependent =
        fidelity.relative.assignment == ErrorLimitAssignment::BandDependent;
    return params;
}

/// @param[in] params valid sequence parameters.
/// @return the number of absolute error limit values at the start of an update period (5.4.2.2.2).
[[nodiscard]] inline std::uint32_t absolute_limits_per_period(const SequenceParams &params) {
    if (!params.periodic_update || !params.absolute_limits) {
        return 0U;
    }
    return params.absolute_band_dependent ? params.nz : 1U;
}

/// @param[in] params valid sequence parameters.
/// @return the number of relative error limit values at the start of an update period (5.4.2.2.2).
[[nodiscard]] inline std::uint32_t relative_limits_per_period(const SequenceParams &params) {
    if (!params.periodic_update || !params.relative_limits) {
        return 0U;
    }
    return params.relative_band_dependent ? params.nz : 1U;
}

/// @param[in] params valid sequence parameters with periodic updating.
/// @return the number of update periods, ceil(NY / 2^u) (4.8.2.4.2).
[[nodiscard]] inline std::uint32_t update_period_count(const SequenceParams &params) {
    return ((params.ny - 1U) >> params.update_period_exponent) + 1U;
}

/// @param[in] params valid sequence parameters.
/// @return the number of slots of the entropy coder input sequence: the NX * NY * NZ mapped
///         indices plus the periodic error limit values (5.4.1).
[[nodiscard]] inline std::uint64_t sequence_length(const SequenceParams &params) {
    const std::uint64_t samples = std::uint64_t{params.nx} * params.ny * params.nz;
    if (!params.periodic_update) {
        return samples;
    }
    const std::uint64_t per_period =
        std::uint64_t{absolute_limits_per_period(params)} + relative_limits_per_period(params);
    return samples + per_period * update_period_count(params);
}

/// A position in the entropy coder input sequence. The sequence is never empty. Typical use:
/// @code
/// SequenceCursor cursor(params);          // at the first slot
/// do { use(cursor.slot()); } while (cursor.advance());
/// @endcode
class SequenceCursor {
  public:
    /// Places the cursor at the first slot.
    ///
    /// @param[in] params valid sequence parameters: those of a valid image and valid predictor
    ///            and encoder parameters, so that periodic updating comes with BI order.
    explicit SequenceCursor(const SequenceParams &params) noexcept
        : params_(params),
          last_group_start_(((params.nz - 1U) / depth_of(params)) * depth_of(params)) {
        seek_first();
    }

    /// @return the current slot.
    [[nodiscard]] const Slot &slot() const noexcept { return slot_; }

    /// @return the number of slots before the current one, 0 to sequence_length() - 1.
    [[nodiscard]] std::uint64_t index() const noexcept { return index_; }

    /// @return the number of slots of the sequence.
    [[nodiscard]] std::uint64_t length() const noexcept { return sequence_length(params_); }

    /// Moves to the first slot.
    void seek_first() noexcept {
        index_ = 0;
        if (params_.order == SampleOrder::BandSequential) {
            set_sample(0U, 0U, 0U);
        } else {
            enter_frame(0U);
        }
    }

    /// Moves to the last slot, which always holds the mapped index of the last sample.
    void seek_last() noexcept {
        index_ = length() - 1U;
        group_start_ = last_group_start_;
        set_sample(params_.nz - 1U, params_.ny - 1U, params_.nx - 1U);
    }

    /// Moves to the next slot.
    ///
    /// @return false, leaving the cursor where it was, when it is at the last slot.
    [[nodiscard]] bool advance() noexcept {
        bool moved = false;
        if (params_.order == SampleOrder::BandSequential) {
            moved = advance_sequential();
        } else if (slot_.kind == SlotKind::MappedIndex) {
            moved = advance_interleaved();
        } else {
            advance_limit();
            moved = true;
        }
        if (moved) {
            ++index_;
        }
        return moved;
    }

    /// Moves to the previous slot.
    ///
    /// @return false, leaving the cursor where it was, when it is at the first slot.
    [[nodiscard]] bool retreat() noexcept {
        if (index_ == 0U) {
            return false;
        }
        --index_;
        if (params_.order == SampleOrder::BandSequential) {
            retreat_sequential();
        } else if (slot_.kind == SlotKind::MappedIndex) {
            retreat_interleaved();
        } else {
            retreat_limit();
        }
        return true;
    }

  private:
    /// @param[in] params sequence parameters.
    /// @return M for BI order; 1 for BSQ order, where M is not used.
    [[nodiscard]] static std::uint32_t depth_of(const SequenceParams &params) noexcept {
        return params.order == SampleOrder::BandSequential ? 1U : params.interleaving_depth;
    }

    /// @return one past the last band of the current sub-frame group (BI order).
    [[nodiscard]] std::uint32_t group_end() const noexcept {
        const std::uint32_t remaining = params_.nz - group_start_;
        return group_start_ +
               (remaining < params_.interleaving_depth ? remaining : params_.interleaving_depth);
    }

    /// @param[in] z band.
    /// @param[in] y frame.
    /// @param[in] x position in the line.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): z, y, x as in the standard
    void set_sample(std::uint32_t z, std::uint32_t y, std::uint32_t x) noexcept {
        slot_.kind = SlotKind::MappedIndex;
        slot_.at.z = z;
        slot_.at.y = y;
        slot_.at.x = x;
    }

    /// @param[in] kind one of the two error limit kinds.
    /// @param[in] z band of the value, 0 for a band-independent one.
    /// @param[in] y first frame of the update period.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): z, y as in the standard
    void set_limit(SlotKind kind, std::uint32_t z, std::uint32_t y) noexcept {
        slot_.kind = kind;
        slot_.at.z = z;
        slot_.at.y = y;
        slot_.at.x = 0U;
    }

    /// @param[in] y a frame.
    /// @return whether error limit values precede the samples of frame y (5.4.2.2.2).
    [[nodiscard]] bool has_limits_at(std::uint32_t y) const noexcept {
        const std::uint32_t mask = (std::uint32_t{1} << params_.update_period_exponent) - 1U;
        return params_.periodic_update && (y & mask) == 0U;
    }

    /// BI order: moves to the first slot of frame y.
    ///
    /// @param[in] y a frame.
    void enter_frame(std::uint32_t y) noexcept {
        if (has_limits_at(y) && absolute_limits_per_period(params_) != 0U) {
            set_limit(SlotKind::AbsoluteErrorLimit, 0U, y);
        } else if (has_limits_at(y) && relative_limits_per_period(params_) != 0U) {
            set_limit(SlotKind::RelativeErrorLimit, 0U, y);
        } else {
            enter_samples(y);
        }
    }

    /// BI order: moves to the first sample of frame y.
    ///
    /// @param[in] y a frame.
    void enter_samples(std::uint32_t y) noexcept {
        group_start_ = 0U;
        set_sample(0U, y, 0U);
    }

    /// BI order: moves forward from an error limit slot.
    void advance_limit() noexcept {
        const std::uint32_t y = slot_.at.y;
        const bool absolute_slot = slot_.kind == SlotKind::AbsoluteErrorLimit;
        const std::uint32_t count = absolute_slot ? absolute_limits_per_period(params_)
                                                  : relative_limits_per_period(params_);
        if (slot_.at.z + 1U < count) {
            ++slot_.at.z;
        } else if (absolute_slot && relative_limits_per_period(params_) != 0U) {
            set_limit(SlotKind::RelativeErrorLimit, 0U, y);
        } else {
            enter_samples(y);
        }
    }

    /// BI order: the loops of 5.4.2.2.2 over i, x and z, one step.
    ///
    /// @return false at the last slot.
    [[nodiscard]] bool advance_interleaved() noexcept {
        const std::uint32_t end = group_end();
        if (slot_.at.z + 1U < end) {
            ++slot_.at.z;
        } else if (slot_.at.x + 1U < params_.nx) {
            ++slot_.at.x;
            slot_.at.z = group_start_;
        } else if (end < params_.nz) {
            group_start_ = end;
            slot_.at.x = 0U;
            slot_.at.z = group_start_;
        } else if (slot_.at.y + 1U < params_.ny) {
            enter_frame(slot_.at.y + 1U);
        } else {
            return false;
        }
        return true;
    }

    /// BSQ order: the loops of 5.4.2.3, one step.
    ///
    /// @return false at the last slot.
    [[nodiscard]] bool advance_sequential() noexcept {
        if (slot_.at.x + 1U < params_.nx) {
            ++slot_.at.x;
        } else if (slot_.at.y + 1U < params_.ny) {
            ++slot_.at.y;
            slot_.at.x = 0U;
        } else if (slot_.at.z + 1U < params_.nz) {
            set_sample(slot_.at.z + 1U, 0U, 0U);
        } else {
            return false;
        }
        return true;
    }

    /// BSQ order, one step back from a slot that is not the first one.
    void retreat_sequential() noexcept {
        if (slot_.at.x > 0U) {
            --slot_.at.x;
        } else if (slot_.at.y > 0U) {
            --slot_.at.y;
            slot_.at.x = params_.nx - 1U;
        } else {
            set_sample(slot_.at.z - 1U, params_.ny - 1U, params_.nx - 1U);
        }
    }

    /// BI order, one step back from a mapped index slot that is not the first one.
    void retreat_interleaved() noexcept {
        if (slot_.at.z > group_start_) {
            --slot_.at.z;
        } else if (slot_.at.x > 0U) {
            --slot_.at.x;
            slot_.at.z = group_end() - 1U;
        } else if (group_start_ > 0U) {
            // every group before the last one is complete
            slot_.at.z = group_start_ - 1U;
            group_start_ -= params_.interleaving_depth;
            slot_.at.x = params_.nx - 1U;
        } else {
            leave_frame_start(slot_.at.y);
        }
    }

    /// BI order: from the first sample of frame y to the slot before it.
    ///
    /// @param[in] y a frame.
    void leave_frame_start(std::uint32_t y) noexcept {
        const std::uint32_t relative = has_limits_at(y) ? relative_limits_per_period(params_) : 0U;
        const std::uint32_t absolute = has_limits_at(y) ? absolute_limits_per_period(params_) : 0U;
        if (relative != 0U) {
            set_limit(SlotKind::RelativeErrorLimit, relative - 1U, y);
        } else if (absolute != 0U) {
            set_limit(SlotKind::AbsoluteErrorLimit, absolute - 1U, y);
        } else {
            enter_last_sample(y - 1U);
        }
    }

    /// BI order: moves to the last sample of frame y.
    ///
    /// @param[in] y a frame.
    void enter_last_sample(std::uint32_t y) noexcept {
        group_start_ = last_group_start_;
        set_sample(params_.nz - 1U, y, params_.nx - 1U);
    }

    /// BI order, one step back from an error limit slot that is not the first slot.
    void retreat_limit() noexcept {
        const std::uint32_t y = slot_.at.y;
        if (slot_.at.z > 0U) {
            --slot_.at.z;
            return;
        }
        const std::uint32_t absolute = absolute_limits_per_period(params_);
        if (slot_.kind == SlotKind::RelativeErrorLimit && absolute != 0U) {
            set_limit(SlotKind::AbsoluteErrorLimit, absolute - 1U, y);
        } else {
            enter_last_sample(y - 1U);
        }
    }

    SequenceParams params_;
    std::uint32_t last_group_start_ = 0; ///< first band of the last sub-frame group
    std::uint32_t group_start_ = 0;      ///< i * M of the current sub-frame group
    std::uint64_t index_ = 0;
    Slot slot_;
};

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_SEQUENCE_HPP
