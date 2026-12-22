// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CORE_BLOCK_ENCODER_HPP
#define CCSDS121X0B3_CORE_BLOCK_ENCODER_HPP

// Hardware-ready core (C++17). The block coder of CCSDS 121.0-B-3: the preprocessor, the
// assembly of blocks of J samples, the zero-block runs inside segments, the selection of the
// option, and the writing of the coded data sets (5.2) to a bit sink. One block of J samples and
// one run counter are the whole state. Nothing here knows packets or files.
//
// Use: init once, push_sample for each sample (the caller pads the input to a multiple of J with
// samples that preprocess to zero, 2.2), finish when the input ends.

#include <ccsds121x0b3/core/block_lengths.hpp>
#include <ccsds121x0b3/core/fs_code.hpp>
#include <ccsds121x0b3/core/id_table.hpp>
#include <ccsds121x0b3/core/limits.hpp>
#include <ccsds121x0b3/core/mapper.hpp>
#include <ccsds121x0b3/core/option_select.hpp>
#include <ccsds121x0b3/core/params.hpp>
#include <ccsds121x0b3/core/predictor.hpp>
#include <ccsds121x0b3/core/stream_interface.hpp>
#include <ccsds121x0b3/core/zero_block.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace ccsds121 {

/// @req 5.2 The block coder.
class BlockEncoder {
  public:
    /// @param[in] params valid parameters (validate_params).
    void init(const Params &params) noexcept {
        internal::assert_precondition(validate_params(params) == Status::Ok);
        params_ = params;
        column_ = column_of(params.resolution, params.restricted);
        preprocessor_.init(params);
        fill_ = 0U;
        block_in_interval_ = 0U;
        has_reference_ = false;
        reference_ = 0;
        run_count_ = 0U;
        run_start_ = 0U;
        run_has_reference_ = false;
        run_reference_ = 0;
        cds_count_ = 0U;
    }

    /// @return the number of coded data sets written since init(). A run of all-zeros blocks is
    ///         counted when it is written, that is, when it ends (run_pending()).
    [[nodiscard]] std::uint64_t cds_count() const noexcept { return cds_count_; }

    /// @return whether a run of all-zeros blocks is being counted: its coded data set is written
    ///         when a block that is not all zeros arrives, when the run reaches the end of its
    ///         segment, or at finish() or end_unit().
    [[nodiscard]] bool run_pending() const noexcept { return run_count_ != 0U; }

    /// @return whether the samples pushed so far fill a whole number of blocks.
    [[nodiscard]] bool at_block_boundary() const noexcept { return fill_ == 0U; }

    /// Takes the next sample; when it completes a block, the block is coded (or joins the run of
    /// all-zeros blocks that is being counted) and whatever is ready is written to the sink.
    ///
    /// @tparam Sink a bit sink (stream_interface.hpp).
    /// @param[in,out] sink the stream.
    /// @param[in] sample the sample, in the range of the samples.
    template <typename Sink> void push_sample(Sink &sink, std::int64_t sample) noexcept {
        static_assert(is_bit_sink<Sink>::value, "Sink must be a bit sink");
        if (fill_ == 0U) {
            block_in_interval_ = preprocessor_.schedule().block_in_interval();
            has_reference_ = preprocessor_.next_is_reference();
        }
        const PreprocessedSample out = preprocessor_.process(sample);
        block_[fill_] = out.delta;
        if (out.is_reference) {
            reference_ = sample;
        }
        fill_ += 1U;
        if (fill_ == params_.block_size) {
            fill_ = 0U;
            code_block(sink);
        }
    }

    /// Ends the input: writes the run of all-zeros blocks that is still being counted. The end of
    /// the input ends the segment (3.5.3), so a run of five blocks or more is coded as ROS.
    ///
    /// @tparam Sink a bit sink (stream_interface.hpp).
    /// @param[in,out] sink the stream.
    template <typename Sink> void finish(Sink &sink) noexcept {
        static_assert(is_bit_sink<Sink>::value, "Sink must be a bit sink");
        internal::assert_precondition(at_block_boundary());
        if (run_count_ != 0U) {
            write_run(sink, run_count_);
        }
    }

    /// Ends the coded unit (a packet) at a place that is not the end of the input: more input
    /// follows, in another unit. A run of all-zeros blocks that is being counted is written with
    /// its count, never as ROS, because the unit ends where the run does and not at the end of
    /// a segment.
    ///
    /// @tparam Sink a bit sink (stream_interface.hpp).
    /// @param[in,out] sink the stream.
    template <typename Sink> void end_unit(Sink &sink) noexcept {
        static_assert(is_bit_sink<Sink>::value, "Sink must be a bit sink");
        internal::assert_precondition(at_block_boundary());
        if (run_count_ != 0U) {
            write_run(sink, blocks_to_segment_end(run_start_, params_.reference_interval));
        }
    }

