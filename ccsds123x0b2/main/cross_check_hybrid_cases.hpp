// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Exchange cases aimed at the hybrid entropy coder (5.4.3.3). With NX = 1, NY = 2 and the
// previous-sample predictor, every band has exactly one mapped quantizer index that uses the
// statistics, delta_z(1), and its initial accumulator value is free: so every band can send one
// chosen symbol to a chosen code. The shapes of the low-entropy codes are taken from the tables
// of the library (only to choose the cases). Tool code: the STL is used freely.
#ifndef CCSDS123X0B2_MAIN_CROSS_CHECK_HYBRID_CASES_HPP
#define CCSDS123X0B2_MAIN_CROSS_CHECK_HYBRID_CASES_HPP

#include "cross_check_support.hpp"

#include <ccsds123x0b2/core/hybrid_statistics.hpp>

#include <cstddef>
#include <cstdint>
#include <numeric>
#include <string>
#include <vector>

namespace cross_check {

/// Receives a finished case, whose name is a stem that the receiver completes.
using Emit = std::function<void(Case &)>;

/// Completes a case: default header options, error limit values and accumulator values.
inline void finish(Case &c, Random &random) {
    default_header_options(c);
    default_limits(c, random);
    default_hybrid_accumulators(c, random);
}

namespace hybrid {

inline constexpr unsigned kCodes = 16;

/// A mapped quantizer index at t = 1 with the initial accumulator value that gives it the
/// statistics Sigma(1) = sigma.
struct OneSample {
    std::uint64_t sigma = 0;
    std::uint32_t mapped = 0;
};

/// @return Gamma(1) for an initial count exponent whose counter does not rescale at t = 1.
inline std::uint64_t first_counter(unsigned count_exponent) {
    return (std::uint64_t{1} << count_exponent) + 1U;
}

/// @return the smallest Sigma(1) that is not below T_i Gamma / 2^14.
inline std::uint64_t threshold_sigma(unsigned code, std::uint64_t counter) {
    const std::uint64_t product = ccsds123::internal::kLowEntropyThreshold[code] * counter;
    return (product + 16383U) / 16384U;
}

/// @return the values of Sigma(1) that select a low-entropy code, [low, high).
inline std::pair<std::uint64_t, std::uint64_t> sigma_range(unsigned code, std::uint64_t counter) {
    const std::uint64_t low = code + 1U == kCodes ? 0U : threshold_sigma(code + 1U, counter);
    return {low, threshold_sigma(code, counter)};
}

/// A symbol for a code: delta_z(1) = mapped with some Sigma(1) that selects the code. The value
/// must satisfy 4 mapped < the upper end of the range of the code.
inline OneSample for_code(unsigned code, std::uint32_t mapped, std::uint64_t counter,
                          Random &random) {
    const auto [low, high] = sigma_range(code, counter);
    const std::uint64_t floor = std::max<std::uint64_t>(low, 4U * std::uint64_t{mapped});
    if (floor >= high) {
        static_cast<void>(std::fprintf(stderr, "no Sigma for code %u and index %u\n", code,
                                       static_cast<unsigned>(mapped)));
        std::abort();
    }
    return {.sigma = floor + random.below(high - floor), .mapped = mapped};
}

/// Builds the image of a list of one-sample bands. The shape has NX = 1, NY = 2 and one band per
/// entry.
///
/// @param[in] list at most 65536 entries, at least one.
/// @param[in] depth D.
/// @param[in] count_exponent gamma0.
/// @param[in] counter_size gamma*, with 2^(gamma* - 1) above 2^gamma0.
inline Case one_sample_bands(const std::string &stem, const std::vector<OneSample> &list,
                             unsigned depth, unsigned count_exponent, unsigned counter_size,
                             Random &random) {
    Case c(stem, {.nx = 1,
                  .ny = 2,
                  .nz = static_cast<std::uint32_t>(list.size()),
                  .depth = depth,
                  .is_signed = random.chance(4)});
    c.previous_sample_predictor();
    c.coder(EntropyCoderType::Hybrid);
    c.encoding.hybrid.initial_count_exponent = static_cast<std::uint8_t>(count_exponent);
    c.encoding.hybrid.rescaling_counter_size = static_cast<std::uint8_t>(counter_size);
    std::vector<std::uint32_t> mapped;
    const std::uint64_t limit = std::uint64_t{1} << (depth + count_exponent);
    const std::uint64_t largest = (std::uint64_t{1} << depth) - 1U;
    for (const OneSample &one : list) {
        const std::uint64_t added = 4U * std::uint64_t{one.mapped};
        if (one.sigma < added || one.sigma - added >= limit || one.mapped > largest) {
            static_cast<void>(
                std::fprintf(stderr, "%s: Sigma(1) cannot be reached\n", stem.c_str()));
            std::abort();
        }
        c.hybrid_accumulators.push_back(one.sigma - added);
        mapped.push_back(
            static_cast<std::uint32_t>(random.below(std::min<std::uint64_t>(largest + 1U, 200U))));
        mapped.push_back(one.mapped);
    }
    from_mapped_indices(c, std::move(mapped));
    return c;
}

/// @return the symbols of a proper prefix of a code, in the order in which they are appended.
inline std::vector<std::uint32_t> prefix_symbols(unsigned code, unsigned prefix) {
    const ccsds123::internal::LowEntropyLayout &layout =
        ccsds123::internal::kLowEntropyLayouts[code];
    std::vector<std::uint32_t> symbols;
    while (prefix != 0U) {
        const ccsds123::internal::LowEntropyPrefix &last =
            ccsds123::internal::kLowEntropyTables.prefixes[layout.first_prefix + prefix];
        symbols.push_back(last.last_symbol);
        prefix = last.shorter;
    }
    std::reverse(symbols.begin(), symbols.end());
    return symbols;
}

/// Merges one sequence per code into one, keeping the order inside each sequence.
inline std::vector<OneSample> interleave(const std::vector<std::vector<OneSample>> &parts,
                                         Random &random) {
    std::vector<OneSample> merged;
    std::array<std::size_t, kCodes> next{};
    std::size_t left = std::accumulate(
        parts.begin(), parts.end(), std::size_t{0},
        [](std::size_t sum, const std::vector<OneSample> &part) { return sum + part.size(); });
    while (left > 0U) {
        std::uint64_t chosen = random.below(left);
        for (std::size_t i = 0; i < parts.size(); ++i) {
            const std::size_t rest = parts[i].size() - next[i];
            if (chosen < rest) {
                merged.push_back(parts[i][next[i]++]);
                break;
            }
            chosen -= rest;
        }
        --left;
    }
    return merged;
}

/// Varies the options that do not change how the one-sample bands are coded.
inline void vary_container(Case &c, Random &random) {
    c.encoding.output_word_size = static_cast<std::uint8_t>(1U + random.below(8));
    c.encoding.hybrid.unary_length_limit = static_cast<std::uint8_t>(8U + random.below(25));
    if (random.chance(2)) {
        c.band_sequential();
    } else {
        c.band_interleaved(1U + static_cast<std::uint32_t>(random.below(c.image.nz)));
    }
}

/// Images whose 16 active prefixes at the end of the body are chosen, so that the flush word of
/// every proper prefix of codes 0 to 14, and many of code 15, appear in some compressed image.
inline void tail_cases(const Emit &emit) {
    Random random(0x7A11);
    constexpr unsigned kImages = 96;
    constexpr std::array<unsigned, 11> kLongPrefixes = {90,  100, 127, 128, 150, 170,
                                                        200, 222, 253, 254, 255};
    for (unsigned image = 0; image < kImages; ++image) {
        const unsigned count_exponent = 8;
        const std::uint64_t counter = first_counter(count_exponent);
        std::vector<std::vector<OneSample>> parts(kCodes);
        for (unsigned code = 0; code < kCodes; ++code) {
            const unsigned prefixes = ccsds123::internal::kLowEntropyLayouts[code].prefixes;
            unsigned prefix =
                image < prefixes ? image : static_cast<unsigned>(random.below(prefixes));
            if (code == 15U) {
                prefix = image < 85U ? image : kLongPrefixes[image - 85U];
            }
            for (const std::uint32_t symbol : prefix_symbols(code, prefix)) {
                parts[code].push_back(for_code(code, symbol, counter, random));
            }
        }
        std::vector<OneSample> list = interleave(parts, random);
        if (list.empty()) {
            list.push_back(for_code(0, 0, counter, random));
            list.back() = {.sigma = threshold_sigma(0, counter), .mapped = 3}; // high entropy
        }
        constexpr std::array<unsigned, 4> kDepths = {8, 9, 12, 16};
        Case c = one_sample_bands("hybrid_tail", list, random.pick(kDepths), count_exponent,
                                  9U + static_cast<unsigned>(random.below(3)), random);
        vary_container(c, random);
        finish(c, random);
        emit(c);
    }
}

/// Images in which every input codeword of every low-entropy code is completed once.
inline void codeword_cases(const Emit &emit) {
    Random random(0xC0DE);
    for (const unsigned depth : {8U, 32U}) {
        const unsigned count_exponent = 8;
        const std::uint64_t counter = first_counter(count_exponent);
        std::vector<std::vector<std::vector<OneSample>>> words(kCodes);
        std::vector<std::pair<unsigned, std::size_t>> order;
        for (unsigned code = 0; code < kCodes; ++code) {
            const ccsds123::internal::LowEntropyLayout &layout =
                ccsds123::internal::kLowEntropyLayouts[code];
            const std::uint32_t limit = ccsds123::internal::kLowEntropyInputLimit[code];
            for (unsigned prefix = 0; prefix < layout.prefixes; ++prefix) {
                for (unsigned symbol = 0; symbol < layout.symbols; ++symbol) {
                    const ccsds123::internal::LowEntropyStep &step =
                        ccsds123::internal::kLowEntropyTables
                            .steps[layout.first_step + prefix * layout.symbols + symbol];
                    if (step.output.length == 0U) {
                        continue;
                    }
                    std::vector<std::uint32_t> symbols = prefix_symbols(code, prefix);
                    symbols.push_back(symbol);
                    std::vector<OneSample> word;
                    for (const std::uint32_t input : symbols) {
                        std::uint32_t mapped = input;
                        if (input > limit) { // the escape symbol
                            const std::uint64_t high = sigma_range(code, counter).second;
                            const std::uint64_t room = (high - 1U) / 4U - limit;
                            mapped = static_cast<std::uint32_t>(
                                limit + 1U +
                                random.below(std::min<std::uint64_t>(room, 255U - limit - 1U)));
                        }
                        word.push_back(for_code(code, mapped, counter, random));
                    }
                    order.emplace_back(code, words[code].size());
                    words[code].push_back(std::move(word));
                }
            }
        }
        for (std::size_t i = order.size(); i > 1U; --i) {
            std::swap(order[i - 1U], order[static_cast<std::size_t>(random.below(i))]);
        }
        std::vector<OneSample> list;
        for (const auto &[code, index] : order) {
            list.insert(list.end(), words[code][index].begin(), words[code][index].end());
        }
        Case c = one_sample_bands("hybrid_codewords", list, depth, count_exponent, 10, random);
        c.encoding.output_word_size = depth == 8U ? 1U : 8U;
        if (depth == 8U) {
            c.band_sequential();
        } else {
            c.band_interleaved(c.image.nz);
        }
        finish(c, random);
        emit(c);
    }
}

/// Statistics just below and just at every threshold T_i Gamma / 2^14, for several Gamma.
inline void threshold_cases(const Emit &emit) {
    Random random(0x7123);
    for (const unsigned count_exponent : {1U, 3U, 5U, 8U}) {
        const std::uint64_t counter = first_counter(count_exponent);
        std::vector<OneSample> list;
        for (unsigned code = 0; code < kCodes; ++code) {
            const std::uint64_t threshold = threshold_sigma(code, counter);
            for (const std::uint64_t sigma : {threshold - 1U, threshold, threshold + 1U}) {
                // zero, a value near the input symbol limits, and the largest that fits
                const std::uint64_t most = std::min<std::uint64_t>(sigma / 4U, 65535U);
                const std::uint64_t middle = std::min<std::uint64_t>(
                    most, ccsds123::internal::kLowEntropyInputLimit[code] + 2U);
                for (const std::uint64_t mapped : {std::uint64_t{0}, middle, most}) {
                    list.push_back({.sigma = sigma, .mapped = static_cast<std::uint32_t>(mapped)});
                }
            }
        }
        // Sigma(0) must be below 2^(D + gamma0): a large D makes every value reachable.
        Case c = one_sample_bands("hybrid_thresholds", list, 16, count_exponent,
                                  std::max(4U, count_exponent + 2U), random);
        vary_container(c, random);
        finish(c, random);
        emit(c);
    }
}

/// Images in which the statistics meet T_3 Gamma / 2^14 exactly: Gamma(256) = 512 with gamma0 = 8
/// and Sigma(256) = 128672 * 512 / 2^14 = 4021.
inline void threshold_equality_cases(const Emit &emit) {
    Random random(0xE0E0);
    struct Variant {
        unsigned counter_size;
        std::uint32_t at_equality;
        std::uint32_t bands;
        std::uint32_t frames;
    };
    constexpr std::array<Variant, 4> kVariants = {
        {{10, 7, 1, 257}, {11, 7, 1, 300}, {10, 0, 2, 262}, {11, 9, 3, 270}}};
    for (const Variant &v : kVariants) {
        Case c("hybrid_statistics", {.nx = 1, .ny = v.frames, .nz = v.bands, .depth = 8});
        c.previous_sample_predictor();
        c.coder(EntropyCoderType::Hybrid);
        c.encoding.hybrid.initial_count_exponent = 8;
        c.encoding.hybrid.rescaling_counter_size = static_cast<std::uint8_t>(v.counter_size);
        c.band_interleaved(1);
        std::vector<std::uint32_t> mapped(c.samples.size(), 0U);
        for (std::uint32_t z = 0; z < v.bands; ++z) {
            mapped[std::size_t{z} * v.frames + 256U] = v.at_equality;
            for (std::uint32_t y = 257; y < v.frames; ++y) {
                mapped[std::size_t{z} * v.frames + y] =
                    static_cast<std::uint32_t>(random.below(10));
            }
            c.hybrid_accumulators.push_back(4021U - 4U * v.at_equality);
        }
        from_mapped_indices(c, std::move(mapped));
        finish(c, random);
        emit(c);
    }
}

/// Escape symbols whose residual reaches the unary length limit, and its neighbors.
inline void residual_escape_cases(const Emit &emit) {
    Random random(0x4E51);
    struct Variant {
        unsigned depth;
        unsigned unary_limit;
    };
    constexpr std::array<Variant, 5> kVariants = {{{16, 8}, {16, 18}, {16, 32}, {32, 9}, {8, 8}}};
    for (const Variant &v : kVariants) {
        const std::uint64_t counter = first_counter(8);
        std::vector<OneSample> list;
        for (unsigned code = 0; code < kCodes; ++code) {
            const std::uint32_t limit = ccsds123::internal::kLowEntropyInputLimit[code];
            const std::uint64_t high = sigma_range(code, counter).second;
            const std::uint64_t most =
                std::min<std::uint64_t>((high - 1U) / 4U, (1U << std::min(v.depth, 16U)) - 1U);
            if (most <= limit) {
                continue;
            }
            const std::uint64_t most_residual = most - limit - 1U;
            for (const std::uint64_t residual :
                 {std::uint64_t{0}, std::uint64_t{v.unary_limit} - 1U, std::uint64_t{v.unary_limit},
                  std::uint64_t{v.unary_limit} + 1U, most_residual,
                  random.below(most_residual + 1U)}) {
                if (residual <= most_residual) {
                    list.push_back(for_code(code, static_cast<std::uint32_t>(limit + 1U + residual),
                                            counter, random));
                }
            }
        }
        Case c = one_sample_bands("hybrid_escapes", list, v.depth, 8, 9, random);
        vary_container(c, random);
        c.encoding.hybrid.unary_length_limit = static_cast<std::uint8_t>(v.unary_limit);
        finish(c, random);
        emit(c);
    }
}

/// Every high-entropy code parameter, with statistics at and just below the bound of equation
/// (66), and quotients around the unary length limit.
inline void high_parameter_cases(const Emit &emit) {
    Random random(0x6666);
    struct Variant {
        unsigned unary_limit;
        unsigned count_exponent;
    };
    constexpr std::array<Variant, 3> kVariants = {{{8, 8}, {18, 1}, {32, 8}}};
    for (const Variant &v : kVariants) {
        constexpr unsigned kDepth = 32;
        const std::uint64_t counter = first_counter(v.count_exponent);
        const std::uint64_t initial_limit = std::uint64_t{1} << (kDepth + v.count_exponent);
        const std::uint64_t high_threshold = threshold_sigma(0, counter);
        std::vector<OneSample> list;
        for (unsigned k = 2; k <= 30U; ++k) {
            const std::uint64_t bound = (counter << (k + 2U)) - ((49U * counter) >> 5U);
            const std::uint64_t next = (counter << (k + 3U)) - ((49U * counter) >> 5U);
            for (const std::uint64_t sigma :
                 {bound - 1U, bound, bound + 1U, bound + random.below(next - bound)}) {
                if (sigma < high_threshold) {
                    continue;
                }
                for (const std::uint64_t quotient :
                     {std::uint64_t{0}, std::uint64_t{v.unary_limit} - 1U,
                      std::uint64_t{v.unary_limit}, std::uint64_t{1000}}) {
                    const std::uint64_t most = std::min<std::uint64_t>(sigma / 4U, 0xFFFFFFFFU);
                    const std::uint64_t least =
                        sigma >= initial_limit ? (sigma - initial_limit + 4U) / 4U : 0U;
                    if (least > most) {
                        continue;
                    }
                    std::uint64_t mapped = (quotient << k) + random.below(std::uint64_t{1} << k);
                    mapped = std::clamp(mapped, least, most);
                    list.push_back({.sigma = sigma, .mapped = static_cast<std::uint32_t>(mapped)});
                }
            }
        }
        Case c = one_sample_bands("hybrid_high", list, kDepth, v.count_exponent, 11, random);
        vary_container(c, random);
        c.encoding.hybrid.unary_length_limit = static_cast<std::uint8_t>(v.unary_limit);
        finish(c, random);
        emit(c);
    }
}

/// Small dynamic ranges with large mapped indices: the bound of the high-entropy code parameter,
/// max(D - 2, 2), and D = 2, which has no high-entropy index.
inline void small_depth_cases(const Emit &emit) {
    Random random(0x0D0D);
    for (const unsigned depth : {2U, 3U, 4U, 5U, 6U}) {
        for (unsigned variant = 0; variant < 2U; ++variant) {
            Case c("hybrid_small_depth",
                   {.nx = 1, .ny = 400, .nz = 2, .depth = depth, .is_signed = variant == 1U});
            c.previous_sample_predictor();
            c.coder(EntropyCoderType::Hybrid);
            c.encoding.hybrid.initial_count_exponent = variant == 0U ? 1 : 3;
            c.encoding.hybrid.rescaling_counter_size = variant == 0U ? 4 : 7;
            c.encoding.hybrid.unary_length_limit = variant == 0U ? 8 : 20;
            std::vector<std::uint32_t> mapped;
            const std::uint32_t largest = (1U << depth) - 1U;
            for (std::size_t i = 0; i < c.samples.size(); ++i) {
                const bool quiet = (i / 90U) % 3U == 2U;
                mapped.push_back(quiet ? static_cast<std::uint32_t>(random.below(2))
                                       : largest - static_cast<std::uint32_t>(
                                                       random.chance(4) ? random.below(3) : 0U));
            }
            from_mapped_indices(c, std::move(mapped));
            finish(c, random);
            emit(c);
        }
    }
}

/// Long sequences whose statistics change slowly, so that many codes are used and the statistics
/// are rescaled often, with the smallest and the largest counter size and accumulator values.
inline void statistics_cases(const Emit &emit) {
    Random random(0x57A7);
    struct Variant {
        unsigned depth;
        unsigned count_exponent;
        unsigned counter_size;
        bool largest_initial;
    };
    constexpr std::array<Variant, 6> kVariants = {{{2, 1, 4, true},
                                                   {32, 8, 11, true},
                                                   {32, 1, 4, true},
                                                   {16, 3, 4, false},
                                                   {12, 8, 9, false},
                                                   {8, 1, 11, false}}};
    for (const Variant &v : kVariants) {
        Case c("hybrid_long", {.nx = 1, .ny = 3000, .nz = 3, .depth = v.depth});
        c.previous_sample_predictor();
        c.coder(EntropyCoderType::Hybrid);
        c.encoding.hybrid.initial_count_exponent = static_cast<std::uint8_t>(v.count_exponent);
        c.encoding.hybrid.rescaling_counter_size = static_cast<std::uint8_t>(v.counter_size);
        c.band_interleaved(1U + static_cast<std::uint32_t>(random.below(3)));
        c.encoding.output_word_size = static_cast<std::uint8_t>(1U + random.below(8));
        std::vector<std::uint32_t> mapped;
        const std::uint64_t largest = (std::uint64_t{1} << v.depth) - 1U;
        std::uint64_t scale = 1;
        for (std::size_t i = 0; i < c.samples.size(); ++i) {
            if (i % 61U == 0U) {
                const std::uint64_t bits = random.below(random.chance(3) ? v.depth + 1U : 6U);
                scale = std::uint64_t{1} << bits;
            }
            std::uint64_t value = random.below(scale);
            if (random.chance(scale == 1U ? 12U : 97U)) {
                value = random.below(random.chance(2) ? largest + 1U : 40U);
            }
            mapped.push_back(static_cast<std::uint32_t>(std::min(value, largest)));
        }
        from_mapped_indices(c, std::move(mapped));
        if (v.largest_initial) {
            c.hybrid_accumulators.assign(c.image.nz,
                                         (std::uint64_t{1} << (v.depth + v.count_exponent)) - 1U);
        }
        finish(c, random);
        emit(c);
    }
}

} // namespace hybrid

inline void hybrid_cases(const Emit &emit) {
    hybrid::tail_cases(emit);
    hybrid::codeword_cases(emit);
    hybrid::threshold_cases(emit);
    hybrid::threshold_equality_cases(emit);
    hybrid::residual_escape_cases(emit);
    hybrid::high_parameter_cases(emit);
    hybrid::small_depth_cases(emit);
    hybrid::statistics_cases(emit);
}

} // namespace cross_check

#endif // CCSDS123X0B2_MAIN_CROSS_CHECK_HYBRID_CASES_HPP
