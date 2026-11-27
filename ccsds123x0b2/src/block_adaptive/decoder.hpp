// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_BLOCK_ADAPTIVE_DECODER_HPP
#define CCSDS123X0B2_BLOCK_ADAPTIVE_DECODER_HPP

// Hardware-ready code (C++17). The decoder of the coded data sets that encoder.hpp describes.
// CCSDS 121.0-B-2 does not address decompression (121 1.2): the decoder follows from the data
// format. Its input is untrusted: for any bits it returns a status, never asserts, and ends.
// Clauses named "121 x" are of CCSDS 121.0-B-2, "123 x" of CCSDS 123.0-B-2.
//
// What is accepted: what our encoder can write, and two forms that the text leaves open: a run
// that ends its segment written with its length instead of ROS, and a run split where some segment
// size s explains the split (121 3.4.3.2 only recommends s = 64; ROS and the end of a run are read
// with s = 64). Rejected as Status::InvalidCodedData: a codeword for a value above what its field
// can hold, a run beyond the end of its segment or of the sequence, ROS where fewer than five
// blocks remain, an all-zeros block coded by a single-block option, a block coded by another
// option than the one of select_option (is_selected_option: the shortest, ties in the order of
// 121 3.6.2), runs of all-zeros blocks split so that no segment size explains them, and non-zero
// samples in the padding.
//
// A bit source is any type with
//   std::uint32_t peek_bits(unsigned count) const; the next count (0 to 32) bits, the first one
//       most significant; bits past the end of the data read as zero;
//   void skip_bits(unsigned count);                consumes count (0 to 32) bits;
//   bool overrun() const;                          true, for good, once more bits were consumed
//       than the data holds.

#include "code_options.hpp"
#include "code_selection.hpp"
#include "contracts.hpp"
#include "params.hpp"
#include "status.hpp"

#include <array>
#include <cstdint>

namespace ccsds123::block_adaptive {

namespace internal {

/// @param[in] value a number other than 0.
/// @return the number of zero bits above its highest one bit, 0 to 31.
[[nodiscard]] inline unsigned leading_zeros(std::uint32_t value) noexcept {
    assert_precondition(value != 0U);
    unsigned zeros = 0U;
    std::uint32_t rest = value;
    for (unsigned step = 16U; step > 0U; step >>= 1U) { // 5 turns
        if ((rest >> (32U - step)) == 0U) {
            zeros += step;
            rest <<= step;
        }
    }
    return zeros;
}

/// Reads count bits.
///
/// @param[in] count 0 to 32.
/// @param[in,out] source the coded data.
/// @return their value, the first bit most significant.
template <typename Source>
[[nodiscard]] std::uint32_t read_bits(unsigned count, Source &source) noexcept {
    const std::uint32_t value = source.peek_bits(count);
    source.skip_bits(count);
    return value;
}

/// Reads a Fundamental Sequence codeword, m zeros and a one, with m no larger than a limit. The
/// loop ends at the one, past the limit or past the end of the data, whichever comes first: it
/// takes at most limit / 32 + 1 turns, and no more than the data holds. @req 121 3.2
///
/// @param[in] limit the largest valid m.
/// @param[in,out] source the coded data.
/// @param[out] value m when Status::Ok is returned, else 0.
/// @return Status::Ok; Status::TruncatedData when the data ends first; Status::InvalidCodedData
///         when m exceeds the limit.
template <typename Source>
[[nodiscard]] Status read_fundamental_sequence(std::uint32_t limit, Source &source,
                                               std::uint32_t &value) noexcept {
    value = 0U;
    std::uint64_t zeros = 0U;
    std::uint32_t window = source.peek_bits(32U);
    while (window == 0U) {
        source.skip_bits(32U);
        zeros += 32U;
        if (source.overrun()) {
            return Status::TruncatedData;
        }
        if (zeros > limit) {
            return Status::InvalidCodedData;
        }
        window = source.peek_bits(32U);
    }
    const unsigned last_zeros = leading_zeros(window);
    zeros += last_zeros;
    source.skip_bits(last_zeros + 1U); // no overrun: the one is data, since past the end is 0
    if (zeros > limit) {
        return Status::InvalidCodedData;
    }
    value = static_cast<std::uint32_t>(zeros);
    return Status::Ok;
}

/// The largest codeword number that the decoder accepts in the second-extension option: the
/// symbol of the largest pair, (2^n - 1, 2^n - 1), but no more than 2^32 - 1. The cap applies for
/// n >= 16 only. A larger symbol has a codeword of more than 2^32 bits, while no block takes more
/// than 2053 bits uncompressed. @req 121 3.4.2
///
/// @param[in] resolution n, 2 to 32.
/// @return the limit.
[[nodiscard]] inline std::uint32_t second_extension_limit(unsigned resolution) noexcept {
    if (resolution >= 16U) {
        return 0xFFFFFFFFU;
    }
    const std::uint32_t largest = max_sample(resolution);
    return static_cast<std::uint32_t>(second_extension_symbol(largest, largest));
}

/// Inverts the second-extension transformation. The sum of the pair is the largest number whose
/// triangular number does not exceed the symbol; it is found one bit at a time. @req 121 3.4.2
///
/// @param[in] symbol gamma.
/// @param[out] first delta_i.
/// @param[out] second delta_i+1.
inline void invert_second_extension(std::uint32_t symbol, std::uint32_t &first,
                                    std::uint32_t &second) noexcept {
    std::uint32_t sum = 0U;
    // The sum is below 2^17, because the triangular number of 2^17 exceeds 2^32.
    for (std::uint32_t bit = std::uint32_t{1} << 16U; bit != 0U; bit >>= 1U) { // 17 turns
        if (triangular_number(sum | bit) <= symbol) {
            sum |= bit;
        }
    }
    second = symbol - static_cast<std::uint32_t>(triangular_number(sum));
    first = sum - second;
}

/// The segments of the zero-block option that the data read so far allows (121 3.4.3.2). Each
/// interval of r blocks is divided into segments of s blocks and a run of all-zeros blocks lies
/// in one segment, so s divides the number, in its interval, of every block at which a run is
/// split in two codewords, and no multiple of s falls inside a run. s = 64 is only recommended.
/// The largest s that the splits allow is their greatest common divisor g, and it has the fewest
/// multiples: some s explains the data when no multiple of g falls inside a run.
class SegmentSizeCheck {
  public:
    /// Forgets the runs seen.
    void init() noexcept {
        inside_.fill(0U);
        divisor_ = 0U;
    }

