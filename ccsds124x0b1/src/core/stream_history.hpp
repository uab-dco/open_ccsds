// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CORE_STREAM_HISTORY_HPP
#define CCSDS124X0B1_CORE_STREAM_HISTORY_HPP

// Hardware-ready core (C++17). What the output vectors decoded so far say about the past of the
// compressor, to refuse an output vector that no compressor writes after them.
//
// DERIVED, all of it: the standard specifies the compressor. Every refusal follows from equations 6
// to 8, 14 and 16 to 20. Nothing is held against what was not received: what a lost or refused
// output vector would have said is unknown.
//
// "Lag" is how many cycles ago: lag 0 is the output vector that is being decoded, t, and lag i is
// t - i. One bit of a CycleFlags register is about one lag, 0 to 15.
//
//   D_(t-i) is kept as      known zero, known nonzero       one bit each
//                           exactly, for lags 1 to 7        a ring of 7 vectors, one bit
//   p_(t-i) as              may be 1, is 1                  one bit each
//   c_(t-i) as              c and the window it was about    a level and one bit
//   "p_(t-i) is 1" as       how far back the p before it is  a lag
//   I_(t-i) XOR I_(t-i-1)   the lag of the last known '1'   4 bits per position, lags 1 to 15
//   B_(t-1) as              a vector that holds every '1' of it
//   the last header as      <X_u>, y_u, V_u, c_u and its lag
//
// The flags c of the windows and the flags p that are certain or ruled out are held together:
// with P_i the number of p in the lags i to 15, each of them is a bound on a difference of two P
// ("0 <= P_i - P_(i+1) <= 1", "P_i - P_(j+1) <= 1" for c = 0, ">= 2" for c = 1, ">= 1" for the
// lags in which the mask shows the p before another one), so that some
// flags p meet them all exactly when these bounds have no contradiction (a longest path problem
// without cycles of positive length).
//
// D_t with t >= 1 is not zero just before the window of V_t (equation 14, V_t is the largest), and
// the vectors D of the window are not zero at most 7 cycles back (R_t <= 7). So 7 vectors are
// enough to hold X_t against every D that it covers.

#include <ccsds124x0b1/core/bit_vector.hpp>
#include <ccsds124x0b1/core/change_history.hpp>
#include <ccsds124x0b1/core/contracts.hpp>
#include <ccsds124x0b1/core/limits.hpp>
#include <ccsds124x0b1/core/packet_parser.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds124 {

/// Change vectors that a stream history keeps: D_(t-1) to D_(t-7).
inline constexpr std::uint32_t kHistoryRingSlots = kMaxRobustness;
/// Vectors that hold, bit by bit, the lag of the last change of each input bit.
inline constexpr std::uint32_t kHistoryLagPlanes = 4U;

/// The vectors of a stream history, in memory of the caller, W words each but for the ring.
struct HistoryMemory {
    VectorView change_ring; ///< kHistoryRingSlots * W words: change vectors that are known
    VectorView input_lags;  ///< kHistoryLagPlanes * W words: when each input bit changed last
    VectorView changes;     ///< <X_u> of the last header
    VectorView values;      ///< y_u of the last header
    VectorView build;       ///< every '1' of B_(t-1) is in it, while M_(t-1) is kept
};

/// What h_t of one output vector says.
struct StreamHeader {
    unsigned level = 0U;         ///< V_t
    bool any_change = false;     ///< X_t has a '1'
    bool values_present = false; ///< k_t and c_t are in the stream
    bool new_mask_twice = false; ///< c_t
    ConstVectorView changes;     ///< <X_t>, word_count(F) words; empty while F is unknown
    ConstVectorView values;      ///< y_t at the positions of <X_t>; empty while F is unknown
};

/// What an output vector shows of the mask update and of the input. A view that is empty is not
/// known. I_(t-1) and I_t are known together: both are empty or neither is.
struct MaskUpdateSeen {
    ConstVectorView previous_mask;   ///< M_(t-1)
    ConstVectorView mask;            ///< M_t
    ConstVectorView previous_vector; ///< I_(t-1)
    ConstVectorView vector;          ///< I_t
};

/// What is known of the flags p, one bit per lag.
struct NewMaskFlags {
    CycleFlags may_be_set = 0U; ///< p_(t-i) may be 1
    CycleFlags is_set = 0U;     ///< p_(t-i) is 1
    /// The lags at which the p before t can be if p_t is 1, by the mask; bit 16 for 16 or more.
    /// 0 when it is not looked at, or p_t cannot be 1.
    std::uint32_t resets = 0U;
    /// When p_t is 1: there is a p at one of the lags 1 to this one. 0 when that is not known.
    std::uint8_t earlier = 0U;
};

/// The history of the output vectors of one stream. Each output vector goes: advance(), the
/// checks, and record() when it is accepted or pass() when it is not.
class StreamHistory {
  public:
    /// Starts with nothing known.
    ///
    /// @param[in] memory the vectors, at least kHistoryRingSlots * `words` words for the ring,
    ///            kHistoryLagPlanes * `words` for the lags and `words` for each of the others.
    ///            They must outlive the history and need no initialization.
    /// @param[in] words the words of the longest vector, W; at least 1.
    void init(const HistoryMemory &memory, std::size_t words) noexcept {
        memory_ = memory;
        words_ = words;
        head_ = 0U;
        used_ = 0U;
        clear_vector(subview(memory_.input_lags, 0U, kHistoryLagPlanes * words_));
        forget();
    }

