// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CORE_ENCODER_HPP
#define CCSDS124X0B1_CORE_ENCODER_HPP

// Hardware-ready core (C++17). The compressor: for each input vector I_t one cycle, made of the
// mask update (4.2, mask_update.hpp) and the encoding step (5.3), which writes the output vector
//   o_t = h_t || q_t || u_t                                             (equation 12)
//
//   h_t = RLE(X_t) || BIT_4(V_t) || e_t || k_t || c_t || d_t            (equation 15)
//   q_t = nothing | '1' || RLE(<M_t XOR (M_t<<)>) | '0'                 (equation 21)
//   u_t = BE(I_t, mask) | '1' || COUNT(F) || I_t | '0' || BE(I_t, mask) (equation 22)
//
// The encoder object holds the registers; the vectors are in memory of the caller (EncoderMemory,
// 12 words per 32 bits of F). o_t goes to a bit sink bit by bit in stream order, with nothing
// before or after it: how output vectors are delimited is not part of the standard (2.2).

#include <ccsds124x0b1/core/bit_extract.hpp>
#include <ccsds124x0b1/core/bit_vector.hpp>
#include <ccsds124x0b1/core/change_history.hpp>
#include <ccsds124x0b1/core/contracts.hpp>
#include <ccsds124x0b1/core/counter_code.hpp>
#include <ccsds124x0b1/core/limits.hpp>
#include <ccsds124x0b1/core/mask_transform.hpp>
#include <ccsds124x0b1/core/mask_update.hpp>
#include <ccsds124x0b1/core/params.hpp>
#include <ccsds124x0b1/core/run_length.hpp>
#include <ccsds124x0b1/core/status.hpp>
#include <ccsds124x0b1/core/stream_interface.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds124 {

/// The vectors of an encoder, in memory of the caller. W is word_count(F). The contents need no
/// initialization. The views must not overlap.
struct EncoderMemory {
    VectorView previous_input; ///< W words: I_(t-1)
    VectorView mask;           ///< W words: M_t
    VectorView build;          ///< W words: B_t
    VectorView change_ring;    ///< 8 W words: the last 8 change vectors
    VectorView window;         ///< W words: work space of a cycle
};

namespace internal {
/// Vectors of an EncoderMemory, the ring counted as kChangeRingSlots.
inline constexpr std::uint32_t kEncoderVectors = kChangeRingSlots + 4U;
} // namespace internal

/// @param[in] length F, 1 to kMaxVectorLength.
/// @return the words of all the vectors of an EncoderMemory.
[[nodiscard]] constexpr std::size_t encoder_memory_words(std::uint32_t length) noexcept {
    return std::size_t{internal::kEncoderVectors} * word_count(length);
}

/// Cuts one block of memory into the vectors of an encoder.
///
/// @param[in] block at least encoder_memory_words(length) words.
/// @param[in] length F, 1 to kMaxVectorLength.
/// @return the views.
[[nodiscard]] inline EncoderMemory make_encoder_memory(VectorView block,
                                                       std::uint32_t length) noexcept {
    const std::size_t words = word_count(length);
    EncoderMemory memory;
    memory.previous_input = subview(block, 0U, words);
    memory.mask = subview(block, words, words);
    memory.build = subview(block, 2U * words, words);
    memory.window = subview(block, 3U * words, words);
    memory.change_ring = subview(block, 4U * words, std::size_t{kChangeRingSlots} * words);
    return memory;
}

/// An upper bound on the bits of one output vector, for sizing an output buffer. It is not in the
/// standard; the derivation is in doc/architecture.md, section 4. It is 13 + c + F + 17 n + 3 m
/// with c the length of COUNT(F), n = floor(F / 2) and m = F mod 2.
///
/// @param[in] length F, 1 to kMaxVectorLength.
/// @return the bound in bits.
[[nodiscard]] constexpr std::uint32_t max_packet_bits(std::uint32_t length) noexcept {
    return 13U + count_codeword(length).length + length + 17U * (length / 2U) + 3U * (length % 2U);
}

/// The single values of the encoding step of one cycle (5.3.2, 5.3.3.1).
struct CycleValues {
    unsigned effective_robustness = 0U; ///< V_t
    bool values_flag_present = false;   ///< e_t is not empty: V_t > 0 and X_t != 0
    bool values_present = false;        ///< e_t is '1', and k_t = y_t and c_t are sent
    bool new_mask_twice = false;        ///< c_t is '1'; only with values_present
    bool no_flags = false;              ///< d_t: f_t and r_t are both 0
};

