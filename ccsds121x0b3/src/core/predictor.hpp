// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CORE_PREDICTOR_HPP
#define CCSDS121X0B3_CORE_PREDICTOR_HPP

// Hardware-ready core (C++17). The preprocessor of 4: the unit-delay predictor and the bypass
// predictor with the mapper, the absent preprocessor, the position of the reference samples, and
// the postprocessor that inverts them. State is a few integers; samples are processed one by one.

#include <ccsds121x0b3/core/contracts.hpp>
#include <ccsds121x0b3/core/limits.hpp>
#include <ccsds121x0b3/core/mapper.hpp>
#include <ccsds121x0b3/core/params.hpp>

#include <cstdint>

namespace ccsds121 {

/// @req 2.2, 4.2.6, 4.3 Where the next sample is: its place in its block of J samples and the
/// place of the block in its interval of r blocks. The first sample of the first block of an
/// interval is where a reference sample goes when the preprocessor uses them; the interval also
/// delimits the segments of the zero-block option when it does not (4.3).
class SampleSchedule {
  public:
    /// Starts at the first sample of the first block of an interval.
    ///
    /// @param[in] block_size J, 8, 16, 32 or 64.
    /// @param[in] interval r, 1 to 4096.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): J and then r, as everywhere
    constexpr void init(std::uint32_t block_size, std::uint32_t interval) noexcept {
        internal::assert_precondition(is_valid_block_size(block_size));
        internal::assert_in_range(interval, kMinReferenceInterval, kMaxReferenceInterval);
        block_size_ = block_size;
        interval_ = interval;
        sample_in_block_ = 0U;
        block_in_interval_ = 0U;
    }

    /// @return the place of the next sample in its block, 0 to J - 1.
    [[nodiscard]] constexpr std::uint32_t sample_in_block() const noexcept {
        return sample_in_block_;
    }

    /// @return the place of the block of the next sample in its interval, 0 to r - 1.
    [[nodiscard]] constexpr std::uint32_t block_in_interval() const noexcept {
        return block_in_interval_;
    }

    /// @return whether the next sample is the first of the first block of an interval.
    [[nodiscard]] constexpr bool is_interval_start() const noexcept {
        return sample_in_block_ == 0U && block_in_interval_ == 0U;
    }

    /// Moves to the next sample; after the last sample of the last block of an interval, to the
    /// start of the next interval.
    constexpr void advance() noexcept {
        sample_in_block_ += 1U;
        if (sample_in_block_ == block_size_) {
            sample_in_block_ = 0U;
            block_in_interval_ += 1U;
            if (block_in_interval_ == interval_) {
                block_in_interval_ = 0U;
            }
        }
    }

  private:
    std::uint32_t block_size_ = kMinBlockSize;
    std::uint32_t interval_ = kMinReferenceInterval;
    std::uint32_t sample_in_block_ = 0U;
    std::uint32_t block_in_interval_ = 0U;
};

/// @req 2.2 The sample that pads the last block of an input so that it preprocesses to zero.
/// 2.2 says only that padding that gives zero preprocessed samples minimizes the size: the
/// unit-delay predictor needs the last sample again, the others (a predicted value of 0 and the
/// mapper, or no preprocessor) need a zero. This is the single point that chooses the padding.
///
/// @param[in] mode the preprocessor mode.
/// @param[in] last the last sample of the input, in the range of the samples.
/// @return the sample to pad with.
[[nodiscard]] constexpr std::int64_t padding_sample(PreprocessorMode mode,
                                                    std::int64_t last) noexcept {
    return mode == PreprocessorMode::UnitDelay ? last : 0;
}

/// What the preprocessor gives for one sample.
struct PreprocessedSample {
    /// The preprocessed sample delta, 0 to 2^n - 1. For a reference sample it is 0, the value
    /// that the second-extension and zero-block options use for it (2.2, 3.4.1, 3.5.1).
    std::uint32_t delta = 0U;
    /// Whether the sample is a reference sample: it goes uncoded into its CDS (4.2.6).
    bool is_reference = false;
};

/// @req 4.2 The preprocessor of the compressor: predictor and mapper, one sample at a time.
class Preprocessor {
  public:
    /// @param[in] params valid parameters (validate_params).
    constexpr void init(const Params &params) noexcept {
        internal::assert_precondition(validate_params(params) == Status::Ok);
        params_ = params;
        schedule_.init(params.block_size, params.reference_interval);
        previous_ = 0;
    }