    /// Forgets all: any number of cycles went by.
    void forget() noexcept {
        quiet_ = 0U;
        loud_ = 0U;
        exact_ = 0U;
        flags_.may_be_set = kEveryLag;
        flags_.is_set = 0U;
        for (std::uint8_t &window : windows_) {
            // cppcheck-suppress useStlAlgorithm ; the core has no <algorithm>
            window = kNoWindow;
        }
        twice_windows_ = 0U;
        for (std::uint8_t &reach : earlier_) {
            // cppcheck-suppress useStlAlgorithm ; the core has no <algorithm>
            reach = 0U;
        }
        last_lag_ = kNoHeader;
        inputs_known_ = 0U;
        for (unsigned plane = 0U; plane < kHistoryLagPlanes; ++plane) {
            clear_vector(subview(memory_.input_lags, plane * words_, used_));
        }
    }

    /// Goes on to a later output vector: what was at lag i is then at lag i + cycles, and of the
    /// cycles up to the new one nothing is known.
    ///
    /// @param[in] cycles at least 1; 16 stands for that many or more.
    void advance(std::uint32_t cycles) noexcept {
        internal::assert_precondition(cycles >= 1U);
        const std::uint32_t steps = cycles < kLags ? cycles : kLags;
        quiet_ = static_cast<CycleFlags>(std::uint32_t{quiet_} << steps);
        loud_ = static_cast<CycleFlags>(std::uint32_t{loud_} << steps);
        exact_ = static_cast<CycleFlags>(std::uint32_t{exact_} << steps);
        flags_.is_set = static_cast<CycleFlags>(std::uint32_t{flags_.is_set} << steps);
        flags_.may_be_set = static_cast<CycleFlags>((std::uint32_t{flags_.may_be_set} << steps) |
                                                    ((1U << steps) - 1U));
        twice_windows_ = static_cast<CycleFlags>(std::uint32_t{twice_windows_} << steps);
        for (std::uint32_t lag = kLags; lag-- > 0U;) {
            windows_[lag] = lag >= steps ? windows_[lag - steps] : kNoWindow;
            earlier_[lag] = lag >= steps ? earlier_[lag - steps] : std::uint8_t{0U};
        }
        last_lag_ = last_lag_ + steps < kNoHeader ? last_lag_ + steps : kNoHeader;
        head_ = (head_ + steps) % kHistoryRingSlots;
        // The lags of the input changes count from the next output vector (see record()).
        if (steps > 1U) {
            age_input_lags(steps - 1U);
            inputs_known_ = 0U;
        }
    }

    /// Says that the current output vector gave nothing: it is not recorded.
    void pass() noexcept {
        age_input_lags(1U);
        inputs_known_ = 0U;
    }

    /// @param[in] level V_t.
    /// @param[in] index t, or 16.
    /// @return whether every D of the lags 1 to V_t is known to be zero, so that X_t = D_t.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): V_t and t
    [[nodiscard]] bool only_change(unsigned level, std::uint32_t index) const noexcept {
        const unsigned reach = smaller(level, kHistoryRingSlots);
        for (unsigned lag = 1U; lag <= reach; ++lag) {
            if (bound_of(lag, index) != Bound::Zero) {
                return false;
            }
        }
        return true;
    }

    /// @req 5.3.2.2 5.3.3.1 Holds V_t and whether X_t = 0 against the changes that are known.
    ///
    /// Equation 14: D_(t-V_t-1) is not zero when V_t < min(t, 15), and the D of lags R_t + 1 to
    /// V_t are zero, R_t <= 7. Equation 16: X_t = 0 only when every D of lags 0 to V_t is zero.
    ///
    /// @param[in] header h_t; its vectors are not looked at.
    /// @return false when no compressor writes it after what is known.
    [[nodiscard]] bool allows_level(const StreamHeader &header) const noexcept {
        const unsigned level = header.level;
        if (level < kMaxEffectiveRobustness && has_lag(quiet_, level + 1U)) {
            return false;
        }
        if ((loud_ & lags(kHistoryRingSlots + 1U, level)) != 0U) {
            return false;
        }
        return header.any_change || (loud_ & lags(0U, level)) == 0U;
    }

    /// @req 5.3.3.1 Holds <X_t> against the change vectors that are known and against the header
    /// that was received last: the window of each covers some cycles (equations 14 and 16).
    ///
    /// @param[in] header h_t, with its vectors.
    /// @param[in] index t, or 16 when it is large or unknown.
    /// @return false when no compressor writes it after what is known.
    [[nodiscard]] bool allows_changes(const StreamHeader &header,
                                      std::uint32_t index) const noexcept {
        const unsigned reach = smaller(header.level, kHistoryRingSlots);
        std::uint32_t wrong = 0U;
        for (std::size_t w = 0; w < header.changes.size(); ++w) {
            for (unsigned lag = 1U; lag <= reach; ++lag) {
                if (has_lag(exact_, lag)) {
                    wrong |= slot(lag)[w] & ~header.changes[w];
                }
            }
        }
        return wrong == 0U && fits_last_header(header, index);
    }

