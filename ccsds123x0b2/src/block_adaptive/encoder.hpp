// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_BLOCK_ADAPTIVE_ENCODER_HPP
#define CCSDS123X0B2_BLOCK_ADAPTIVE_ENCODER_HPP

// Hardware-ready code (C++17). The adaptive entropy coder of CCSDS 121.0-B-2 with the
// preprocessor bypassed, as CCSDS 123.0-B-2 uses it (123 5.4.3.4). It writes the concatenation of
// the coded data sets, without reference samples and without any other bits; the fill bits up to
// an output word boundary belong to whoever owns the compressed image (123 5.4.3.4.3).
// Clauses named "121 x" are of CCSDS 121.0-B-2, "123 x" of CCSDS 123.0-B-2.
//
// A bit sink is any type with
//   void write_bits(std::uint32_t value, unsigned count);
// which appends the count-bit unsigned integer value (count 0 to 32, value below 2^count), most
// significant bit first.

#include "code_options.hpp"
#include "code_selection.hpp"
#include "contracts.hpp"
#include "params.hpp"
#include "status.hpp"

#include <cstdint>

namespace ccsds123::block_adaptive {

namespace internal {

/// Writes a Fundamental Sequence codeword: m zeros and a one. @req 121 3.2 (table 3-1)
///
/// @param[in] value m. The encoder passes at most n J, because longer codewords never are part
///            of a shortest coded data set.
/// @param[in,out] sink the coded data.
template <typename Sink> void write_fundamental_sequence(std::uint32_t value, Sink &sink) noexcept {
    assert_precondition(value <= kMaxResolution * kMaxBlockSize);
    std::uint32_t zeros = value;
    while (zeros >= 32U) { // at most 64 turns, by the precondition
        sink.write_bits(0U, 32U);
        zeros -= 32U;
    }
    sink.write_bits(1U, zeros + 1U);
}

} // namespace internal

/// The encoder. Use: init(), then encode() once per sample of the sequence, then finish().
/// It holds one block of samples and the length of the run of all-zeros blocks in progress.
class Encoder {
  public:
    /// Prepares the encoding of a new sequence.
    ///
    /// @param[in] params parameters with any values.
    /// @return Status::Ok or Status::InvalidParameter; after an error the encoder must not be
    ///         used.
    [[nodiscard]] Status init(const Params &params) noexcept {
        const Status status = validate_params(params);
        params_ = params;
        filled_ = 0U;
        block_in_interval_ = 0U;
        zero_run_ = 0U;
        ready_ = status == Status::Ok;
        return status;
    }

    /// Takes the next sample of the sequence and writes the coded data sets that are complete.
    ///
    /// @param[in] sample a preprocessed sample, below 2^n. Precondition: init() returned
    ///            Status::Ok and finish() has not been called since.
    /// @param[in,out] sink the coded data.
    template <typename Sink> void encode(std::uint32_t sample, Sink &sink) noexcept {
        internal::assert_precondition(ready_);
        internal::assert_precondition(sample <= max_sample(params_.resolution));
        block_[filled_] = sample;
        ++filled_;
        if (filled_ == params_.block_size) {
            code_block(sink);
        }
    }

    /// Ends the sequence: completes the last block with zeros and writes what is pending.
    /// @req 123 5.4.3.4.2.7 121 3.4.3.2
    ///
    /// @param[in,out] sink the coded data. Precondition: init() returned Status::Ok and finish()
    ///                has not been called since.
    template <typename Sink> void finish(Sink &sink) noexcept {
        internal::assert_precondition(ready_);
        if (filled_ > 0U) {
            while (filled_ < params_.block_size) { // fewer than J turns
                block_[filled_] = 0U;
                ++filled_;
            }
            code_block(sink);
        }
        if (zero_run_ > 0U) {
            write_zero_run(true, sink); // the sequence ends the segment
        }
        ready_ = false;
    }

