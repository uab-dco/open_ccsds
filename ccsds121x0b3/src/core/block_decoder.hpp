// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CORE_BLOCK_DECODER_HPP
#define CCSDS121X0B3_CORE_BLOCK_DECODER_HPP

// Hardware-ready core (C++17). The decoder of coded data sets. The Blue Book has no decoder: this
// is the inverse of 5.2 and 3.2 to 3.6, following the outline of the Green Book (CCSDS 120.0-G-4
// 5.4), with the refusals stated at the code. It needs the number of samples N of the
// input, because the input is padded to blocks (2.2) and the last run of zero blocks ends with
// the input (3.5.3).
//
// Samples are pulled one at a time. A coded data set is read whole when its first sample is
// wanted, so a refusal never follows samples of the same coded data set.

#include <ccsds121x0b3/core/fs_code.hpp>
#include <ccsds121x0b3/core/id_table.hpp>
#include <ccsds121x0b3/core/mapper.hpp>
#include <ccsds121x0b3/core/option_select.hpp>
#include <ccsds121x0b3/core/params.hpp>
#include <ccsds121x0b3/core/predictor.hpp>
#include <ccsds121x0b3/core/second_extension.hpp>
#include <ccsds121x0b3/core/stream_interface.hpp>
#include <ccsds121x0b3/core/zero_block.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace ccsds121 {

/// @req 5.2 G120 5.4 The decoder.
class BlockDecoder {
  public:
    /// @param[in] params valid parameters (validate_params).
    /// @param[in] sample_count N, the number of samples to deliver; the input has
    ///            ceil(N / J) blocks.
    /// @param[in] segments_certain whether the data says without doubt where the segments of
    ///            3.5.2 end, so that the refusals of 3.5.3 on how a segment is coded apply: a run
    ///            split in two codewords, and a count of the whole rest of the segment instead of
    ///            ROS. False for a packet without reference samples.
    void init(const Params &params, std::uint64_t sample_count,
              bool segments_certain = true) noexcept {
        internal::assert_precondition(validate_params(params) == Status::Ok);
        params_ = params;
        segments_certain_ = segments_certain;
        after_zero_run_ = false;
        column_ = column_of(params.resolution, params.restricted);
        postprocessor_.init(params);
        samples_left_ = sample_count;
        blocks_total_ = (sample_count + params.block_size - 1U) / params.block_size;
        blocks_started_ = 0U;
        position_ = params.block_size;
        zero_pending_ = 0U;
        has_reference_ = false;
        reference_ = 0;
        cds_count_ = 0U;
    }

    /// @return the number of coded data sets read since init(); a run of all-zeros blocks is one.
    [[nodiscard]] std::uint64_t cds_count() const noexcept { return cds_count_; }

    /// @return whether the block in hand has samples that are still to be delivered, or blocks of a
    ///         run of all-zeros blocks are still to come: the coded data sets read so far are not
    ///         yet fully delivered.
    [[nodiscard]] bool in_block() const noexcept {
        return position_ != params_.block_size || zero_pending_ != 0U;
    }

    /// @return how many samples are still to be delivered.
    [[nodiscard]] std::uint64_t samples_left() const noexcept { return samples_left_; }

    /// Delivers the next sample, reading a coded data set when the block in hand is used up.
    ///
    /// @tparam Source a bit source (stream_interface.hpp).
    /// @param[in,out] source the stream.
    /// @param[out] sample the sample; written only when the result is Ok.
    /// @return Status::Ok, Status::TruncatedData when the stream ends inside a coded data set, or
    ///         Status::InvalidCodedData when what it holds is not the output of an encoder. After
    ///         a refusal the decoder is not used again.
    template <typename Source>
    [[nodiscard]] Status next_sample(Source &source, std::int64_t &sample) noexcept {
        static_assert(is_bit_source<Source>::value, "Source must be a bit source");
        internal::assert_precondition(samples_left_ != 0U);
        if (position_ == params_.block_size) {
            const Status status = load_block(source);
            if (status != Status::Ok) {
                return status;
            }
            if (!is_padding_zero()) {
                return Status::InvalidCodedData; // 2.2
            }
            position_ = 0U;
        }
        if (position_ == 0U && has_reference_) {
            sample = postprocessor_.reference(reference_);
        } else {
            sample = postprocessor_.sample(block_[position_]);
        }
        position_ += 1U;
        samples_left_ -= 1U;
        return Status::Ok;
    }