    /// @param[in] samples the J samples of the next block, which must be the next to be pushed;
    ///            the encoder is at a block boundary.
    /// @return whether that block, preprocessed after the samples pushed so far, is an all-zeros
    ///         block. The state of the encoder does not change.
    [[nodiscard]] bool next_block_is_zero(ArrayView<const std::int64_t> samples) const noexcept {
        internal::assert_precondition(at_block_boundary());
        internal::assert_precondition(samples.size() == params_.block_size);
        Preprocessor trial = preprocessor_;
        const bool reference = trial.next_is_reference();
        std::array<std::uint32_t, kMaxBlockSize> deltas{};
        for (std::size_t i = 0; i < params_.block_size; ++i) {
            deltas[i] = trial.process(samples[i]).delta;
        }
        return is_all_zeros_block(ArrayView<const std::uint32_t>(deltas.data(), params_.block_size),
                                  reference);
    }

  private:
    /// Codes the block that has just been completed.
    template <typename Sink> void code_block(Sink &sink) noexcept {
        const ArrayView<const std::uint32_t> view(block_.data(), params_.block_size);
        if (is_all_zeros_block(view, has_reference_)) {
            if (run_count_ == 0U) {
                run_start_ = block_in_interval_;
                run_has_reference_ = has_reference_;
                run_reference_ = reference_;
            }
            run_count_ += 1U;
            // A run that reaches the end of its segment ends there: it never crosses it (3.5.3).
            if (blocks_to_segment_end(run_start_, params_.reference_interval) == run_count_) {
                write_run(sink, run_count_);
            }
            return;
        }
        if (run_count_ != 0U) {
            write_run(sink, blocks_to_segment_end(run_start_, params_.reference_interval));
        }
        const OptionChoice choice =
            select_option(column_, params_.resolution, view, has_reference_);
        cds_count_ += 1U;
        write_id(sink, choice.option);
        if (has_reference_) {
            sink.write_bits(sample_to_bits(reference_, params_.resolution), params_.resolution);
        }
        const std::size_t first = has_reference_ ? 1U : 0U;
        if (choice.option.kind == OptionKind::Split) {
            write_split(sink, choice.option.k, first);
        } else if (choice.option.kind == OptionKind::SecondExtension) {
            for (std::size_t j = 0; j < params_.block_size; j += 2U) {
                // For a block with a reference sample block_[0] is 0, as 3.4.1 asks of delta_1.
                write_fs(sink, gamma_of_pair(block_[j], block_[j + 1U]));
            }
        } else {
            for (std::size_t i = first; i < params_.block_size; ++i) {
                sink.write_bits(block_[i], params_.resolution);
            }
        }
    }

    /// Writes the ID of an option in the column of this run.
    template <typename Sink> void write_id(Sink &sink, const Option &option) const noexcept {
        const IdCode code = id_code(column_, option);
        sink.write_bits(code.value, code.width);
    }

    /// Writes the FS codewords of floor(delta / 2^k) and then the k low bits of every coded sample.
    template <typename Sink>
    void write_split(Sink &sink, unsigned k, std::size_t first) const noexcept {
        for (std::size_t i = first; i < params_.block_size; ++i) {
            write_fs(sink, block_[i] >> k);
        }
        if (k != 0U) {
            const std::uint32_t mask = (std::uint32_t{1} << k) - 1U;
            for (std::size_t i = first; i < params_.block_size; ++i) {
                sink.write_bits(block_[i] & mask, k);
            }
        }
    }

    /// Writes the coded data set of the run of all-zeros blocks that is being counted and ends
    /// the run.
    ///
    /// @param[in,out] sink the stream.
    /// @param[in] left the blocks from the first block of the run to the end of its segment, or
    ///            of the input.
    template <typename Sink> void write_run(Sink &sink, std::uint32_t left) noexcept {
        cds_count_ += 1U;
        write_id(sink, make_option(OptionKind::ZeroBlock, 0U));
        if (run_has_reference_) {
            sink.write_bits(sample_to_bits(run_reference_, params_.resolution), params_.resolution);
        }
        write_fs(sink, zero_run_fs_value(run_count_, left));
        run_count_ = 0U;
    }

    Params params_{};
    Column column_ = Column::UpTo8;
    Preprocessor preprocessor_{};
    std::array<std::uint32_t, kMaxBlockSize> block_{};
    std::uint32_t fill_ = 0U;
    std::uint32_t block_in_interval_ = 0U; ///< of the block being filled
    bool has_reference_ = false;           ///< the block being filled has a reference sample
    std::int64_t reference_ = 0;           ///< its reference sample
    std::uint32_t run_count_ = 0U;         ///< all-zeros blocks of the run in progress
    std::uint32_t run_start_ = 0U;         ///< place of the first of them in the interval
    bool run_has_reference_ = false;
    std::int64_t run_reference_ = 0;
    std::uint64_t cds_count_ = 0U; ///< coded data sets written since init()
};

} // namespace ccsds121

#endif // CCSDS121X0B3_CORE_BLOCK_ENCODER_HPP