    /// @req 5.3.3.1 5.3.3.2 Holds M_t against the last header, and <X_t> against the change
    /// vectors of its window when all of them are known or bounded.
    ///
    /// @param[in] header h_t, with its vectors.
    /// @param[in] mask M_t.
    /// @param[in] change D_t, or empty while it is unknown.
    /// @param[in] index t, or 16 when it is large or unknown.
    /// @return false when no compressor writes it after what is known.
    [[nodiscard]] bool allows_mask(const StreamHeader &header, ConstVectorView mask,
                                   ConstVectorView change, std::uint32_t index) const noexcept {
        // Positions outside <X_t> did not change since the last header when the window of V_t
        // reaches back to it: the mask still has the values that y_u gave there.
        if (last_lag_ != kNoHeader && last_level_ > 0U && last_lag_ - 1U <= header.level) {
            std::uint32_t wrong = 0U;
            for (std::size_t w = 0; w < mask.size(); ++w) {
                wrong |= memory_.changes[w] & ~header.changes[w] & ~(mask[w] ^ memory_.values[w]);
            }
            if (wrong != 0U) {
                return false;
            }
        }
        return change.size() == 0U || covered(header, change, index);
    }

    /// @req 4.2.1 4.2.2 4.2.3 5.3.3.1 Holds the mask and the input vector against those of t - 1,
    /// as far as they are known, and says what that shows of p_t.
    ///
    /// Equation 7: every change of the input is in M_t, and M_t has nothing new beside them.
    /// M_t without a change there was in M_(t-1) (p_t = 0, and then M_t holds all of M_(t-1)), or
    /// is B_(t-1) (p_t = 1). B_(t-1) holds the changes of the input since the last p: with p at
    /// t - k, those of lags 1 to k - 1. allows_flags() holds that k against c_t.
    ///
    /// @param[in] seen M_t, and M_(t-1), I_(t-1), I_t as far as they are known.
    /// @param[in] change D_t, or empty while it is unknown: with it, M_(t-1) is known from M_t.
    /// @param[in] index t, or 16 when it is large or unknown; at least 1.
    /// @param[out] flag what p_t may be and is (bit 0), and where the p before it can be if p_t
    ///             is 1.
    /// @return false when no flags p give this.
    [[nodiscard]] bool allows_update(const MaskUpdateSeen &seen, ConstVectorView change,
                                     std::uint32_t index, NewMaskFlags &flag) const noexcept {
        internal::assert_precondition(seen.previous_vector.size() == seen.vector.size());
        const bool delta_known = seen.vector.size() != 0U;
        const bool mask_kept = seen.previous_mask.size() != 0U;
        const bool mask_known = mask_kept || change.size() != 0U; // M_(t-1) = M_t XOR D_t
        std::uint32_t wrong = 0U;
        std::uint32_t dropped = 0U;     // positions that left the mask
        std::uint32_t unreachable = 0U; // positions that p_t = 1 cannot give
        for (std::size_t w = 0; w < seen.mask.size(); ++w) {
            const std::uint32_t mask = seen.mask[w];
            std::uint32_t before = 0U;
            if (mask_kept) {
                before = seen.previous_mask[w];
            } else if (mask_known) {
                before = mask ^ change[w];
            }
            dropped |= before & ~mask;
            if (delta_known) {
                const std::uint32_t delta = seen.vector[w] ^ seen.previous_vector[w];
                wrong |= delta & ~mask;
                if (mask_known) {
                    wrong |= mask & ~before & ~delta;
                    // B_(t-1) is within M_(t-1); what is kept of it goes with a kept M_(t-1).
                    const std::uint32_t build = mask_kept ? memory_.build[w] : before;
                    unreachable |= mask & ~delta & ~build;
                }
            }
        }
        std::uint32_t resets = delta_known ? possible_resets(seen, index) : kAnyReset;
        if (unreachable != 0U) {
            resets = 0U;
        }
        flag.may_be_set = resets != 0U ? 1U : 0U;
        flag.is_set = 0U;
        flag.resets = resets;
        if (dropped != 0U) {
            flag.is_set = 1U; // p_t = 1
        }
        return wrong == 0U && (dropped == 0U || resets != 0U);
    }

    /// @req 4.2 5.3.3.1 Holds X_t and c_t against what certainly happened within the window of
    /// V_t.
    ///
    /// A position leaves the mask only where p = 1; after it entered the mask, only when an
    /// earlier p = 1 had emptied it in B. So a position whose input changed within the window and
    /// is out of the mask at t needs two p there, and so does one whose mask changed twice and is
    /// now '0', or three times. The first also has its mask changed, so it is in X_t. What is not
    /// known only adds to the numbers.
    ///
    /// @param[in] header h_t, with its vectors.
    /// @param[in] change D_t, or empty while it is unknown.
    /// @param[in] mask M_t, or empty while it is unknown.
    /// @return false when no compressor writes h_t after what is known.
    [[nodiscard]] bool allows_window(const StreamHeader &header, ConstVectorView change,
                                     ConstVectorView mask) const noexcept {
        const unsigned reach = smaller(header.level, kHistoryRingSlots);
        std::uint32_t unsent = 0U; // positions that must be in <X_t> and are not
        std::uint32_t twice_set = 0U;
        for (std::size_t w = 0; w < header.values.size(); ++w) {
            std::uint32_t once = change.size() != 0U ? change[w] : 0U;
            std::uint32_t twice = 0U;
            std::uint32_t thrice = 0U;
            for (unsigned lag = 1U; lag <= reach; ++lag) {
                const std::uint32_t changes = has_lag(exact_, lag) ? slot(lag)[w] : 0U;
                thrice |= twice & changes;
                twice |= once & changes;
                once |= changes;
            }
            // Where k_t is sent, y_t has a '1' at positions where M_t has none.
            const std::uint32_t zeros = mask.size() != 0U ? ~mask[w] : header.values[w];
            const std::uint32_t moved = input_changed_within(w, header.level) & zeros;
            unsent |= moved & ~header.changes[w];
            twice_set |= moved | thrice | (twice & zeros);
        }
        const bool one_p_only = header.values_present && !header.new_mask_twice;
        return unsent == 0U && (!one_p_only || twice_set == 0U);
    }