    /// Takes note of one codeword of a run.
    ///
    /// @param[in] first the number in its interval of the first block of the codeword.
    /// @param[in] count the blocks of the codeword, at least 1, ending inside the interval.
    /// @param[in] follows_run whether the block before has a codeword of a run too.
    void add_run(unsigned first, unsigned count, bool follows_run) noexcept {
        assert_in_range(count, 1U, kSegmentBlocks);
        assert_precondition(first + count <= kMaxReferenceSampleInterval);
        if (follows_run && first != 0U) { // a new interval starts a segment whatever s is
            std::uint32_t larger = divisor_;
            std::uint32_t smaller = first;
            while (smaller != 0U) { // Euclid: below 20 turns for numbers below 2^12
                const std::uint32_t rest = larger % smaller;
                larger = smaller;
                smaller = rest;
            }
            divisor_ = larger;
        }
        for (unsigned block = first + 1U; block < first + count; ++block) {
            inside_[block / 64U] |= std::uint64_t{1} << (block % 64U);
        }
    }

    /// @return whether some segment size explains every run noted.
    [[nodiscard]] bool explained() const noexcept {
        bool found = true;
        if (divisor_ != 0U) {
            for (std::uint32_t block = divisor_; block < kMaxReferenceSampleInterval;
                 block += divisor_) {
                found = found && ((inside_[block / 64U] >> (block % 64U)) & 1U) == 0U;
            }
        }
        return found;
    }

  private:
    /// One bit per block of an interval: whether some run holds it together with the block before.
    std::array<std::uint64_t, kMaxReferenceSampleInterval / 64U> inside_{};
    std::uint32_t divisor_ = 0U; ///< g; 0 while no run is split
};

} // namespace internal

/// The decoder. Use: init(), then decode() once per sample of the sequence, then finish(). It
/// holds one decoded block and the number of blocks that a zero-block run still owes. The first
/// error is final: every later call returns it.
class Decoder {
  public:
    /// Prepares the decoding of a sequence. Its length must be known, because it ends the last
    /// segment (121 3.4.3.2) and tells the padding of the last block (123 5.4.3.4.2.7).
    ///
    /// @param[in] params parameters with any values.
    /// @param[in] sample_count the number of samples of the sequence, padding excluded.
    /// @return Status::Ok or Status::InvalidParameter.
    [[nodiscard]] Status init(const Params &params, std::uint64_t sample_count) noexcept {
        status_ = validate_params(params);
        params_ = params;
        samples_left_ = sample_count;
        next_ = params.block_size; // no block decoded yet
        block_in_interval_ = 0U;
        zero_blocks_ = 0U;
        blocks_left_ = 0U;
        after_zero_run_ = false;
        segments_.init();
        if (status_ != Status::Ok) {
            return status_;
        }
        const std::uint64_t size = params.block_size;
        internal::assert_precondition(size != 0U); // J is 8 or more once the parameters are valid
        blocks_left_ = sample_count / size + (sample_count % size != 0U ? 1U : 0U);
        return status_;
    }

