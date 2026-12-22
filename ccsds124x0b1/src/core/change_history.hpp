// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CORE_CHANGE_HISTORY_HPP
#define CCSDS124X0B1_CORE_CHANGE_HISTORY_HPP

// Hardware-ready core (C++17). What the encoding step needs to know about the past cycles: the
// effective robustness level V_t (equation 14), the changes of the window that X_t codes
// (equation 16) and whether p was 1 more than once in the window of c_t (equation 20).
//
// "Lag" is how many cycles ago: lag 0 is the current cycle t, lag i is t - i.
//
//   needs                         how far back         kept as
//   <X_t> = OR of D_(t-i)         lag 0 to R_t <= 7    the last 8 change vectors, in a ring
//   V_t: whether D_(t-i) is 0     lag up to 15         one bit per cycle
//   c_t: p_(t-i)                  lag 0 to V_t <= 15   one bit per cycle
//
// Nothing older than the first cycle is ever looked at, so the ring needs no initialization.

#include <ccsds124x0b1/core/bit_vector.hpp>
#include <ccsds124x0b1/core/contracts.hpp>
#include <ccsds124x0b1/core/limits.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds124 {

/// Change vectors that are kept: D_t and the 7 before it, for R_t up to kMaxRobustness.
inline constexpr std::uint32_t kChangeRingSlots = kMaxRobustness + 1U;

/// One bit per cycle: bit i is about lag i, for lags 0 to 15.
using CycleFlags = std::uint16_t;

/// @req 5.3.2.2 The effective robustness level V_t, equation 14.
///
/// For t <= R_t it is R_t. Otherwise it is R_t + C_t, where C_t is the largest number up to
/// min(t, 15) - R_t such that D_(t-i) is zero for all lags i from R_t + 1 to R_t + C_t. Both
/// cases are the same loop: start at R_t and go up while the next older cycle exists (up to lag
/// min(t, 15)) and did not change the mask. For t <= R_t it does not start.
///
/// @param[in] changed bit i set when D_(t-i) has a '1'.
/// @param[in] robustness R_t, 0 to kMaxRobustness.
/// @param[in] cycle min(t, 15).
/// @return V_t, 0 to 15.
[[nodiscard]] constexpr unsigned
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): in the order of the equation
effective_robustness(CycleFlags changed, unsigned robustness, unsigned cycle) noexcept {
    internal::assert_precondition(robustness <= kMaxRobustness);
    internal::assert_precondition(cycle <= kMaxEffectiveRobustness);
    unsigned level = robustness;
    while (level < cycle && ((static_cast<unsigned>(changed) >> (level + 1U)) & 1U) == 0U) {
        ++level;
    }
    return level;
}

/// @req 5.3.3.1 Whether p_i was 1 more than once for i from max(0, t - V_t) to t, which is what
/// c_t says (equation 20). p_0 counts like any other p_i, although it has no effect on B_0.
///
/// @param[in] new_mask bit i set when p_(t-i) was 1.
/// @param[in] level V_t, 0 to 15.
/// @param[in] cycle min(t, 15).
/// @return whether two or more of those p_i are 1.
[[nodiscard]] constexpr bool
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): level and time
new_mask_set_more_than_once(CycleFlags new_mask, unsigned level, unsigned cycle) noexcept {
    internal::assert_precondition(level <= kMaxEffectiveRobustness);
    internal::assert_precondition(cycle <= kMaxEffectiveRobustness);
    const unsigned oldest = level < cycle ? level : cycle; // lag of max(0, t - V_t)
    const std::uint32_t window = std::uint32_t{new_mask} & ((2U << oldest) - 1U);
    return (window & (window - 1U)) != 0U; // something is left after removing the lowest '1'
}

/// The history of the cycles of one stream. Each cycle goes: write D_t into current_change(),
/// record(), ask, advance().
class ChangeHistory {
  public:
    /// Starts a stream: the next cycle is t = 0.
    ///
    /// @param[in] ring kChangeRingSlots vectors of the same number of words, one after another,
    ///            in memory of the caller that outlives the history.
    void init(VectorView ring) noexcept {
        internal::assert_precondition(ring.size() != 0U);
        internal::assert_precondition(ring.size() % kChangeRingSlots == 0U);
        ring_ = ring;
        words_ = ring.size() / kChangeRingSlots;
        changed_ = 0U;
        new_mask_ = 0U;
        cycle_ = 0U;
        head_ = 0U;
    }