    /// @req 5.3.3.1 Holds c_t against the flags p that are possible and certain (equation 20), and
    /// against the c of the earlier output vectors, and gives what is known of the flags
    /// afterwards. Where k_t is sent, a position left the mask within the window, so some p of the
    /// window is 1.
    ///
    /// @param[in] header h_t.
    /// @param[in] flag what allows_update() gave, or may_be_set = 1, is_set = 0 and resets = 0.
    /// @param[in] index t, or 16 when it is large or unknown.
    /// @param[out] flags the flags of all lags, for record().
    /// @return false when no flags give this.
    [[nodiscard]] bool allows_flags(const StreamHeader &header, const NewMaskFlags &flag,
                                    std::uint32_t index, NewMaskFlags &flags) const noexcept {
        flags.may_be_set = static_cast<CycleFlags>((flags_.may_be_set & ~1U) | flag.may_be_set);
        flags.is_set = static_cast<CycleFlags>(flags_.is_set | flag.is_set);
        flags.resets = 0U;
        flags.earlier = 0U;
        const std::uint8_t window = window_of(header, index);
        if (window != kNoWindow) {
            const std::uint32_t in = lags(0U, window);
            const std::uint32_t possible = flags.may_be_set & in;
            if (count(possible) == (header.new_mask_twice ? 2U : 1U)) {
                flags.is_set = static_cast<CycleFlags>(flags.is_set | possible);
            }
            if (!header.new_mask_twice && count(flags.is_set & in) == 1U) {
                flags.may_be_set = static_cast<CycleFlags>(flags.may_be_set & (~in | flags.is_set));
            }
        }
        const bool twice = header.new_mask_twice;
        if (flag.resets != 0U) {
            hold_resets(flag.resets, index, window, twice, flags);
        }
        return solvable(flags, window, twice);
    }

    /// Takes note of the current output vector, which was accepted.
    ///
    /// @param[in] header h_t.
    /// @param[in] change D_t, or empty while it is unknown.
    /// @param[in] seen as for allows_update(); its mask is empty when M_t was not obtained.
    /// @param[in] flags as allows_flags() gave them.
    /// @param[in] index t, or 16 when it is large or unknown.
    /// @param[in] before cycles that certainly came before t, up to 16.
    // NOLINTBEGIN(bugprone-easily-swappable-parameters): t and the cycles before it
    void record(const StreamHeader &header, ConstVectorView change, const MaskUpdateSeen &seen,
                const NewMaskFlags &flags, std::uint32_t index, std::uint32_t before) noexcept {
        // NOLINTEND(bugprone-easily-swappable-parameters)
        internal::assert_precondition(seen.previous_vector.size() == seen.vector.size());
        hold(change.size());
        hold(header.changes.size());
        hold(seen.mask.size());
        hold(seen.vector.size());
        record_changes(header, change, before);
        record_inputs(header, change, seen, index);
        if (seen.mask.size() != 0U) {
            record_build(seen, index == 0U || (flags.is_set & 1U) != 0U);
        }
        flags_ = flags;
        windows_[0] = window_of(header, index);
        if (windows_[0] != kNoWindow && header.new_mask_twice) {
            twice_windows_ = static_cast<CycleFlags>(twice_windows_ | 1U);
        }
        earlier_[0] = flags.earlier;
        last_lag_ = kNoHeader;
        if (header.changes.size() != 0U) {
            last_lag_ = 0U;
            last_level_ = header.level;
            last_twice_ = header.values_present && header.new_mask_twice;
            copy_vector(header.changes, subview(memory_.changes, 0U, header.changes.size()));
            copy_vector(header.values, subview(memory_.values, 0U, header.values.size()));
        }
    }

  private:
    static constexpr std::uint32_t kLags = kMaxEffectiveRobustness + 1U;
    static constexpr std::uint32_t kNoHeader = kLags;
    static constexpr CycleFlags kEveryLag = 0xFFFFU;
    /// In a set of the lags of the last p before t: 16 or more.
    static constexpr std::uint32_t kOldReset = 1U << kLags;
    static constexpr std::uint32_t kAnyReset = (kOldReset << 1U) - 2U; ///< lags 1 up

    static constexpr std::uint8_t kNoWindow = 0xFFU; ///< no c was sent at that lag

    /// @param[in] header h_t.
    /// @param[in] index t, or 16.
    /// @return the last lag of the window that c_t is about, or kNoWindow without c_t.
    [[nodiscard]] static std::uint8_t window_of(const StreamHeader &header,
                                                std::uint32_t index) noexcept {
        if (!header.values_present) {
            return kNoWindow;
        }
        return static_cast<std::uint8_t>(smaller(header.level, index));
    }