/// Compressor of one stream.
class Encoder {
  public:
    /// @req 3.2 3.3.1 Starts a stream: the next input vector is I_0.
    ///
    /// @param[in] length F.
    /// @param[in] initial_mask M_0, a vector of F bits (see bit_vector.hpp): word_count(F) words
    ///            with zeros above bit F-1. Not looked at when F is refused. It is copied.
    /// @param[in] memory the vectors of the encoder, at least as large as EncoderMemory says; they
    ///            must outlive the encoder and not hold initial_mask.
    /// @return Status::Ok; Status::InvalidParameter for F outside 1 to 2^16 - 1; or
    ///         Status::InsufficientMemory. With a refusal the encoder is as before the call.
    [[nodiscard]] Status init(std::uint32_t length, ConstVectorView initial_mask,
                              const EncoderMemory &memory) noexcept {
        const Status status = validate_vector_length(length);
        if (status != Status::Ok) {
            return status;
        }
        if (!memory_is_enough(length, memory)) {
            return Status::InsufficientMemory;
        }
        internal::assert_is_vector(initial_mask, length);
        const std::size_t words = word_count(length);
        length_ = length;
        state_.previous_input = subview(memory.previous_input, 0U, words);
        state_.mask = subview(memory.mask, 0U, words);
        state_.build = subview(memory.build, 0U, words);
        window_ = subview(memory.window, 0U, words);
        history_.init(subview(memory.change_ring, 0U, std::size_t{kChangeRingSlots} * words));
        copy_vector(initial_mask, state_.mask);
        first_ = true;
        return Status::Ok;
    }

    /// @req 5.3.1 One cycle: updates the mask with I_t and writes o_t. No input is held back: o_t
    /// is complete when the call returns (2.1).
    ///
    /// @param[in] params R_t, p_t, f_t and r_t.
    /// @param[in] input I_t: word_count(F) words with zeros above bit F-1. It must not be one of
    ///            the vectors of the memory.
    /// @param[in,out] sink receives o_t, at most max_packet_bits(F) bits
    ///                (core/stream_interface.hpp). When it overflows, the cycle still counts.
    /// @return Status::Ok, or Status::InvalidParameter, with which nothing is written and the
    ///         encoder is as before the call.
    template <typename Sink>
    [[nodiscard]] Status encode(const CycleParams &params, ConstVectorView input,
                                Sink &sink) noexcept {
        static_assert(is_bit_sink<Sink>::value, "Encoder needs a bit sink");
        internal::assert_precondition(length_ != 0U); // init() succeeded
        internal::assert_is_vector(input, length_);
        const Status status = validate_cycle_params(params, history_.cycle());
        if (status != Status::Ok) {
            return status;
        }
        const CycleValues values = update(params, input);
        write_h(values, sink);
        write_q(params, values, sink);
        write_u(params, values, input, sink);
        history_.advance();
        return Status::Ok;
    }

  private:
    /// @param[in] length F, 1 to kMaxVectorLength.
    /// @param[in] memory the views.
    /// @return whether every view is large enough.
    [[nodiscard]] static bool memory_is_enough(std::uint32_t length,
                                               const EncoderMemory &memory) noexcept {
        const std::size_t words = word_count(length);
        return memory.previous_input.size() >= words && memory.mask.size() >= words &&
               memory.build.size() >= words && memory.window.size() >= words &&
               memory.change_ring.size() >= std::size_t{kChangeRingSlots} * words;
    }

    /// @req 4.2 5.3.2.1 5.3.2.2 5.3.3.1 The mask update of the cycle and the single values of its
    /// encoding step. Leaves <X_t> in the window.
    ///
    /// @param[in] params the parameters of the cycle, already checked.
    /// @param[in] input I_t.
    /// @return V_t, d_t and what equations 18 to 20 say about e_t, k_t and c_t.
    [[nodiscard]] CycleValues update(const CycleParams &params, ConstVectorView input) noexcept {
        bool changed = false;
        if (first_) {
            start_mask(input, state_, history_.current_change());
            first_ = false;
        } else {
            changed = update_mask(input, params.new_mask, state_, history_.current_change());
        }
        history_.record(changed, params.new_mask);
        history_.window_changes(params.robustness, window_);

        std::uint32_t any_change = 0U;      // X_t has a '1'
        std::uint32_t any_predictable = 0U; // y_t has a '1' (equation 17)
        for (std::size_t w = 0; w < window_.size(); ++w) {
            any_change |= window_[w];
            any_predictable |= window_[w] & ~state_.mask[w];
        }

        CycleValues values;
        values.no_flags = !params.send_mask && !params.uncompressed; // equation 13
        values.effective_robustness = history_.effective_level(params.robustness);
        // Equations 18 to 20.
        values.values_flag_present = values.effective_robustness > 0U && any_change != 0U;
        values.values_present = values.values_flag_present && any_predictable != 0U;
        values.new_mask_twice =
            values.values_present && history_.new_mask_twice(values.effective_robustness);
        return values;
    }

