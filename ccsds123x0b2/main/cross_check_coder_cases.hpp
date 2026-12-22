// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Exchange cases aimed at the sample-adaptive coder (5.4.3.2) and the block-adaptive coder
// (5.4.3.4 and CCSDS 121.0-B-2). Many are built from chosen mapped quantizer indices (NX = 1,
// previous-sample predictor), which gives the entropy coder exactly the sequence wanted. Tool
// code: the STL is used freely.
#ifndef CCSDS123X0B2_MAIN_CROSS_CHECK_CODER_CASES_HPP
#define CCSDS123X0B2_MAIN_CROSS_CHECK_CODER_CASES_HPP

#include "cross_check_hybrid_cases.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace cross_check {
namespace sample_adaptive {

/// D = 2 with mapped quantizer indices that are large on average.
inline void depth_two_cases(const Emit &emit) {
    Random random(0xD2D2);
    struct Variant {
        std::uint32_t ny;
        std::uint32_t nz;
        bool is_signed;
        bool sequential;
        unsigned unary_limit;
        unsigned count_exponent;
        unsigned counter_size;
        unsigned quiet_one_in; ///< 0: every index is 3
    };
    constexpr std::array<Variant, 6> kVariants = {{{40, 1, false, true, 18, 1, 6, 0},
                                                   {200, 3, true, false, 8, 1, 4, 0},
                                                   {300, 2, false, false, 32, 8, 9, 0},
                                                   {500, 1, true, true, 18, 4, 6, 9},
                                                   {400, 4, false, true, 9, 2, 5, 3},
                                                   {120, 5, false, false, 16, 1, 11, 4}}};
    for (const Variant &v : kVariants) {
        Case c("sample_adaptive_d2",
               {.nx = 1, .ny = v.ny, .nz = v.nz, .depth = 2, .is_signed = v.is_signed});
        c.previous_sample_predictor();
        if (v.sequential) {
            c.band_sequential();
        } else {
            c.band_interleaved(v.nz);
        }
        c.encoding.sample_adaptive.unary_length_limit = static_cast<std::uint8_t>(v.unary_limit);
        c.encoding.sample_adaptive.initial_count_exponent =
            static_cast<std::uint8_t>(v.count_exponent);
        c.encoding.sample_adaptive.rescaling_counter_size =
            static_cast<std::uint8_t>(v.counter_size);
        std::vector<std::uint32_t> mapped;
        for (std::size_t i = 0; i < c.samples.size(); ++i) {
            const bool quiet = v.quiet_one_in != 0U && random.chance(v.quiet_one_in);
            mapped.push_back(quiet ? static_cast<std::uint32_t>(random.below(3)) : 3U);
        }
        from_mapped_indices(c, std::move(mapped));
        finish(c, random);
        emit(c);
    }
    // The same state reached from two-dimensional images, with and without losses.
    for (unsigned variant = 0; variant < 3U; ++variant) {
        Case c("sample_adaptive_d2",
               {.nx = 9, .ny = 20, .nz = 4, .depth = 2, .is_signed = variant == 1U});
        synthesize(c, variant == 2U ? Data::Extremes : Data::Checker, random);
        if (variant == 2U) {
            fidelity(c, FidelityMethod::AbsoluteOnly, 1, 0);
        }
        c.predictor.prediction_bands = static_cast<std::uint8_t>(variant);
        finish(c, random);
        emit(c);
    }
}

/// Accumulator initialization values over their whole range, also where equation (59) takes its
/// second line (k'' above 30 - D), as constants and as tables in and outside the header.
inline void initial_value_cases(const Emit &emit) {
    Random random(0x1A17);
    constexpr std::array<unsigned, 12> kDepths = {3, 8, 14, 15, 16, 17, 20, 24, 29, 30, 31, 32};
    unsigned number = 0;
    for (const unsigned depth : kDepths) {
        const unsigned values = std::min(depth - 2U, 14U) + 1U;
        Case c("sample_adaptive_init", {.nx = 3,
                                        .ny = 6,
                                        .nz = 2U * values,
                                        .depth = depth,
                                        .is_signed = (number % 2U) != 0U});
        synthesize(c, (number % 3U) == 0U ? Data::Uniform : Data::Noisy, random);
        c.encoding.sample_adaptive.use_accumulator_constant = false;
        c.encoding.sample_adaptive.initial_count_exponent =
            static_cast<std::uint8_t>(1U + random.below(8));
        c.encoding.sample_adaptive.rescaling_counter_size = 11;
        for (std::uint32_t z = 0; z < c.image.nz; ++z) {
            c.accumulator_table.push_back(static_cast<std::uint8_t>(z % values));
        }
        c.band_interleaved(1U + static_cast<std::uint32_t>(random.below(c.image.nz)));
        finish(c, random);
        c.header.accumulator_init_table_flag = (number % 2U) == 0U;
        emit(c);
        ++number;
    }
    for (const unsigned depth : {2U, 16U, 18U, 32U}) {
        Case c("sample_adaptive_init", {.nx = 7, .ny = 9, .nz = 3, .depth = depth});
        synthesize(c, Data::Smooth, random);
        c.encoding.sample_adaptive.accumulator_constant =
            static_cast<std::uint8_t>(std::min(depth - 2U, 14U));
        c.encoding.sample_adaptive.initial_count_exponent = 8;
        c.encoding.sample_adaptive.rescaling_counter_size = 9;
        finish(c, random);
        emit(c);
    }
}

/// Quotients floor(j / 2^k) just below, at and above the unary length limit. With NY = 2 the
/// code parameter of the one coded index of a band is k'_z.
inline void unary_limit_cases(const Emit &emit) {
    Random random(0x0111);
    struct Variant {
        unsigned depth;
        unsigned unary_limit;
    };
    constexpr std::array<Variant, 7> kVariants = {
        {{32, 8}, {32, 31}, {32, 32}, {16, 8}, {16, 18}, {31, 9}, {12, 32}}};
    for (const Variant &v : kVariants) {
        const unsigned values = std::min(v.depth - 2U, 14U) + 1U;
        constexpr unsigned kQuotients = 5;
        Case c("sample_adaptive_limit",
               {.nx = 1, .ny = 2, .nz = values * kQuotients, .depth = v.depth});
        c.previous_sample_predictor();
        c.encoding.sample_adaptive.use_accumulator_constant = false;
        c.encoding.sample_adaptive.unary_length_limit = static_cast<std::uint8_t>(v.unary_limit);
        c.encoding.sample_adaptive.initial_count_exponent = 6;
        c.encoding.sample_adaptive.rescaling_counter_size = 8;
        const std::uint64_t largest = (std::uint64_t{1} << v.depth) - 1U;
        std::vector<std::uint32_t> mapped;
        for (std::uint32_t z = 0; z < c.image.nz; ++z) {
            const unsigned init = z % values;
            c.accumulator_table.push_back(static_cast<std::uint8_t>(init));
            const unsigned k = init + v.depth <= 30U ? init : 2U * init + v.depth - 30U;
            const std::array<std::uint64_t, kQuotients> quotients = {
                v.unary_limit - 1U, v.unary_limit, v.unary_limit + 1U, 0U, largest >> k};
            const std::uint64_t j =
                (quotients[z / values] << k) + ((z % 2U) != 0U ? (std::uint64_t{1} << k) - 1U : 0U);
            mapped.push_back(static_cast<std::uint32_t>(random.below(largest + 1U)));
            mapped.push_back(static_cast<std::uint32_t>(std::min(j, largest)));
        }
        from_mapped_indices(c, std::move(mapped));
        c.band_sequential();
        finish(c, random);
        emit(c);
    }
}

/// Long bands with the largest rescaling counter size, so that the statistics are rescaled with
/// it, and with the smallest, so that they are rescaled all the time.
inline void rescaling_cases(const Emit &emit) {
    Random random(0x5CA1E);
    struct Variant {
        std::uint32_t nx;
        std::uint32_t ny;
        unsigned depth;
        unsigned count_exponent;
        unsigned counter_size;
        Data data;
    };
    constexpr std::array<Variant, 5> kVariants = {{{1, 5000, 16, 1, 11, Data::Noisy},
                                                   {50, 90, 32, 8, 11, Data::Uniform},
                                                   {13, 400, 12, 8, 9, Data::Spikes},
                                                   {64, 70, 8, 1, 4, Data::Steps},
                                                   {1, 4200, 32, 8, 11, Data::Extremes}}};
    for (const Variant &v : kVariants) {
        Case c("sample_adaptive_long", {.nx = v.nx, .ny = v.ny, .nz = 2, .depth = v.depth});
        synthesize(c, v.data, random);
        c.encoding.sample_adaptive.initial_count_exponent =
            static_cast<std::uint8_t>(v.count_exponent);
        c.encoding.sample_adaptive.rescaling_counter_size =
            static_cast<std::uint8_t>(v.counter_size);
        c.band_interleaved(2);
        finish(c, random);
        emit(c);
    }
}

} // namespace sample_adaptive