    /// Gives the next sample of the sequence, reading a coded data set when needed.
    ///
    /// @param[in,out] source the coded data.
    /// @param[out] sample the sample, below 2^n; 0 on error.
    /// @return Status::Ok, Status::InvalidCodedData, Status::TruncatedData, or
    ///         Status::InvalidParameter when init() failed or was not called. Precondition,
    ///         while no error occurred: fewer than sample_count calls so far.
    template <typename Source>
    [[nodiscard]] Status decode(Source &source, std::uint32_t &sample) noexcept {
        sample = 0U;
        if (status_ != Status::Ok) {
            return status_;
        }
        internal::assert_precondition(samples_left_ > 0U);
        if (next_ == params_.block_size) {
            status_ = next_block(source);
            if (status_ != Status::Ok) {
                return status_;
            }
        }
        sample = block_[next_];
        ++next_;
        --samples_left_;
        return Status::Ok;
    }

    /// After the last sample: checks that the padding of the last block is zero and that some
    /// segment size explains the splits of the runs of all-zeros blocks. No bits are
    /// read: the last coded data set has been consumed whole, and what follows it (fill bits) is
    /// not part of this coder. @req 123 5.4.3.4.2.7 5.4.3.4.3.2
    ///
    /// @param[in] source the coded data; not used, since nothing is read.
    /// @return Status::Ok, Status::InvalidCodedData for non-zero padding or splits that no segment
    ///         size explains, or the earlier error.
    ///         Precondition, while no error occurred: sample_count calls of decode().
    template <typename Source> [[nodiscard]] Status finish(const Source & /*source*/) noexcept {
        if (status_ != Status::Ok) {
            return status_;
        }
        internal::assert_precondition(samples_left_ == 0U);
        for (unsigned i = next_; i < params_.block_size; ++i) {
            if (block_[i] != 0U) {
                status_ = Status::InvalidCodedData;
            }
        }
        if (!segments_.explained()) {
            status_ = Status::InvalidCodedData; // 121 3.4.3.3
        }
        return status_;
    }

  private:
    /// Puts the next block in block_: from the zero-block run in progress, or from the next coded
    /// data set.
    ///
    /// @param[in,out] source the coded data.
    /// @return Status::Ok, Status::InvalidCodedData or Status::TruncatedData.
    template <typename Source> [[nodiscard]] Status next_block(Source &source) noexcept {
        internal::assert_precondition(blocks_left_ > 0U);
        if (zero_blocks_ > 0U) {
            --zero_blocks_; // block_ still holds the zeros of the first block of the run
        } else {
            BlockChoice used;
            const Status status = read_coded_data_set(source, used);
            if (source.overrun()) {
                return Status::TruncatedData;
            }
            if (status != Status::Ok) {
                return status;
            }
            after_zero_run_ = used.option == CodeOption::ZeroBlock;
            if (!after_zero_run_ && !is_selected_option(params_, block_, used)) {
                return Status::InvalidCodedData; // 121 3.4.3.1, 3.6.1, 3.6.2
            }
        }
        --blocks_left_;
        ++block_in_interval_;
        if (block_in_interval_ == params_.reference_sample_interval) {
            block_in_interval_ = 0U;
        }
        next_ = 0U;
        return Status::Ok;
    }

    /// Reads one coded data set: the option identifier and what it announces. Every identifier of
    /// L bits stands for an option, so there is no invalid one. @req 121 5.1.2.2 5.1.4
    ///
    /// @param[in,out] source the coded data.
    /// @param[out] used the option of the coded data set: option and, for sample splitting,
    ///             split_bits.
    /// @return Status::Ok, Status::InvalidCodedData or Status::TruncatedData.
    template <typename Source>
    [[nodiscard]] Status read_coded_data_set(Source &source, BlockChoice &used) noexcept {
        const unsigned width = id_width(params_);
        const std::uint32_t id = internal::read_bits(width, source);
        if (id == no_compression_id(width)) {
            used.option = CodeOption::NoCompression;
            read_no_compression(source);
            return Status::Ok;
        }
        if (id != 0U) {
            used.option = CodeOption::SampleSplitting;
            used.split_bits = id - 1U;
            return read_sample_splitting(used.split_bits, source);
        }
        if (internal::read_bits(1U, source) == kSecondExtensionIdBit) {
            used.option = CodeOption::SecondExtension;
            return read_second_extension(source);
        }
        used.option = CodeOption::ZeroBlock;
        return read_zero_block(source);
    }