  private:
    /// Reads the next coded data set, or takes the next block of a run of all-zeros blocks, into
    /// the block in hand.
    template <typename Source> [[nodiscard]] Status load_block(Source &source) noexcept {
        const bool reference_block = postprocessor_.next_is_reference();
        const std::uint32_t block_in_interval = postprocessor_.schedule().block_in_interval();
        const std::uint64_t blocks_left = blocks_total_ - blocks_started_;
        blocks_started_ += 1U;
        block_.fill(0U);
        has_reference_ = false;
        if (zero_pending_ != 0U) {
            zero_pending_ -= 1U;
            return Status::Ok;
        }
        cds_count_ += 1U;
        Option option;
        Status status = read_id(source, column_, option);
        if (status != Status::Ok) {
            return status;
        }
        if (reference_block) {
            const std::uint32_t bits = source.peek_bits(params_.resolution);
            source.skip_bits(params_.resolution);
            has_reference_ = true;
            reference_ = sample_from_bits(bits, params_.resolution, params_.sense);
        }
        if (option.kind == OptionKind::ZeroBlock) {
            status = read_zero_run(source, block_in_interval, blocks_left);
        } else if (option.kind == OptionKind::SecondExtension) {
            status = read_second_extension(source);
        } else if (option.kind == OptionKind::Split) {
            status = read_split(source, option.k);
        } else {
            status = read_no_compression(source);
        }
        after_zero_run_ = option.kind == OptionKind::ZeroBlock;
        if (status == Status::Ok && source.overrun()) {
            return Status::TruncatedData;
        }
        if (status == Status::Ok && option.kind != OptionKind::ZeroBlock &&
            !is_selected_block(option)) {
            return Status::InvalidCodedData; // 3.7.2, 3.7.3, 3.7.4
        }
        return status;
    }

    /// @param[in] option the option of the single-block coded data set just read.
    /// @return whether an encoder codes the block in hand with it (is_selected_option).
    [[nodiscard]] bool is_selected_block(const Option &option) const noexcept {
        const ArrayView<const std::uint32_t> block(block_.data(), params_.block_size);
        return is_selected_option(column_, params_.resolution, block, has_reference_, option);
    }

    /// Looks at the block just loaded, whose first sample is the next one to deliver. In the last
    /// block of the input the samples after the last one are the padding of 2.2, and their
    /// preprocessed values are zero.
    ///
    /// @return whether the padding is zero; true for a block without padding.
    [[nodiscard]] bool is_padding_zero() const noexcept {
        bool zero = true;
        for (std::uint64_t i = samples_left_; i < params_.block_size; ++i) {
            zero = zero && block_[static_cast<std::size_t>(i)] == 0U;
        }
        return zero;
    }

    /// @return the largest value of a preprocessed sample, 2^n - 1.
    [[nodiscard]] std::uint32_t largest_delta() const noexcept {
        return static_cast<std::uint32_t>(sample_max(params_.resolution, Sense::Unsigned));
    }

    /// @return the index of the first coded sample of a block: 1 with a reference sample.
    [[nodiscard]] std::size_t first_coded() const noexcept { return has_reference_ ? 1U : 0U; }