namespace block {

/// A sequence of blocks of J mapped quantizer indices, built one block at a time.
class Blocks {
  public:
    Blocks(unsigned block_size, unsigned depth, Random &random)
        : size_(block_size), largest_((std::uint64_t{1} << depth) - 1U), random_(random) {}

    /// Appends all-zeros blocks.
    void zeros(unsigned count) {
        values_.insert(values_.end(), std::size_t{count} * size_, 0U);
        position_ += count;
    }

    /// Appends a block that is not all zeros: mostly small indices, sometimes any.
    void busy() {
        const std::uint64_t scale = random_.chance(5) ? largest_ + 1U : 1U + random_.below(6);
        std::vector<std::uint32_t> block(size_);
        std::generate(block.begin(), block.end(), [this, scale]() {
            return static_cast<std::uint32_t>(random_.below(std::min(scale, largest_ + 1U)));
        });
        block[static_cast<std::size_t>(random_.below(size_))] |= 1U;
        add(block);
    }

    /// Appends one block of J values.
    void add(const std::vector<std::uint32_t> &block) {
        values_.insert(values_.end(), block.begin(), block.end());
        ++position_;
    }

    /// Appends a block whose every value is drawn from low to high - 1.
    void uniform(std::uint64_t low, std::uint64_t high) {
        std::vector<std::uint32_t> block(size_);
        std::generate(block.begin(), block.end(), [this, low, high]() {
            return static_cast<std::uint32_t>(
                std::min(largest_, low + random_.below(std::max<std::uint64_t>(high - low, 1U))));
        });
        add(block);
    }