    /// @return min(t, 15) of the current cycle. 15 stands for every later time: no rule of the
    ///         standard tells such times apart (R_t is at most 7 and V_t at most 15).
    [[nodiscard]] unsigned cycle() const noexcept { return cycle_; }

    /// @return where D_t of the current cycle is to be written, before record().
    [[nodiscard]] VectorView current_change() const noexcept { return slot(0U); }

    /// Takes note of the current cycle.
    ///
    /// @param[in] changed whether D_t, now in current_change(), has a '1'.
    /// @param[in] new_mask p_t.
    void record(bool changed, bool new_mask) noexcept {
        changed_ = shifted_in(changed_, changed);
        new_mask_ = shifted_in(new_mask_, new_mask);
    }

    /// @req 5.3.2.2 Equation 14, after record().
    ///
    /// @param[in] robustness R_t, 0 to kMaxRobustness.
    /// @return V_t.
    [[nodiscard]] unsigned effective_level(unsigned robustness) const noexcept {
        return effective_robustness(changed_, robustness, cycle_);
    }

    /// @req 5.3.3.1 The count behind c_t (equation 20), after record().
    ///
    /// @param[in] level V_t.
    /// @return whether p was 1 more than once in the window.
    [[nodiscard]] bool new_mask_twice(unsigned level) const noexcept {
        return new_mask_set_more_than_once(new_mask_, level, cycle_);
    }

    /// @req 5.3.3.1 Equation 16, after current_change() was written: <X_t>, the OR of D_(t-i) for
    /// lags i from 0 to min(R_t, t).
    ///
    /// This one expression gives the three lines of equation 16. R_t = 0: D_t. t <= R_t: D_0 to
    /// D_t, and D_0 is zero. Otherwise D_(t-R_t) to D_t.
    ///
    /// @param[in] robustness R_t, 0 to kMaxRobustness.
    /// @param[out] changes <X_t>, not reversed: bit i of it is set when position i of the mask
    ///             changed in the window.
    void window_changes(unsigned robustness, VectorView changes) const noexcept {
        internal::assert_precondition(robustness <= kMaxRobustness);
        internal::assert_precondition(changes.size() == words_);
        const unsigned oldest = robustness < cycle_ ? robustness : cycle_;
        for (std::size_t w = 0; w < words_; ++w) {
            std::uint32_t any = 0U;
            for (unsigned lag = 0U; lag <= oldest; ++lag) { // at most 8 times
                any |= slot(lag)[w];
            }
            changes[w] = any;
        }
    }

    /// Ends the current cycle: the next one is t + 1.
    void advance() noexcept {
        if (cycle_ < kMaxEffectiveRobustness) {
            ++cycle_;
        }
        head_ = (head_ + 1U) % kChangeRingSlots;
    }

  private:
    /// @param[in] flags flags of lags 1 up, before the cycle is recorded.
    /// @param[in] current the flag of the current cycle.
    /// @return the flags with the current cycle at lag 0 and the oldest one dropped.
    [[nodiscard]] static CycleFlags shifted_in(CycleFlags flags, bool current) noexcept {
        return static_cast<CycleFlags>((static_cast<unsigned>(flags) << 1U) |
                                       static_cast<unsigned>(current));
    }

    /// @param[in] lag 0 to kChangeRingSlots - 1.
    /// @return the change vector of that lag.
    [[nodiscard]] VectorView slot(unsigned lag) const noexcept {
        const std::uint32_t index = (head_ + kChangeRingSlots - lag) % kChangeRingSlots;
        return subview(ring_, index * words_, words_);
    }

    VectorView ring_;          ///< kChangeRingSlots vectors
    std::size_t words_ = 0U;   ///< words of one vector
    CycleFlags changed_ = 0U;  ///< which D_(t-i) have a '1'
    CycleFlags new_mask_ = 0U; ///< which p_(t-i) are 1
    std::uint8_t cycle_ = 0U;  ///< min(t, 15)
    std::uint32_t head_ = 0U;  ///< slot of lag 0
};

} // namespace ccsds124

#endif // CCSDS124X0B1_CORE_CHANGE_HISTORY_HPP