    /// If p_t is 1, the p before it is at one of the lags of `resets`, and there is none between.
    /// Takes over what that says of the flags: with p_t = 1, that there is none at the lags before
    /// the first of them that goes with everything else, and one at or before the last; without
    /// one that does, that p_t is 0.
    /// With k = t the p need not be there, B_0 = 0.
    ///
    /// @param[in] resets the lags 1 up, bit 16 for 16 or more.
    /// @param[in] index t, or 16.
    /// @param[in] window the window of c_t, or kNoWindow.
    /// @param[in] twice c_t is '1'.
    /// @param[in,out] flags the flags and `earlier`; contradictory afterwards when p_t must be 1
    ///                and cannot.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the values of one output vector
    void hold_resets(std::uint32_t resets, std::uint32_t index, std::uint8_t window, bool twice,
                     NewMaskFlags &flags) const noexcept {
        std::uint32_t first = 1U; // the lowest lag that goes with everything else
        while (first <= kLags && !goes_with(first, resets, index, window, twice, flags)) {
            ++first;
        }
        if (first > kLags) {
            flags.may_be_set = static_cast<CycleFlags>(flags.may_be_set & ~1U);
            return;
        }
        if ((flags.is_set & 1U) == 0U) {
            return;
        }
        std::uint32_t last = kLags; // the highest one
        while (last > first && !goes_with(last, resets, index, window, twice, flags)) {
            --last;
        }
        flags.may_be_set =
            static_cast<CycleFlags>(flags.may_be_set & ~lags(1U, smaller(first - 1U, kLags - 1U)));
        if (first == last && first < kLags && first != index) {
            flags.is_set = static_cast<CycleFlags>(flags.is_set | (1U << first));
        }
        if (last < kLags && last != index) {
            flags.earlier = static_cast<std::uint8_t>(last);
        }
    }

    /// @param[in] k a lag, 1 to 16.
    /// @param[in] resets, index, window, twice, flags as for hold_resets().
    /// @return whether p_t = 1 with the p before it at lag k (16: 16 or more) goes with the flags
    ///         that are known and with every c.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the values of one output vector
    [[nodiscard]] bool goes_with(std::uint32_t k, std::uint32_t resets, std::uint32_t index,
                                 std::uint8_t window, bool twice,
                                 const NewMaskFlags &flags) const noexcept {
        if (((resets >> k) & 1U) == 0U) {
            return false;
        }
        NewMaskFlags with = flags;
        with.is_set = static_cast<CycleFlags>(with.is_set | 1U);
        with.may_be_set =
            static_cast<CycleFlags>(with.may_be_set & ~lags(1U, smaller(k - 1U, kLags - 1U)));
        if (k < kLags && k != index) {
            with.is_set = static_cast<CycleFlags>(with.is_set | (1U << k));
        }
        return solvable(with, window, twice);
    }

    /// Raises a bound to at least a value.
    ///
    /// @param[in,out] bound the bound.
    /// @param[in] value the value.
    /// @param[in,out] raised set when the bound changed.
    static void raise(std::int32_t &bound, std::int32_t value, bool &raised) noexcept {
        if (bound < value) {
            bound = value;
            raised = true;
        }
    }

    /// Whether some flags p of the lags 0 to 15 meet what is known of them and every c (see the
    /// top of the file). Longest paths from all the P at 0: without a contradiction they settle
    /// within as many rounds as there are P.
    ///
    /// @param[in] flags the flags that may be and are '1'.
    /// @param[in] window the window of c_t, or kNoWindow.
    /// @param[in] twice c_t is '1'.
    /// @return whether there are such flags.
    [[nodiscard]] bool solvable(const NewMaskFlags &flags, std::uint8_t window,
                                bool twice) const noexcept {
        std::int32_t sum[kLags + 1U] = {}; // at least the P_i
        for (std::uint32_t round = 0U; round <= kLags + 1U; ++round) {
            bool raised = false;
            // From the oldest lag on: most bounds carry over from older to newer lags.
            for (std::uint32_t lag = kLags; lag-- > 0U;) {
                const std::int32_t least = has_lag(flags.is_set, lag) ? 1 : 0;
                const std::int32_t most = has_lag(flags.may_be_set, lag) ? 1 : 0;
                raise(sum[lag], sum[lag + 1U] + least, raised);
                raise(sum[lag + 1U], sum[lag] - most, raised);
                // A p before the one at this lag: what the mask showed.
                const std::uint32_t reach = lag == 0U ? 0U : earlier_[lag];
                if (reach != 0U && lag + reach < kLags) {
                    raise(sum[lag + 1U], sum[lag + reach + 1U] + 1, raised);
                }
                const std::uint8_t last = lag == 0U ? window : windows_[lag];
                if (last == kNoWindow) {
                    continue;
                }
                const std::uint32_t end = lag + last + 1U; // beyond the window
                const bool two = lag == 0U ? twice : has_lag(twice_windows_, lag);
                if (!two) {
                    const std::uint32_t cut = end < kLags ? end : kLags;
                    raise(sum[cut], sum[lag] - 1, raised);
                } else if (end <= kLags) { // else one of the two may be beyond lag 15
                    raise(sum[lag], sum[end] + 2, raised);
                }
            }
            if (!raised) {
                return true;
            }
        }
        return false;
    }

    /// Takes note of how many words of the views hold something: word_count(F) once F is known.
    ///
    /// @param[in] words the words that are about to be written; at most W.
    void hold(std::size_t words) noexcept { used_ = words > used_ ? words : used_; }

    /// @return the smaller of two numbers.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): either order gives the same
    [[nodiscard]] static unsigned smaller(unsigned a, unsigned b) noexcept { return a < b ? a : b; }

    /// @param[in] first the first lag.
    /// @param[in] last the last one, at most 15; below `first` for none.
    /// @return the bits of those lags.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a range
    [[nodiscard]] static std::uint32_t lags(unsigned first, unsigned last) noexcept {
        if (first > last) {
            return 0U;
        }
        return ((2U << last) - 1U) & ~((1U << first) - 1U);
    }