    /// @return the number of blocks so far.
    [[nodiscard]] std::uint64_t position() const { return position_; }

    /// @return the values so far.
    [[nodiscard]] const std::vector<std::uint32_t> &values() const { return values_; }

    [[nodiscard]] unsigned size() const { return size_; }

  private:
    unsigned size_;
    std::uint64_t largest_;
    Random &random_;
    std::vector<std::uint32_t> values_;
    std::uint64_t position_ = 0;
};

/// Makes the image that gives a sequence of mapped indices: NX = 1, the bands in BSQ order, so
/// that the entropy coder input sequence is the sequence, padded with zeros to a whole image.
///
/// @param[in] values the sequence; its length is divided over the bands.
/// @param[in] bands NZ, or 0 for the fewest bands that keep NY at most 65536.
inline Case image_of_sequence(const std::string &stem, std::vector<std::uint32_t> values,
                              unsigned depth, std::uint32_t bands, bool is_signed) {
    if (bands == 0U) {
        bands = static_cast<std::uint32_t>((values.size() + 65535U) / 65536U);
    }
    const auto ny = static_cast<std::uint32_t>((values.size() + bands - 1U) / bands);
    Case c(stem, {.nx = 1, .ny = ny, .nz = bands, .depth = depth, .is_signed = is_signed});
    c.previous_sample_predictor();
    c.band_sequential();
    c.coder(EntropyCoderType::BlockAdaptive);
    from_mapped_indices(c, std::move(values));
    return c;
}

inline void set_block_coder(Case &c, unsigned block_size, unsigned interval) {
    c.encoding.block_adaptive.block_size = static_cast<std::uint8_t>(block_size);
    c.encoding.block_adaptive.reference_sample_interval = static_cast<std::uint16_t>(interval);
}

/// Runs of all-zeros blocks of every length, both inside a segment of 64 blocks and up to its
/// end, with r = 4096.
inline void zero_run_cases(const Emit &emit) {
    Random random(0x2E20);
    for (const unsigned block_size : {8U, 16U, 32U, 64U}) {
        std::vector<unsigned> lengths;
        for (unsigned count = 1; count <= 63U; ++count) {
            // the short block sizes take every length, the others a few
            if (block_size <= 16U || count <= 9U || count >= 60U) {
                lengths.push_back(count);
            }
        }
        for (std::size_t i = lengths.size(); i > 1U; --i) {
            std::swap(lengths[i - 1U], lengths[static_cast<std::size_t>(random.below(i))]);
        }
        Blocks blocks(block_size, 16, random);
        blocks.busy();
        for (const unsigned count : lengths) { // runs that a block follows in the same segment
            while (blocks.position() % 64U + count > 63U) {
                blocks.busy();
            }
            blocks.zeros(count);
            blocks.busy();
        }
        for (const unsigned count : {1U, 2U, 3U, 4U, 5U, 6U, 63U, 64U}) { // up to the end
            while (blocks.position() % 64U != (64U - count) % 64U) {
                blocks.busy();
            }
            blocks.zeros(count);
            blocks.busy();
        }
        blocks.zeros(200); // a run over several segments
        blocks.busy();
        Case c = image_of_sequence("block_zero_runs", blocks.values(), 16, 0, false);
        set_block_coder(c, block_size, 4096);
        c.encoding.output_word_size = static_cast<std::uint8_t>(1U + random.below(8));
        finish(c, random);
        emit(c);
    }
}

/// Reference sample intervals of many lengths, with all-zeros runs that cross segment and
/// interval boundaries.
inline void interval_cases(const Emit &emit) {
    Random random(0x1274);
    constexpr std::array<unsigned, 17> kIntervals = {1,  2,  3,   4,   5,   6,   63,   64,  65,
                                                     66, 69, 127, 128, 129, 200, 4095, 4096};
    for (const unsigned interval : kIntervals) {
        const std::uint64_t wanted = interval > 1000U ? 2U * interval + 140U : 5U * interval + 70U;
        Blocks blocks(8, 8, random);
        while (blocks.position() < wanted) {
            const std::uint64_t kind = random.below(5);
            if (kind == 0U) {
                blocks.busy();
            } else if (kind == 1U) {
                blocks.zeros(1U + static_cast<unsigned>(random.below(7)));
                blocks.busy();
            } else if (kind == 2U) {
                blocks.zeros(1U + static_cast<unsigned>(random.below(140)));
                blocks.busy();
            } else {
                // zeros up to just around the next interval boundary
                const std::uint64_t left = interval - blocks.position() % interval;
                const std::int64_t count =
                    static_cast<std::int64_t>(std::min<std::uint64_t>(left, 130U)) +
                    random.between(-2, 6);
                blocks.zeros(static_cast<unsigned>(std::max<std::int64_t>(count, 1)));
                blocks.busy();
            }
        }
        Case c = image_of_sequence("block_interval", blocks.values(), 8, interval > 1000U ? 2U : 1U,
                                   interval % 2U == 0U);
        set_block_coder(c, 8, interval);
        finish(c, random);
        emit(c);
    }
}

/// Zero runs that cross band boundaries (BSQ) and frame boundaries (BI) that do not fall on a
/// block boundary, with intervals shorter than a band or a frame.
inline void unit_boundary_cases(const Emit &emit) {
    Random random(0xB0B0);
    struct Variant {
        std::uint32_t nx;
        std::uint32_t ny;
        std::uint32_t nz;
        unsigned block_size;
        unsigned interval;
        bool sequential;
    };
    constexpr std::array<Variant, 8> kVariants = {{{1, 100, 9, 8, 7, true},
                                                   {1, 64, 8, 8, 100, true},
                                                   {13, 31, 6, 16, 3, true},
                                                   {1, 1000, 4, 16, 4096, true},
                                                   {7, 90, 3, 8, 5, false},
                                                   {5, 200, 5, 16, 70, false},
                                                   {33, 40, 2, 32, 9, false},
                                                   {3, 500, 7, 64, 2, false}}};
    for (const Variant &v : kVariants) {
        Case c("block_boundaries", {.nx = v.nx, .ny = v.ny, .nz = v.nz, .depth = 12});
        c.coder(EntropyCoderType::BlockAdaptive);
        set_block_coder(c, v.block_size, v.interval);
        if (v.sequential) {
            c.band_sequential();
        } else {
            c.band_interleaved(1U + static_cast<std::uint32_t>(random.below(v.nz)));
        }
        // A constant image with a few changes: almost every mapped index is zero.
        c.previous_sample_predictor();
        if (v.nx > 1U) {
            c.predictor.mode = PredictionMode::Reduced;
            c.predictor.local_sum_type = LocalSumType::WideColumn;
        }
        std::fill(c.samples.begin(), c.samples.end(), c.middle());
        const std::size_t changes = 2U + c.samples.size() / 300U;
        for (std::size_t i = 0; i < changes; ++i) {
            const auto at = static_cast<std::size_t>(random.below(c.samples.size()));
            c.samples[at] = c.middle() + random.between(-40, 40);
        }
        finish(c, random);
        emit(c);
    }
}

/// Sequences that end in all-zeros blocks before a segment end, with and without padding.
inline void end_cases(const Emit &emit) {
    Random random(0xE4D);
    struct Variant {
        unsigned block_size;
        unsigned zero_blocks;
        unsigned missing; ///< samples that the padding of the last block adds
        unsigned interval;
    };
    constexpr std::array<Variant, 10> kVariants = {{{8, 1, 0, 4096},
                                                    {8, 4, 3, 4096},
                                                    {8, 5, 0, 4096},
                                                    {8, 5, 7, 4096},
                                                    {16, 6, 1, 4096},
                                                    {16, 63, 9, 4096},
                                                    {32, 2, 31, 10},
                                                    {8, 12, 5, 70},
                                                    {64, 5, 63, 4096},
                                                    {8, 64, 2, 4096}}};
    for (const Variant &v : kVariants) {
        Blocks blocks(v.block_size, 10, random);
        const unsigned before = 1U + static_cast<unsigned>(random.below(5));
        for (unsigned i = 0; i < before; ++i) {
            blocks.busy();
        }
        blocks.zeros(v.zero_blocks);
        std::vector<std::uint32_t> values = blocks.values();
        values.resize(values.size() - v.missing);
        Case c = image_of_sequence("block_end", std::move(values), 10, 1, false);
        set_block_coder(c, v.block_size, v.interval);
        finish(c, random);
        emit(c);
    }
}

/// For every identifier width, blocks in which each sample-splitting option k is the shortest,
/// blocks for no compression and for the second extension.
inline void option_cases(const Emit &emit) {
    Random random(0x0975);
    struct Variant {
        unsigned depth;
        unsigned block_size;
    };
    constexpr std::array<Variant, 10> kVariants = {{{5, 8},
                                                    {7, 64},
                                                    {8, 16},
                                                    {9, 32},
                                                    {16, 8},
                                                    {16, 64},
                                                    {17, 16},
                                                    {24, 32},
                                                    {32, 8},
                                                    {32, 64}}};
    for (const Variant &v : kVariants) {
        const unsigned splits = v.depth <= 8U ? 6U : (v.depth <= 16U ? 14U : 30U);
        const std::uint64_t top = std::uint64_t{1} << v.depth;
        Blocks blocks(v.block_size, v.depth, random);
        for (unsigned round = 0; round < 3U; ++round) {
            for (unsigned k = 0; k < std::min(splits, v.depth); ++k) {
                const std::uint64_t unit = std::uint64_t{1} << k;
                blocks.uniform(round == 0U ? unit : 0U, std::min(top, (2U + round) * unit));
            }
            blocks.uniform(0, top);        // no compression
            blocks.uniform(top - 3U, top); // the largest values
            blocks.uniform(0, 2);          // the second extension
            std::vector<std::uint32_t> pairs(v.block_size, 0U);
            for (std::size_t i = round; i < pairs.size(); i += 7U) {
                pairs[i] = static_cast<std::uint32_t>(1U + random.below(3U + 9U * round));
            }
            pairs[0] |= 1U;
            blocks.add(pairs);
        }
        Case c =
            image_of_sequence("block_options", blocks.values(), v.depth, 1, v.depth % 2U == 1U);
        set_block_coder(c, v.block_size, 4096);
        finish(c, random);
        emit(c);
    }
}

/// D of 2, 3 and 4, with the Basic and the Restricted set of code options.
inline void low_depth_cases(const Emit &emit) {
    Random random(0x10D);
    for (const unsigned depth : {2U, 3U, 4U}) {
        for (const bool restricted : {false, true}) {
            for (const unsigned block_size : {8U, 16U}) {
                Blocks blocks(block_size, depth, random);
                const std::uint64_t top = std::uint64_t{1} << depth;
                for (unsigned i = 0; i < 220U; ++i) {
                    const std::uint64_t kind = random.below(6);
                    if (kind == 0U) {
                        blocks.zeros(1U + static_cast<unsigned>(random.below(7)));
                    } else if (kind == 1U) {
                        blocks.uniform(0, top);
                    } else if (kind == 2U) {
                        blocks.uniform(top - 2U, top);
                    } else {
                        // sparse: each value is zero with a chance that grows with the kind
                        std::vector<std::uint32_t> block(block_size, 0U);
                        for (std::uint32_t &value : block) {
                            if (random.chance(kind - 1U)) {
                                value = static_cast<std::uint32_t>(
                                    random.below(1U + random.below(top)));
                            }
                        }
                        block[0] |= 1U;
                        blocks.add(block);
                    }
                }
                Case c = image_of_sequence("block_low_depth", blocks.values(), depth, 1,
                                           block_size == 16U);
                set_block_coder(c, block_size, 1U + static_cast<unsigned>(random.below(4096)));
                c.encoding.block_adaptive.restricted_code_options = restricted;
                finish(c, random);
                emit(c);
            }
        }
    }
}

/// Blocks in which two or more options have the same length.
inline void tie_cases(const Emit &emit) {
    Random random(0x71E);
    for (const unsigned depth : {3U, 6U, 8U, 16U, 32U}) {
        constexpr unsigned kBlockSize = 8;
        Blocks blocks(kBlockSize, depth, random);
        const std::uint64_t top = std::uint64_t{1} << depth;
        for (std::uint64_t level = 1; level < std::min<std::uint64_t>(top, 40U); ++level) {
            blocks.add(std::vector<std::uint32_t>(kBlockSize, static_cast<std::uint32_t>(level)));
        }
        for (unsigned i = 0; i < 400U; ++i) {
            const std::uint64_t range =
                std::min<std::uint64_t>(top, std::uint64_t{2} << random.below(std::min(depth, 7U)));
            std::vector<std::uint32_t> block(kBlockSize);
            std::generate(block.begin(), block.end(), [&random, range]() {
                return static_cast<std::uint32_t>(random.below(range));
            });
            block[0] |= 1U;
            blocks.add(block);
        }
        Case c = image_of_sequence("block_equal_lengths", blocks.values(), depth, 1, false);
        set_block_coder(c, kBlockSize, 4096);
        finish(c, random);
        emit(c);
    }
}

} // namespace block

inline void coder_cases(const Emit &emit) {
    sample_adaptive::depth_two_cases(emit);
    sample_adaptive::initial_value_cases(emit);
    sample_adaptive::unary_limit_cases(emit);
    sample_adaptive::rescaling_cases(emit);
    block::zero_run_cases(emit);
    block::interval_cases(emit);
    block::unit_boundary_cases(emit);
    block::end_cases(emit);
    block::option_cases(emit);
    block::low_depth_cases(emit);
    block::tie_cases(emit);
}

} // namespace cross_check

#endif // CCSDS123X0B2_MAIN_CROSS_CHECK_CODER_CASES_HPP