    /// @req 121 3.5 5.1.4.2
    ///
    /// @param[in,out] source the coded data.
    template <typename Source> void read_no_compression(Source &source) noexcept {
        for (unsigned i = 0; i < params_.block_size; ++i) {
            block_[i] = internal::read_bits(params_.resolution, source);
        }
    }

    /// @req 121 3.3 5.1.4.1
    ///
    /// @param[in] split_bits k, 0 to 29.
    /// @param[in,out] source the coded data.
    /// @return Status::Ok, Status::InvalidCodedData or Status::TruncatedData.
    template <typename Source>
    [[nodiscard]] Status read_sample_splitting(unsigned split_bits, Source &source) noexcept {
        const std::uint32_t largest = max_sample(params_.resolution);
        const std::uint32_t largest_high = largest >> split_bits;
        for (unsigned i = 0; i < params_.block_size; ++i) {
            std::uint32_t high = 0U;
            const Status status = internal::read_fundamental_sequence(largest_high, source, high);
            if (status != Status::Ok) {
                return status;
            }
            block_[i] = high << split_bits; // fits: high <= largest >> split_bits
        }
        bool fits = true;
        for (unsigned i = 0; i < params_.block_size; ++i) {
            block_[i] |= internal::read_bits(split_bits, source);
            // Can fail only for k > n, which table 5-1 allows when n is small.
            fits = fits && block_[i] <= largest;
        }
        return fits ? Status::Ok : Status::InvalidCodedData;
    }

    /// @req 121 3.4.2 5.1.4.4
    ///
    /// @param[in,out] source the coded data.
    /// @return Status::Ok, Status::InvalidCodedData or Status::TruncatedData.
    template <typename Source> [[nodiscard]] Status read_second_extension(Source &source) noexcept {
        const std::uint32_t largest = max_sample(params_.resolution);
        const std::uint32_t limit = internal::second_extension_limit(params_.resolution);
        for (unsigned i = 0; i < params_.block_size; i += 2U) {
            std::uint32_t symbol = 0U;
            const Status status = internal::read_fundamental_sequence(limit, source, symbol);
            if (status != Status::Ok) {
                return status;
            }
            internal::invert_second_extension(symbol, block_[i], block_[i + 1U]);
            if (block_[i] > largest || block_[i + 1U] > largest) {
                return Status::InvalidCodedData;
            }
        }
        return Status::Ok;
    }

    /// Reads the codeword of a run of all-zeros blocks, which starts with the current block, and
    /// puts its first block in block_. @req 121 3.4.3.2 3.4.3.3 5.1.4.3
    ///
    /// @param[in,out] source the coded data.
    /// @return Status::Ok, Status::InvalidCodedData or Status::TruncatedData.
    template <typename Source> [[nodiscard]] Status read_zero_block(Source &source) noexcept {
        std::uint32_t codeword = 0U;
        const Status status =
            internal::read_fundamental_sequence(kMaxZeroBlockCodeword, source, codeword);
        if (status != Status::Ok) {
            return status;
        }
        // The blocks left in the segment, which the end of the sequence may cut short.
        std::uint64_t remaining =
            blocks_to_segment_end(block_in_interval_, params_.reference_sample_interval);
        remaining = blocks_left_ < remaining ? blocks_left_ : remaining;
        std::uint64_t count = codeword;
        if (codeword == kRemainderOfSegmentCodeword) {
            if (remaining < kMinRemainderOfSegmentBlocks) {
                return Status::InvalidCodedData;
            }
            count = remaining;
        } else if (codeword < kRemainderOfSegmentCodeword) {
            count = codeword + 1U;
        }
        if (count > remaining) {
            return Status::InvalidCodedData;
        }
        segments_.add_run(block_in_interval_, static_cast<unsigned>(count), after_zero_run_);
        for (unsigned i = 0; i < params_.block_size; ++i) {
            block_[i] = 0U;
        }
        zero_blocks_ = static_cast<unsigned>(count - 1U);
        return Status::Ok;
    }

    Params params_;
    Block block_{};
    std::uint64_t samples_left_ = 0U;
    std::uint64_t blocks_left_ = 0U;  ///< blocks of the padded sequence not yet in block_
    unsigned next_ = 0U;              ///< next sample of block_; J when it is used up
    unsigned block_in_interval_ = 0U; ///< number of the next block in its interval of r
    unsigned zero_blocks_ = 0U;       ///< blocks of the current run still to deliver
    bool after_zero_run_ = false;     ///< the last coded data set read was a zero-block one
    internal::SegmentSizeCheck segments_;
    Status status_ = Status::InvalidParameter;
};

} // namespace ccsds123::block_adaptive

#endif // CCSDS123X0B2_BLOCK_ADAPTIVE_DECODER_HPP