    /// @param[in] flags a register.
    /// @param[in] lag below 32.
    /// @return whether the bit of that lag is set.
    [[nodiscard]] static bool has_lag(CycleFlags flags, unsigned lag) noexcept {
        return ((std::uint32_t{flags} >> lag) & 1U) != 0U;
    }

    /// @param[in] bits a value of up to 16 bits.
    /// @return how many of them are '1'.
    [[nodiscard]] static unsigned count(std::uint32_t bits) noexcept {
        unsigned number = 0U;
        for (unsigned lag = 0U; lag < kLags; ++lag) {
            number += (bits >> lag) & 1U;
        }
        return number;
    }

    /// @param[in] plane 0 to kHistoryLagPlanes - 1.
    /// @param[in] w the number of a word.
    /// @return that word of the lags.
    [[nodiscard]] std::uint32_t &lag_word(unsigned plane, std::size_t w) const noexcept {
        return memory_.input_lags[plane * words_ + w];
    }

    /// @param[in] w the number of a word.
    /// @return the positions of that word of which a change of the input is known.
    [[nodiscard]] std::uint32_t input_changed(std::size_t w) const noexcept {
        std::uint32_t any = 0U;
        for (unsigned plane = 0U; plane < kHistoryLagPlanes; ++plane) {
            any |= lag_word(plane, w);
        }
        return any;
    }

    /// @param[in] w the number of a word.
    /// @param[in] last the largest lag, at most 15.
    /// @return the positions of that word of which the input is known to have changed at one of
    ///         the lags 1 to `last` before t.
    [[nodiscard]] std::uint32_t input_changed_within(std::size_t w, unsigned last) const noexcept {
        std::uint32_t above = 0U;
        std::uint32_t equal = 0xFFFFFFFFU;
        for (unsigned plane = kHistoryLagPlanes; plane-- > 0U;) {
            const std::uint32_t lag = lag_word(plane, w);
            const std::uint32_t bound = ((last >> plane) & 1U) != 0U ? 0xFFFFFFFFU : 0U;
            above |= equal & lag & ~bound;
            equal &= ~(lag ^ bound);
        }
        return input_changed(w) & ~above;
    }

    /// @param[in] w the number of a word.
    /// @param[in] among positions of that word of which a change is known; at least one.
    /// @return the lowest lag of their last known changes, 1 to 15.
    [[nodiscard]] std::uint32_t lowest_lag(std::size_t w, std::uint32_t among) const noexcept {
        std::uint32_t lag = 0U;
        for (unsigned plane = kHistoryLagPlanes; plane-- > 0U;) {
            const std::uint32_t without = among & ~lag_word(plane, w);
            if (without != 0U) {
                among = without;
            } else {
                lag |= 1U << plane;
            }
        }
        return lag;
    }

    /// @param[in] w the number of a word.
    /// @param[in] among positions of that word of which a change is known; at least one.
    /// @return the highest lag of their last known changes, 1 to 15.
    [[nodiscard]] std::uint32_t highest_lag(std::size_t w, std::uint32_t among) const noexcept {
        std::uint32_t lag = 0U;
        for (unsigned plane = kHistoryLagPlanes; plane-- > 0U;) {
            const std::uint32_t with = among & lag_word(plane, w);
            if (with != 0U) {
                among = with;
                lag |= 1U << plane;
            }
        }
        return lag;
    }

    /// Makes every known change of the input older; beyond lag 15 it is forgotten.
    ///
    /// @param[in] cycles 1 to 15.
    void age_input_lags(std::uint32_t cycles) noexcept {
        for (std::size_t w = 0; w < used_; ++w) {
            const std::uint32_t known = input_changed(w);
            std::uint32_t carry = 0U;
            for (unsigned plane = 0U; plane < kHistoryLagPlanes; ++plane) {
                const std::uint32_t old = lag_word(plane, w);
                const std::uint32_t add = ((cycles >> plane) & 1U) != 0U ? known : 0U;
                lag_word(plane, w) = old ^ add ^ carry;
                carry = (old & add) | (carry & (old | add));
            }
            for (unsigned plane = 0U; plane < kHistoryLagPlanes; ++plane) {
                lag_word(plane, w) &= ~carry;
            }
        }
    }