  private:
    /// Codes the block that has just been completed. An all-zeros block only lengthens the run
    /// in progress, which is written when a block that is not all zeros follows or the segment
    /// ends, so that each run is as long as its segment allows. @req 121 3.4.3
    ///
    /// @param[in,out] sink the coded data.
    template <typename Sink> void code_block(Sink &sink) noexcept {
        const bool ends_segment =
            blocks_to_segment_end(block_in_interval_, params_.reference_sample_interval) == 1U;
        if (is_all_zeros(block_, params_.block_size)) {
            ++zero_run_;
            if (ends_segment) {
                write_zero_run(true, sink);
            }
        } else {
            if (zero_run_ > 0U) {
                write_zero_run(false, sink);
            }
            write_block(select_option(params_, block_), sink);
        }
        ++block_in_interval_;
        if (block_in_interval_ == params_.reference_sample_interval) {
            block_in_interval_ = 0U;
        }
        filled_ = 0U;
    }

    /// Writes the coded data set of the run of all-zeros blocks. @req 121 3.4.3.3 5.1.4.3
    ///
    /// @param[in] reaches_segment_end whether the run ends with its segment.
    /// @param[in,out] sink the coded data.
    template <typename Sink> void write_zero_run(bool reaches_segment_end, Sink &sink) noexcept {
        sink.write_bits(kZeroBlockIdBit, id_width(params_) + 1U);
        internal::write_fundamental_sequence(zero_run_codeword(zero_run_, reaches_segment_end),
                                             sink);
        zero_run_ = 0U;
    }

    /// Writes the coded data set of the current block, which is not all zeros.
    ///
    /// @param[in] choice the option that select_option() chose for the block.
    /// @param[in,out] sink the coded data.
    template <typename Sink> void write_block(const BlockChoice &choice, Sink &sink) noexcept {
        if (choice.option == CodeOption::SecondExtension) {
            write_second_extension(sink);
        } else if (choice.option == CodeOption::SampleSplitting) {
            write_sample_splitting(choice.split_bits, sink);
        } else {
            write_no_compression(sink);
        }
    }

    /// @req 121 3.4.2 5.1.4.4
    ///
    /// @param[in,out] sink the coded data.
    template <typename Sink> void write_second_extension(Sink &sink) noexcept {
        sink.write_bits(kSecondExtensionIdBit, id_width(params_) + 1U);
        for (unsigned i = 0; i < params_.block_size; i += 2U) {
            const std::uint64_t symbol = second_extension_symbol(block_[i], block_[i + 1U]);
            internal::write_fundamental_sequence(static_cast<std::uint32_t>(symbol), sink);
        }
    }

    /// The identifier, then the J codewords of the high parts, then the J fields of split bits,
    /// in the order of the samples, each most significant bit first. @req 121 3.3 5.1.4.1
    ///
    /// @param[in] split_bits k, 0 to 29.
    /// @param[in,out] sink the coded data.
    template <typename Sink> void write_sample_splitting(unsigned split_bits, Sink &sink) noexcept {
        sink.write_bits(split_bits + 1U, id_width(params_));
        for (unsigned i = 0; i < params_.block_size; ++i) {
            internal::write_fundamental_sequence(block_[i] >> split_bits, sink);
        }
        const std::uint32_t mask = (std::uint32_t{1} << split_bits) - 1U;
        for (unsigned i = 0; i < params_.block_size; ++i) {
            sink.write_bits(block_[i] & mask, split_bits);
        }
    }

    /// @req 121 3.5 5.1.4.2
    ///
    /// @param[in,out] sink the coded data.
    template <typename Sink> void write_no_compression(Sink &sink) noexcept {
        const unsigned width = id_width(params_);
        sink.write_bits(no_compression_id(width), width);
        for (unsigned i = 0; i < params_.block_size; ++i) {
            sink.write_bits(block_[i], params_.resolution);
        }
    }

    Params params_;
    Block block_{};
    unsigned filled_ = 0U;            ///< samples of block_ so far, below J between calls
    unsigned block_in_interval_ = 0U; ///< number of the current block in its interval of r
    unsigned zero_run_ = 0U;          ///< all-zeros blocks not yet written, below 64
    bool ready_ = false;
};

} // namespace ccsds123::block_adaptive

#endif // CCSDS123X0B2_BLOCK_ADAPTIVE_ENCODER_HPP