    /// @return where the next sample is.
    [[nodiscard]] constexpr const SampleSchedule &schedule() const noexcept { return schedule_; }

    /// @return whether the next sample is a reference sample.
    [[nodiscard]] constexpr bool next_is_reference() const noexcept {
        return uses_reference_samples(params_.preprocessor) && schedule_.is_interval_start();
    }

    /// @req 4.2.3 4.2.5 4.4 Processes the next sample. The predicted value is
    ///   - absent preprocessor: none, the sample is the preprocessed sample (4.1.1);
    ///   - bypass: 0 (4.2.3);
    ///   - unit delay: the previous sample, and for the first sample of an interval the sample
    ///     itself (4.2.5), which makes its error, and its preprocessed value, 0.
    ///
    /// @param[in] sample x, in the range of the samples; not negative when the preprocessor is
    ///            absent.
    /// @return the preprocessed sample and whether it is a reference sample.
    constexpr PreprocessedSample process(std::int64_t sample) noexcept {
        internal::assert_in_range(sample, sample_min(params_.resolution, params_.sense),
                                  sample_max(params_.resolution, params_.sense));
        PreprocessedSample out;
        out.is_reference = next_is_reference();
        if (params_.preprocessor == PreprocessorMode::Absent) {
            out.delta = static_cast<std::uint32_t>(sample);
        } else {
            const std::int64_t predicted = predicted_value(sample);
            out.delta = map_error(predicted, sample, params_.resolution, params_.sense);
        }
        previous_ = sample;
        schedule_.advance();
        return out;
    }

  private:
    /// @param[in] sample the sample about to be processed.
    /// @return the predicted value, for a preprocessor that is not absent.
    [[nodiscard]] constexpr std::int64_t predicted_value(std::int64_t sample) const noexcept {
        if (params_.preprocessor == PreprocessorMode::Bypass) {
            return 0;
        }
        return schedule_.is_interval_start() ? sample : previous_;
    }

    Params params_{};
    SampleSchedule schedule_{};
    std::int64_t previous_ = 0;
};

/// @req 4.2 G120 5.4 The postprocessor of the decompressor: inverse of Preprocessor.
class Postprocessor {
  public:
    /// @param[in] params valid parameters (validate_params).
    constexpr void init(const Params &params) noexcept {
        internal::assert_precondition(validate_params(params) == Status::Ok);
        params_ = params;
        schedule_.init(params.block_size, params.reference_interval);
        previous_ = 0;
    }

    /// @return where the next sample is.
    [[nodiscard]] constexpr const SampleSchedule &schedule() const noexcept { return schedule_; }

    /// @return whether the next sample is a reference sample: it is given to reference(), the
    ///         others to sample().
    [[nodiscard]] constexpr bool next_is_reference() const noexcept {
        return uses_reference_samples(params_.preprocessor) && schedule_.is_interval_start();
    }

    /// Takes the next sample when it is a reference sample.
    ///
    /// @param[in] sample the uncoded reference sample, in the range of the samples.
    /// @return the sample, which is the reference sample itself.
    constexpr std::int64_t reference(std::int64_t sample) noexcept {
        internal::assert_precondition(next_is_reference());
        internal::assert_in_range(sample, sample_min(params_.resolution, params_.sense),
                                  sample_max(params_.resolution, params_.sense));
        previous_ = sample;
        schedule_.advance();
        return sample;
    }

    /// Takes the next sample when it is not a reference sample.
    ///
    /// @param[in] delta the preprocessed sample, 0 to 2^n - 1.
    /// @return the sample x.
    constexpr std::int64_t sample(std::uint32_t delta) noexcept {
        internal::assert_precondition(!next_is_reference());
        std::int64_t out = 0;
        if (params_.preprocessor == PreprocessorMode::Absent) {
            out = delta;
        } else {
            const std::int64_t predicted =
                params_.preprocessor == PreprocessorMode::Bypass ? 0 : previous_;
            out = unmap_error(predicted, delta, params_.resolution, params_.sense);
        }
        previous_ = out;
        schedule_.advance();
        return out;
    }

  private:
    Params params_{};
    SampleSchedule schedule_{};
    std::int64_t previous_ = 0;
};

} // namespace ccsds121

#endif // CCSDS121X0B3_CORE_PREDICTOR_HPP