    /// @req 5.3.3.1 Writes h_t, equation 15, from <X_t> in the window.
    ///
    /// @param[in] values the single values of the cycle.
    /// @param[in,out] sink the stream.
    template <typename Sink> void write_h(const CycleValues &values, Sink &sink) const noexcept {
        write_reversed_run_length(read_only(window_), sink); // RLE(X_t), equation 16
        sink.write_bits(values.effective_robustness, kEffectiveRobustnessBits);
        if (values.values_flag_present) {
            sink.write_bits(static_cast<std::uint32_t>(values.values_present), 1U); // e_t
        }
        if (values.values_present) {
            // k_t = y_t = BE(<~M_t>, X_t), equations 17 and 19.
            write_reversed_bit_extract(read_only(state_.mask), read_only(window_), true, sink);
            sink.write_bits(static_cast<std::uint32_t>(values.new_mask_twice), 1U); // c_t
        }
        sink.write_bits(static_cast<std::uint32_t>(values.no_flags), 1U); // d_t
    }

    /// @req 5.3.3.2 Writes q_t, equation 21.
    ///
    /// @param[in] params the parameters of the cycle.
    /// @param[in] values the single values of the cycle.
    /// @param[in,out] sink the stream.
    template <typename Sink>
    void write_q(const CycleParams &params, const CycleValues &values, Sink &sink) const noexcept {
        if (values.no_flags) {
            return;
        }
        sink.write_bits(static_cast<std::uint32_t>(params.send_mask), 1U);
        if (!params.send_mask) {
            return;
        }
        RunLengthWriter runs; // RLE(<M_t XOR (M_t<<)>), one word at a time
        std::uint32_t below = 0U;
        for (std::uint32_t w = 0U; w < state_.mask.size(); ++w) {
            const std::uint32_t word = state_.mask[w];
            runs.put_word(mask_transform_word(word, below, word_mask(length_, w)), sink);
            below = word;
        }
        runs.finish(sink);
    }

    /// @req 5.3.3.3 Writes u_t, equation 22. The window, which holds <X_t>, is overwritten.
    ///
    /// @param[in] params the parameters of the cycle.
    /// @param[in] values the single values of the cycle.
    /// @param[in] input I_t.
    /// @param[in,out] sink the stream.
    template <typename Sink>
    void write_u(const CycleParams &params, const CycleValues &values, ConstVectorView input,
                 Sink &sink) noexcept {
        if (!values.no_flags) {
            sink.write_bits(static_cast<std::uint32_t>(params.uncompressed), 1U);
        }
        if (params.uncompressed) {
            write_count(length_, sink);
            write_vector(input, sink);
            return;
        }
        if (values.new_mask_twice) {
            for (std::size_t w = 0; w < window_.size(); ++w) {
                window_[w] |= state_.mask[w]; // <X_t> OR M_t
            }
            write_bit_extract(input, read_only(window_), sink);
        } else {
            write_bit_extract(input, read_only(state_.mask), sink);
        }
    }

    /// @req 1.6.1 5.3.3.3 Writes an F-bit vector as it is: bit F-1 first.
    ///
    /// @param[in] vector word_count(F) words.
    /// @param[in,out] sink the stream.
    template <typename Sink> void write_vector(ConstVectorView vector, Sink &sink) const noexcept {
        std::size_t w = vector.size() - 1U;
        sink.write_bits(vector[w], top_word_bits(length_));
        while (w != 0U) {
            --w;
            sink.write_bits(vector[w], kVectorWordBits);
        }
    }

    std::uint32_t length_ = 0U; ///< F; 0 before a successful init
    bool first_ = true;         ///< the next cycle is t = 0
    MaskState state_;           ///< I_(t-1), M, B
    VectorView window_;         ///< <X_t> of the current cycle, then the mask of u_t
    ChangeHistory history_;     ///< the ring of D and the flags of the past cycles
};

} // namespace ccsds124

#endif // CCSDS124X0B1_CORE_ENCODER_HPP