    /// The lags at which the last p before t can be, so that B_(t-1) is M_t without the changes
    /// of the input at t, as far as the changes of the earlier cycles are known.
    ///
    /// @param[in] seen M_t, I_(t-1) and I_t.
    /// @param[in] index t, or 16.
    /// @return bits 1 to 15 for those lags, and kOldReset for an older one.
    [[nodiscard]] std::uint32_t possible_resets(const MaskUpdateSeen &seen,
                                                std::uint32_t index) const noexcept {
        std::uint32_t resets = flags_.may_be_set & lags(1U, kMaxEffectiveRobustness);
        const std::uint32_t certain = flags_.is_set & lags(1U, kMaxEffectiveRobustness);
        if (index < kLags) {
            resets = (resets & lags(1U, index)) | (lags(index, index) & kAnyReset); // B_0 = 0
        } else {
            resets |= kOldReset;
        }
        if (certain != 0U) {
            resets &= (certain ^ (certain - 1U)); // none before the last certain p
        }
        // With the p at lag k, B_(t-1) holds what changed at lags 1 to k - 1: no position that is
        // not in M_t, and every one that is in M_t without a change at t. So k is at most the
        // lowest lag of a change outside M_t, and above the highest lag of the last changes of
        // the other positions, where every change of these cycles is known.
        std::uint32_t most = kLags;
        std::uint32_t least = 1U;
        bool unchanged = false; // a position of B_(t-1) of which no change is known
        for (std::size_t w = 0; w < seen.mask.size(); ++w) {
            const std::uint32_t mask = seen.mask[w];
            const std::uint32_t held = mask & ~(seen.vector[w] ^ seen.previous_vector[w]);
            const std::uint32_t changed = input_changed(w);
            const std::uint32_t outside = changed & ~mask;
            if (outside != 0U) {
                most = smaller(most, lowest_lag(w, outside));
            }
            if ((held & changed) != 0U) {
                const std::uint32_t above = highest_lag(w, held & changed) + 1U;
                least = above > least ? above : least;
            }
            unchanged = unchanged || (held & ~changed) != 0U;
        }
        // Every change is known of the lags 1 to inputs_known_; an old p, at a lag of 16 or more,
        // leaves cycles of which nothing is known.
        const std::uint32_t complete = smaller(inputs_known_, kMaxEffectiveRobustness) + 1U;
        const std::uint32_t last = smaller(complete, kLags - 1U); // lags that need every position
        for (std::uint32_t k = 1U; k <= kLags; ++k) {
            const bool short_of_one = k <= last && (unchanged || k < least);
            if (k > most || short_of_one) {
                resets &= ~(1U << k);
            }
        }
        return resets;
    }

    /// Takes note of the changes of the mask that h_t and D_t show.
    ///
    /// @param[in] header h_t.
    /// @param[in] change D_t, or empty.
    /// @param[in] before cycles that certainly came before t, up to 16.
    void record_changes(const StreamHeader &header, ConstVectorView change,
                        std::uint32_t before) noexcept {
        const unsigned level = header.level;
        if (change.size() != 0U) {
            copy_vector(change, subview(slot(0U), 0U, change.size()));
            exact_ = static_cast<CycleFlags>(exact_ | 1U);
            note(internal::has_one(change), 0U);
        } else if (level == 0U) {
            note(header.any_change, 0U); // X_t = D_t
        }
        // The window of V_t: of what certainly is a cycle of the stream, D is zero when X_t = 0;
        // beyond 7 cycles back it is zero in any case; and just before it, when V_t < min(t, 15),
        // it is not.
        if (!header.any_change) {
            quiet_ = static_cast<CycleFlags>(quiet_ | lags(0U, smaller(level, before)));
        }
        quiet_ = static_cast<CycleFlags>(quiet_ | lags(kHistoryRingSlots + 1U, level));
        if (level < kMaxEffectiveRobustness && level < before) {
            note(true, level + 1U);
        }
    }

    /// Takes note of the changes of the input that are known at t: those that the two vectors
    /// show, and where a position entered the mask (equations 7 and 8).
    ///
    /// @param[in] header h_t: without M_t, y_t still says where the mask is '1' in <X_t>.
    /// @param[in] change D_t, or empty.
    /// @param[in] seen M_t, I_(t-1) and I_t as far as they are known.
    /// @param[in] index t, or 16.
    void record_inputs(const StreamHeader &header, ConstVectorView change,
                       const MaskUpdateSeen &seen, std::uint32_t index) noexcept {
        const bool delta_known = seen.vector.size() != 0U;
        age_input_lags(1U);
        for (std::size_t w = 0; w < used_; ++w) {
            std::uint32_t delta = 0U;
            if (delta_known) { // used_ is word_count(F), as every known vector is
                delta = seen.vector[w] ^ seen.previous_vector[w];
            }
            if (w < change.size()) {
                // A position of D_t that is '1' in M_t was '0': the input changed there.
                if (w < seen.mask.size()) {
                    delta |= change[w] & seen.mask[w];
                } else if (header.level > 0U) { // D_t is known only with F, as y_t is
                    delta |= change[w] & header.changes[w] & ~header.values[w];
                }
            }
            lag_word(0U, w) |= delta; // lag 1, seen from the next output vector
            for (unsigned plane = 1U; plane < kHistoryLagPlanes; ++plane) {
                lag_word(plane, w) &= ~delta;
            }
        }
        if (index == 0U) {
            inputs_known_ = kLags; // nothing changed before the first input vector
        } else if (delta_known) {
            inputs_known_ = smaller(inputs_known_ + 1U, kLags);
        } else {
            inputs_known_ = 0U;
        }
    }

    /// @req 4.2.1 Takes note of B_t, when M_t was obtained.
    ///
    /// @param[in] seen as for allows_update().
    /// @param[in] zero whether B_t = 0: t = 0, or p_t is 1.
    void record_build(const MaskUpdateSeen &seen, bool zero) noexcept {
        const bool grows = seen.previous_mask.size() != 0U && seen.vector.size() != 0U;
        for (std::size_t w = 0; w < seen.mask.size(); ++w) {
            std::uint32_t build = seen.mask[w]; // B_t never has a '1' that M_t has not
            if (zero) {
                build = 0U;
            } else if (grows) {
                build = memory_.build[w] | (seen.vector[w] ^ seen.previous_vector[w]);
            }
            memory_.build[w] = build;
        }
    }