    /// The zero-block option: one FS codeword gives the number of blocks of the run.
    // NOLINTBEGIN(bugprone-easily-swappable-parameters): the block and the blocks left
    template <typename Source>
    [[nodiscard]] Status read_zero_run(Source &source, std::uint32_t block_in_interval,
                                       std::uint64_t blocks_left) noexcept {
        // NOLINTEND(bugprone-easily-swappable-parameters)
        std::uint64_t zeros = 0U;
        Status status = read_fs(source, kMaxZeroRunCount, zeros);
        if (status != Status::Ok) {
            return status;
        }
        // The run ends at the end of its segment or of the input, whichever comes first.
        const std::uint64_t segment =
            blocks_to_segment_end(block_in_interval, params_.reference_interval);
        const auto left = static_cast<std::uint32_t>(segment < blocks_left ? segment : blocks_left);
        std::uint32_t count = 0U;
        status = decode_zero_run(zeros, left, count);
        if (status != Status::Ok) {
            return status;
        }
        // 3.5.3: within a segment each sequence of all-zeros blocks has one codeword, and the
        // remainder of a segment of five blocks or more has the ROS codeword.
        const bool split = after_zero_run_ && block_in_interval % kSegmentBlocks != 0U;
        if (segments_certain_ && (split || zeros != zero_run_fs_value(count, left))) {
            return Status::InvalidCodedData;
        }
        zero_pending_ = count - 1U;
        return status;
    }

    /// The second-extension option: J / 2 FS codewords, each the gamma of a pair.
    template <typename Source> [[nodiscard]] Status read_second_extension(Source &source) noexcept {
        for (std::size_t j = 0; j < params_.block_size; j += 2U) {
            std::uint64_t gamma = 0U;
            const Status status = read_fs(source, kMaxGammaInverse, gamma);
            if (status != Status::Ok) {
                return status;
            }
            const GammaDecoding pair = pair_of_gamma(gamma);
            const bool placeholder = j == 0U && has_reference_; // delta_1 = 0 (3.4.1)
            if (pair.first > (placeholder ? 0U : largest_delta()) ||
                pair.second > largest_delta()) {
                return Status::InvalidCodedData;
            }
            block_[j] = pair.first;
            block_[j + 1U] = pair.second;
        }
        return Status::Ok;
    }

    /// A split-sample option, k = 0 being the FS option: the FS codewords of the high parts of
    /// all coded samples, then the k low bits of each.
    template <typename Source>
    [[nodiscard]] Status read_split(Source &source, unsigned k) noexcept {
        const std::uint32_t largest_high = largest_delta() >> k;
        for (std::size_t i = first_coded(); i < params_.block_size; ++i) {
            std::uint64_t high = 0U;
            const Status status = read_fs(source, largest_high, high);
            if (status != Status::Ok) {
                return status;
            }
            block_[i] = static_cast<std::uint32_t>(high);
        }
        for (std::size_t i = first_coded(); i < params_.block_size; ++i) {
            const std::uint64_t low = source.peek_bits(k);
            source.skip_bits(k);
            const std::uint64_t value = (std::uint64_t{block_[i]} << k) | low;
            if (value > largest_delta()) {
                return Status::InvalidCodedData;
            }
            block_[i] = static_cast<std::uint32_t>(value);
        }
        return Status::Ok;
    }

    /// The no-compression option: n bits for each coded sample.
    template <typename Source> [[nodiscard]] Status read_no_compression(Source &source) noexcept {
        for (std::size_t i = first_coded(); i < params_.block_size; ++i) {
            block_[i] = source.peek_bits(params_.resolution);
            source.skip_bits(params_.resolution);
        }
        return Status::Ok;
    }

    Params params_{};
    Column column_ = Column::UpTo8;
    Postprocessor postprocessor_{};
    std::uint64_t samples_left_ = 0U;
    std::uint64_t blocks_total_ = 0U;
    std::uint64_t blocks_started_ = 0U;
    std::array<std::uint32_t, kMaxBlockSize> block_{};
    std::uint32_t position_ = 0U;     ///< next sample of the block in hand; J when it is used up
    std::uint32_t zero_pending_ = 0U; ///< blocks of the run of all-zeros blocks still to deliver
    bool has_reference_ = false;
    bool after_zero_run_ = false; ///< the last coded data set read was a zero-block one
    bool segments_certain_ = true;
    std::int64_t reference_ = 0;
    std::uint64_t cds_count_ = 0U; ///< coded data sets read since init()
};

} // namespace ccsds121

#endif // CCSDS121X0B3_CORE_BLOCK_DECODER_HPP
