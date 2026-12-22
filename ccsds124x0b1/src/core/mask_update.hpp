// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CORE_MASK_UPDATE_HPP
#define CCSDS124X0B1_CORE_MASK_UPDATE_HPP

// Hardware-ready core (C++17). The mask update stage (4.2): the build vector B_t (equation 6), the
// mask M_t (equation 7) and the change vector D_t (equation 8). A 1 in the mask marks an
// unpredictable position.
//
// The three are updated word by word in one pass. For t > 0, with the change of the input
// delta = I_t XOR I_(t-1):
//   M_t = delta OR (B_(t-1) when p_t = 1, else M_(t-1))
//   B_t = 0 when p_t = 1, else delta OR B_(t-1)
//   D_t = M_t XOR M_(t-1)
// For t = 0: B_0 = 0, D_0 = 0 and M_0 is the initial mask of the user, whatever p_0 is.

#include <ccsds124x0b1/core/bit_vector.hpp>
#include <ccsds124x0b1/core/contracts.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds124 {

/// One word of the new mask, build and change vectors.
struct MaskWords {
    std::uint32_t mask = 0U;   ///< a word of M_t
    std::uint32_t build = 0U;  ///< a word of B_t
    std::uint32_t change = 0U; ///< a word of D_t
};

/// The same word of the vectors that the update reads, at time t > 0.
struct MaskWordInputs {
    std::uint32_t input = 0U;          ///< of I_t
    std::uint32_t previous_input = 0U; ///< of I_(t-1)
    std::uint32_t mask = 0U;           ///< of M_(t-1)
    std::uint32_t build = 0U;          ///< of B_(t-1)
};

/// @req 4.2.1 4.2.2 4.2.3 One word of the update at t > 0, equations 6 to 8.
///
/// @param[in] in the words that are read.
/// @param[in] new_mask p_t.
/// @return the words of M_t, B_t and D_t.
[[nodiscard]] constexpr MaskWords update_mask_word(const MaskWordInputs &in,
                                                   bool new_mask) noexcept {
    const std::uint32_t delta = in.input ^ in.previous_input;
    MaskWords out;
    // Equation 7 takes the build vector of t-1, before equation 6 resets it.
    out.mask = delta | (new_mask ? in.build : in.mask);
    out.build = new_mask ? 0U : delta | in.build;
    out.change = out.mask ^ in.mask;
    return out;
}

/// The state of the stage, in memory of the caller: one vector each.
struct MaskState {
    VectorView previous_input; ///< I_(t-1)
    VectorView mask;           ///< M_(t-1), after the update M_t
    VectorView build;          ///< B_(t-1), after the update B_t
};

/// @req 4.2.1 4.2.3 The first cycle, t = 0: B_0 = 0 and D_0 = 0. The mask of the state already
/// holds M_0 (3.3.1) and stays.
///
/// @param[in] input I_0, as many words as each vector of the state.
/// @param[in,out] state the state; I_0 is kept for the next cycle.
/// @param[out] change D_0.
inline void start_mask(ConstVectorView input, const MaskState &state, VectorView change) noexcept {
    copy_vector(input, state.previous_input);
    clear_vector(state.build);
    clear_vector(change);
}

/// @req 4.2.1 4.2.2 4.2.3 A cycle with t > 0.
///
/// @param[in] input I_t, as many words as each vector of the state.
/// @param[in] new_mask p_t.
/// @param[in,out] state the state, moved from t-1 to t.
/// @param[out] change D_t.
/// @return whether D_t has a '1'.
[[nodiscard]] inline bool update_mask(ConstVectorView input, bool new_mask, const MaskState &state,
                                      VectorView change) noexcept {
    internal::assert_precondition(input.size() == state.previous_input.size());
    internal::assert_precondition(input.size() == state.mask.size());
    internal::assert_precondition(input.size() == state.build.size());
    internal::assert_precondition(input.size() == change.size());
    std::uint32_t any_change = 0U;
    for (std::size_t w = 0; w < input.size(); ++w) {
        MaskWordInputs in;
        in.input = input[w];
        in.previous_input = state.previous_input[w];
        in.mask = state.mask[w];
        in.build = state.build[w];
        const MaskWords out = update_mask_word(in, new_mask);
        state.previous_input[w] = in.input;
        state.mask[w] = out.mask;
        state.build[w] = out.build;
        change[w] = out.change;
        any_change |= out.change;
    }
    return any_change != 0U;
}

} // namespace ccsds124

#endif // CCSDS124X0B1_CORE_MASK_UPDATE_HPP