    /// Takes note of whether the change vector of a lag is zero.
    ///
    /// @param[in] nonzero whether it has a '1'.
    /// @param[in] lag 0 to 15.
    void note(bool nonzero, unsigned lag) noexcept {
        CycleFlags &flags = nonzero ? loud_ : quiet_;
        flags = static_cast<CycleFlags>(flags | (1U << lag));
    }

    /// @param[in] lag 0 to 7; lags 0 and 7 share a slot, which holds lag 7 until record().
    /// @return the slot of the ring for that lag.
    [[nodiscard]] VectorView slot(unsigned lag) const noexcept {
        const std::uint32_t index =
            (head_ + kHistoryRingSlots - lag % kHistoryRingSlots) % kHistoryRingSlots;
        return subview(memory_.change_ring, index * words_, words_);
    }

    /// What is known of D_(t-lag) as an upper bound.
    enum class Bound : std::uint8_t { Zero, Exact, LastHeader, Unknown };

    /// @param[in] lag at least 1.
    /// @param[in] index t, or 16.
    /// @return how D_(t-lag) is bounded without the header of t.
    [[nodiscard]] Bound bound_of(unsigned lag, std::uint32_t index) const noexcept {
        // D_0 = 0, and nothing changed before it.
        if ((index < kLags && lag >= index) || (lag < kLags && has_lag(quiet_, lag))) {
            return Bound::Zero;
        }
        if (lag <= kHistoryRingSlots && has_lag(exact_, lag)) {
            return Bound::Exact;
        }
        const bool in_last =
            last_lag_ != kNoHeader && lag >= last_lag_ && lag - last_lag_ <= last_level_;
        return in_last ? Bound::LastHeader : Bound::Unknown;
    }

    /// Equation 16: <X_t> is the OR of the D of lags 0 to V_t, and those beyond 7 are zero.
    ///
    /// @param[in] header h_t.
    /// @param[in] change D_t.
    /// @param[in] index t, or 16.
    /// @return false when <X_t> has a '1' that none of them can have.
    [[nodiscard]] bool covered(const StreamHeader &header, ConstVectorView change,
                               std::uint32_t index) const noexcept {
        const unsigned reach = smaller(header.level, kHistoryRingSlots);
        std::uint32_t wrong = 0U;
        for (std::size_t w = 0; w < change.size(); ++w) {
            std::uint32_t all = change[w];
            for (unsigned lag = 1U; lag <= reach; ++lag) {
                const Bound bound = bound_of(lag, index);
                if (bound == Bound::Unknown) {
                    return true;
                }
                if (bound == Bound::Exact) {
                    all |= slot(lag)[w];
                } else if (bound == Bound::LastHeader) {
                    all |= memory_.changes[w];
                }
            }
            wrong |= header.changes[w] & ~all;
        }
        return wrong == 0U;
    }

    /// @param[in] header h_t.
    /// @param[in] index t, or 16.
    /// @return false when the last header and this one cannot both be right.
    [[nodiscard]] bool fits_last_header(const StreamHeader &header,
                                        std::uint32_t index) const noexcept {
        if (last_lag_ == kNoHeader) {
            return true;
        }
        std::uint32_t wrong = 0U;
        // The window of u lies within that of t: <X_u> is within <X_t>, and two p in the window
        // of u are two p in the window of t.
        if (header.level >= last_level_ + last_lag_) {
            if (last_twice_ && header.values_present && !header.new_mask_twice) {
                return false;
            }
            for (std::size_t w = 0; w < header.changes.size(); ++w) {
                wrong |= memory_.changes[w] & ~header.changes[w];
            }
        }
        // Every '1' of <X_u> is in a D of the window of u, which h_t may rule out.
        for (std::size_t w = 0; w < header.changes.size(); ++w) {
            std::uint32_t all = 0U;
            bool bounded = true;
            for (unsigned lag = last_lag_; lag <= last_lag_ + last_level_; ++lag) {
                const Bound bound = bound_of(lag, index);
                if (bound == Bound::Exact) {
                    all |= slot(lag)[w];
                } else if (bound != Bound::Zero) {
                    if (lag <= header.level) {
                        all |= header.changes[w];
                    } else {
                        bounded = false;
                    }
                }
            }
            if (bounded) {
                wrong |= memory_.changes[w] & ~all;
            }
        }
        return wrong == 0U;
    }

    HistoryMemory memory_;
    std::size_t words_ = 0U;           ///< words of one slot of the ring
    std::size_t used_ = 0U;            ///< words of each vector that hold something
    std::uint32_t head_ = 0U;          ///< slot of lag 0
    std::uint32_t last_lag_ = 16U;     ///< lag of the last header, 16 for none
    unsigned last_level_ = 0U;         ///< V_u
    bool last_twice_ = false;          ///< c_u is '1'
    CycleFlags quiet_ = 0U;            ///< D_(t-i) is zero
    CycleFlags loud_ = 0U;             ///< D_(t-i) is not zero
    CycleFlags exact_ = 0U;            ///< D_(t-i) is in the ring
    NewMaskFlags flags_;               ///< what is known of p_(t-i)
    std::uint8_t windows_[kLags] = {}; ///< by lag: the window of c, or kNoWindow
    CycleFlags twice_windows_ = 0U;    ///< c_(t-i) is '1', where windows_ has a window
    std::uint8_t earlier_[kLags] = {}; ///< by lag: a p is 1 to this many lags further, or 0
    unsigned inputs_known_ = 0U;       ///< lags 1 up of which every change of the input is known
};

} // namespace ccsds124

#endif // CCSDS124X0B1_CORE_STREAM_HISTORY_HPP
