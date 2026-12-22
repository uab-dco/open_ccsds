// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Exchange cases aimed at the predictor (section 4) and at periodic error limit updating:
// register overflow, extreme weight update exponents, weight initialization, relative error
// limits with negative predictions, sample representatives of negative values, the largest error
// limits and the image edges. Tool code: the STL is used freely.
#ifndef CCSDS123X0B2_MAIN_CROSS_CHECK_PREDICTOR_CASES_HPP
#define CCSDS123X0B2_MAIN_CROSS_CHECK_PREDICTOR_CASES_HPP

#include "cross_check_hybrid_cases.hpp"

#include <algorithm>
#include <cstdint>
#include <string>

namespace cross_check {

inline constexpr std::array<EntropyCoderType, 3> kCoders = {
    EntropyCoderType::SampleAdaptive, EntropyCoderType::Hybrid, EntropyCoderType::BlockAdaptive};

/// Chooses random coder parameters for the coder of the case.
inline void random_coder_parameters(Case &c, Random &random) {
    const unsigned depth = c.image.dynamic_range;
    const auto count_exponent = static_cast<std::uint8_t>(1U + random.below(8));
    const auto counter_size = static_cast<std::uint8_t>(
        random.between(std::max<std::int64_t>(4, count_exponent + 1), 11));
    const auto unary_limit = static_cast<std::uint8_t>(8U + random.below(25));
    ccsds123::SampleAdaptiveParams &sa = c.encoding.sample_adaptive;
    sa.initial_count_exponent = count_exponent;
    sa.rescaling_counter_size = counter_size;
    sa.unary_length_limit = unary_limit;
    ccsds123::HybridParams &hybrid = c.encoding.hybrid;
    hybrid.initial_count_exponent = count_exponent;
    hybrid.rescaling_counter_size = counter_size;
    hybrid.unary_length_limit = unary_limit;
    const std::uint64_t values = std::min(depth - 2U, 14U) + 1U;
    sa.use_accumulator_constant = random.chance(2);
    sa.accumulator_constant = static_cast<std::uint8_t>(random.below(values));
    c.accumulator_table.clear();
    if (!sa.use_accumulator_constant) {
        for (std::uint32_t z = 0; z < c.image.nz; ++z) {
            c.accumulator_table.push_back(static_cast<std::uint8_t>(random.below(values)));
        }
    }
    constexpr std::array<std::uint8_t, 4> kBlockSizes = {8, 16, 32, 64};
    c.encoding.block_adaptive.block_size = random.pick(kBlockSizes);
    c.encoding.block_adaptive.reference_sample_interval = static_cast<std::uint16_t>(
        random.chance(2) ? 1U + random.below(4096) : 1U + random.below(20));
    c.encoding.block_adaptive.restricted_code_options = depth <= 4U && random.chance(2);
}

/// Makes custom weight initialization vectors; every component is the largest or the smallest
/// value, zero, or any value.
inline void random_weight_initialization(Case &c, unsigned resolution, Random &random) {
    c.predictor.weight_init_method = ccsds123::WeightInitMethod::Custom;
    c.predictor.weight_init_resolution = static_cast<std::uint8_t>(resolution);
    const std::int64_t half = std::int64_t{1} << (resolution - 1U);
    const auto component = [&random, half]() {
        const std::uint64_t kind = random.below(5);
        std::int64_t value = random.between(-half, half - 1);
        if (kind == 0U) {
            value = half - 1;
        } else if (kind == 1U) {
            value = -half;
        } else if (kind == 2U) {
            value = 0;
        }
        return static_cast<std::int32_t>(value);
    };
    for (BandParams &band : c.bands) {
        std::generate(band.directional_weight_init.begin(), band.directional_weight_init.end(),
                      component);
        std::generate(band.central_weight_init.begin(), band.central_weight_init.end(), component);
    }
}

/// Gives every band random weight exponent offsets, the extremes often.
inline void random_weight_offsets(Case &c, Random &random) {
    const auto offset = [&random]() {
        const std::uint64_t kind = random.below(4);
        std::int64_t value = random.between(-6, 5);
        if (kind == 0U) {
            value = -6;
        } else if (kind == 1U) {
            value = 5;
        }
        return static_cast<std::int8_t>(value);
    };
    for (BandParams &band : c.bands) {
        band.intra_band_offset = offset();
        std::generate(band.inter_band_offset.begin(), band.inter_band_offset.end(), offset);
    }
}

/// Gives every band a random damping and, unless the image is lossless, a random offset; the
/// largest values often.
inline void random_representatives(Case &c, unsigned resolution, Random &random) {
    c.predictor.representative_resolution = static_cast<std::uint8_t>(resolution);
    const std::uint64_t values = std::uint64_t{1} << resolution;
    const bool lossless = c.predictor.fidelity.method == FidelityMethod::Lossless;
    for (BandParams &band : c.bands) {
        band.damping =
            static_cast<std::uint8_t>(random.chance(3) ? values - 1U : random.below(values));
        band.offset = static_cast<std::uint8_t>(
            lossless ? 0U : (random.chance(3) ? values - 1U : random.below(values)));
    }
}

namespace predictor {

/// Large weights, large local differences and small registers: the sum of equation (37) wraps.
inline void register_cases(const Emit &emit) {
    Random random(0x4E6);
    struct Variant {
        unsigned depth;
        unsigned omega;
        unsigned register_size;
        bool is_signed;
    };
    constexpr std::array<Variant, 13> kVariants = {{{16, 14, 32, false},
                                                    {16, 14, 32, true},
                                                    {8, 19, 32, false},
                                                    {2, 19, 32, true},
                                                    {26, 4, 32, false},
                                                    {16, 14, 33, false},
                                                    {19, 19, 40, true},
                                                    {27, 19, 48, false},
                                                    {32, 19, 53, false},
                                                    {32, 19, 53, true},
                                                    {32, 19, 56, false},
                                                    {32, 4, 39, true},
                                                    {32, 19, 64, true}}};
    unsigned number = 0;
    for (const Variant &v : kVariants) {
        Case c("predictor_register",
               {.nx = 7, .ny = 14, .nz = 18, .depth = v.depth, .is_signed = v.is_signed});
        synthesize(c, (number % 3U) == 2U ? Data::Uniform : Data::Extremes, random);
        c.predictor.prediction_bands = 15;
        c.predictor.weight_resolution = static_cast<std::uint8_t>(v.omega);
        c.predictor.register_size = static_cast<std::uint8_t>(v.register_size);
        c.predictor.update_exponent_initial = -6;
        c.predictor.update_exponent_final = (number % 2U) == 0U ? -6 : -3;
        c.predictor.local_sum_type = static_cast<LocalSumType>(number % 4U);
        random_weight_initialization(c, v.omega + 3U, random);
        c.coder(kCoders[number % 3U]);
        random_coder_parameters(c, random);
        c.band_interleaved(1U + static_cast<std::uint32_t>(random.below(c.image.nz)));
        finish(c, random);
        emit(c);
        ++number;
    }
}

/// The extremes of the weight update scaling exponent plus the weight exponent offsets, and long
/// ramps of rho(t) from vmin to vmax.
inline void exponent_cases(const Emit &emit) {
    Random random(0x3E7);
    struct Variant {
        unsigned depth;
        unsigned omega;
        int initial;
        int final;
        unsigned interval_log2;
        std::uint32_t nx;
        std::uint32_t ny;
        int offsets; ///< -6, 5, or 0 for random ones
    };
    constexpr std::array<Variant, 8> kVariants = {{{32, 4, 9, 9, 4, 9, 20, 5},
                                                   {2, 19, -6, -6, 4, 9, 20, -6},
                                                   {2, 19, -6, 9, 4, 5, 70, 0},
                                                   {32, 4, -6, 9, 4, 3, 100, 0},
                                                   {16, 19, -6, 9, 4, 8, 60, -6},
                                                   {16, 4, -6, 9, 11, 3, 3000, 5},
                                                   {12, 13, -4, 6, 5, 33, 30, 0},
                                                   {8, 8, 9, 9, 7, 4, 40, 0}}};
    unsigned number = 0;
    for (const Variant &v : kVariants) {
        Case c("predictor_exponent",
               {.nx = v.nx, .ny = v.ny, .nz = 5, .depth = v.depth, .is_signed = number % 2U == 1U});
        synthesize(c, (number % 2U) == 0U ? Data::Noisy : Data::Extremes, random);
        c.predictor.prediction_bands = 4;
        c.predictor.weight_resolution = static_cast<std::uint8_t>(v.omega);
        c.predictor.update_exponent_initial = static_cast<std::int8_t>(v.initial);
        c.predictor.update_exponent_final = static_cast<std::int8_t>(v.final);
        c.predictor.update_interval_log2 = static_cast<std::uint8_t>(v.interval_log2);
        random_weight_offsets(c, random);
        if (v.offsets != 0) {
            for (BandParams &band : c.bands) {
                band.intra_band_offset = static_cast<std::int8_t>(v.offsets);
                band.inter_band_offset.fill(static_cast<std::int8_t>(v.offsets));
            }
        }
        c.coder(kCoders[number % 3U]);
        finish(c, random);
        c.header.weight_exponent_offset_table_flag = number % 3U != 2U;
        emit(c);
        ++number;
    }
}

/// Default and custom weight initialization at the ends of the ranges of Omega and Q.
inline void initialization_cases(const Emit &emit) {
    Random random(0x1417);
    struct Variant {
        unsigned omega;
        unsigned resolution; ///< Q, or 0 for the default initialization
    };
    constexpr std::array<Variant, 10> kVariants = {
        {{4, 0}, {19, 0}, {4, 3}, {4, 7}, {19, 3}, {19, 22}, {12, 15}, {12, 14}, {13, 8}, {7, 10}}};
    unsigned number = 0;
    for (const Variant &v : kVariants) {
        Case c("predictor_weights", {.nx = 6,
                                     .ny = 7,
                                     .nz = 18,
                                     .depth = number % 2U == 0U ? 16U : 29U,
                                     .is_signed = number % 4U >= 2U});
        synthesize(c, Data::Noisy, random);
        c.predictor.prediction_bands = 15;
        c.predictor.weight_resolution = static_cast<std::uint8_t>(v.omega);
        c.predictor.update_exponent_initial = 6;
        c.predictor.update_exponent_final = 9;
        if (v.resolution != 0U) {
            random_weight_initialization(c, v.resolution, random);
        }
        c.coder(kCoders[number % 3U]);
        finish(c, random);
        c.header.weight_init_table_flag = v.resolution != 0U && number % 2U == 0U;
        emit(c);
        ++number;
    }
}

/// Relative error limits on signed images whose predicted samples are mostly negative, and on
/// unsigned images with large dynamic ranges.
inline void relative_limit_cases(const Emit &emit) {
    Random random(0x4E1);
    struct Variant {
        unsigned depth;
        Data data;
        std::uint32_t relative;
        std::uint32_t absolute; ///< 0: relative limits only
        bool per_band;
        bool is_signed;
    };
    constexpr std::array<Variant, 16> kVariants = {{{2, Data::Low, 1, 0, false, true},
                                                    {3, Data::Smooth, 3, 0, false, true},
                                                    {8, Data::Low, 127, 0, false, true},
                                                    {8, Data::Noisy, 20, 5, false, true},
                                                    {12, Data::Low, 2047, 0, true, true},
                                                    {12, Data::Smooth, 100, 30, true, true},
                                                    {16, Data::Low, 32767, 0, false, true},
                                                    {16, Data::Noisy, 3000, 2000, true, true},
                                                    {17, Data::Low, 65535, 0, false, true},
                                                    {24, Data::Noisy, 65535, 65535, false, true},
                                                    {32, Data::Low, 65535, 0, false, true},
                                                    {32, Data::Uniform, 65535, 65535, true, true},
                                                    {32, Data::High, 65535, 0, false, false},
                                                    {32, Data::Smooth, 40000, 0, true, true},
                                                    {16, Data::High, 32767, 32767, false, false},
                                                    {10, Data::Extremes, 511, 200, true, true}}};
    unsigned number = 0;
    for (const Variant &v : kVariants) {
        Case c("predictor_relative",
               {.nx = 11, .ny = 13, .nz = 4, .depth = v.depth, .is_signed = v.is_signed});
        synthesize(c, v.data, random);
        fidelity(c,
                 v.absolute == 0U ? FidelityMethod::RelativeOnly
                                  : FidelityMethod::AbsoluteAndRelative,
                 v.absolute, v.relative);
        if (v.per_band) {
            band_dependent_limits(c, false, random);
            if (v.absolute != 0U && number % 2U == 0U) {
                band_dependent_limits(c, true, random);
            }
        }
        c.predictor.prediction_bands = static_cast<std::uint8_t>(number % 4U);
        c.coder(kCoders[number % 3U]);
        if (number % 4U == 3U) {
            c.band_sequential();
        }
        finish(c, random);
        emit(c);
        ++number;
    }
}

/// Sample representatives with damping and offset, on images with negative samples among others,
/// with and without losses, and at the ends of the ranges of Theta and Omega.
inline void representative_cases(const Emit &emit) {
    Random random(0x4E9);
    struct Variant {
        unsigned depth;
        unsigned theta;
        unsigned omega;
        std::uint32_t absolute; ///< 0: lossless
        Data data;
        bool is_signed;
    };
    constexpr std::array<Variant, 16> kVariants = {{{16, 4, 4, 300, Data::Low, true},
                                                    {16, 4, 4, 5, Data::NearMiddle, true},
                                                    {8, 1, 14, 3, Data::Noisy, true},
                                                    {8, 2, 19, 9, Data::Uniform, true},
                                                    {12, 3, 4, 40, Data::Extremes, true},
                                                    {32, 4, 19, 65535, Data::Low, true},
                                                    {32, 4, 4, 65535, Data::Uniform, true},
                                                    {32, 4, 4, 1000, Data::High, false},
                                                    {2, 4, 4, 1, Data::Uniform, true},
                                                    {2, 4, 19, 1, Data::Checker, false},
                                                    {16, 4, 14, 0, Data::Low, true},
                                                    {32, 1, 19, 0, Data::Extremes, true},
                                                    {16, 4, 14, 32767, Data::Smooth, false},
                                                    {10, 3, 6, 17, Data::NearMiddle, true},
                                                    {16, 2, 4, 1, Data::Low, true},
                                                    {24, 4, 5, 700, Data::Steps, true}}};
    unsigned number = 0;
    for (const Variant &v : kVariants) {
        Case c("predictor_representative",
               {.nx = 9, .ny = 14, .nz = 5, .depth = v.depth, .is_signed = v.is_signed});
        synthesize(c, v.data, random);
        if (v.absolute != 0U) {
            fidelity(c, FidelityMethod::AbsoluteOnly, v.absolute, 0);
        }
        c.predictor.weight_resolution = static_cast<std::uint8_t>(v.omega);
        random_representatives(c, v.theta, random);
        if (number % 3U == 0U) { // the largest damping and offset in every band
            for (BandParams &band : c.bands) {
                band.damping = static_cast<std::uint8_t>((1U << v.theta) - 1U);
                band.offset =
                    static_cast<std::uint8_t>(v.absolute == 0U ? 0U : (1U << v.theta) - 1U);
            }
        }
        c.predictor.local_sum_type = static_cast<LocalSumType>(number % 4U);
        c.predictor.mode = number % 2U == 0U ? PredictionMode::Full : PredictionMode::Reduced;
        c.coder(kCoders[(number / 2U) % 3U]);
        finish(c, random);
        c.header.damping_table_flag = c.header.band_varying_damping_flag && number % 4U != 1U;
        c.header.offset_table_flag = c.header.band_varying_offset_flag && number % 4U != 2U;
        emit(c);
        ++number;
    }
}

/// The ends of the ranges of the error limits and of their bit depths.
inline void error_limit_cases(const Emit &emit) {
    Random random(0x11117);
    struct Variant {
        unsigned depth;
        FidelityMethod method;
        std::uint32_t absolute;
        std::uint32_t relative;
        bool per_band;
        bool is_signed;
    };
    using M = FidelityMethod;
    constexpr std::array<Variant, 14> kVariants = {
        {{2, M::AbsoluteOnly, 1, 0, false, false},
         {2, M::AbsoluteAndRelative, 1, 1, true, true},
         {3, M::AbsoluteOnly, 3, 0, false, false},
         {16, M::AbsoluteOnly, 32767, 0, false, false},
         {17, M::AbsoluteOnly, 65535, 0, false, true},
         {32, M::AbsoluteOnly, 65535, 0, false, false},
         {32, M::AbsoluteOnly, 65535, 0, true, true},
         {32, M::RelativeOnly, 0, 65535, false, false},
         {32, M::AbsoluteAndRelative, 65535, 65535, false, true},
         {12, M::AbsoluteOnly, 0, 0, false, false},
         {12, M::RelativeOnly, 0, 0, false, true},
         {12, M::AbsoluteAndRelative, 0, 2047, false, false},
         {9, M::AbsoluteAndRelative, 255, 0, false, true},
         {16, M::AbsoluteOnly, 1, 0, true, false}}};
    unsigned number = 0;
    for (const Variant &v : kVariants) {
        Case c("predictor_limits",
               {.nx = 8, .ny = 15, .nz = 3, .depth = v.depth, .is_signed = v.is_signed});
        synthesize(c, number % 2U == 0U ? Data::Extremes : Data::Uniform, random);
        fidelity(c, v.method, v.absolute, v.relative);
        if (v.per_band) {
            if (ccsds123::uses_absolute_limits(v.method)) {
                band_dependent_limits(c, true, random);
            }
            if (ccsds123::uses_relative_limits(v.method)) {
                band_dependent_limits(c, false, random);
            }
        }
        c.coder(kCoders[number % 3U]);
        finish(c, random);
        emit(c);
        ++number;
    }
}

/// The edges of the neighborhood: images of width 1, 2 and 3 and of height 1, every local sum
/// type that the width allows, full and reduced mode, and more bands for prediction than bands.
inline void edge_cases(const Emit &emit) {
    Random random(0xED6E);
    const auto make = [&](std::uint32_t nx, std::uint32_t ny, unsigned type, PredictionMode mode,
                          unsigned bands, std::uint32_t nz) {
        Case c("predictor_edges",
               {.nx = nx, .ny = ny, .nz = nz, .depth = 10, .is_signed = random.chance(2)});
        synthesize(c, random.chance(2) ? Data::Noisy : Data::Uniform, random);
        c.predictor.local_sum_type = static_cast<LocalSumType>(type);
        c.predictor.mode = mode;
        c.predictor.prediction_bands = static_cast<std::uint8_t>(bands);
        c.coder(kCoders[random.below(3)]);
        random_coder_parameters(c, random);
        if (random.chance(2)) {
            c.band_sequential();
        }
        finish(c, random);
        emit(c);
    };
    for (unsigned type = 0; type < 4U; ++type) {
        make(2, 17, type, PredictionMode::Full, 2, 5);
        make(2, 17, type, PredictionMode::Reduced, 3, 5);
        make(3, 11, type, PredictionMode::Full, 1, 4);
        make(19, 1, type, PredictionMode::Full, 2, 5);
        make(7, 8, type, PredictionMode::Full, 0, 4);
        make(7, 8, type, PredictionMode::Reduced, 0, 4);
    }
    for (const unsigned type : {2U, 3U}) {
        make(1, 40, type, PredictionMode::Reduced, 0, 5);
        make(1, 40, type, PredictionMode::Reduced, 4, 6);
    }
    make(5, 6, 0, PredictionMode::Full, 15, 3);
    make(5, 6, 1, PredictionMode::Reduced, 15, 17);
}

} // namespace predictor

/// Periodic error limit updating with every update period exponent, with numbers of frames that
/// are not multiples of the period, also fewer than one period.
inline void periodic_cases(const Emit &emit) {
    Random random(0x9E410D);
    struct Variant {
        unsigned exponent;
        std::uint32_t ny;
    };
    constexpr std::array<Variant, 18> kVariants = {{{0, 9},
                                                    {0, 40},
                                                    {1, 9},
                                                    {1, 16},
                                                    {2, 23},
                                                    {3, 25},
                                                    {3, 64},
                                                    {4, 33},
                                                    {5, 70},
                                                    {5, 97},
                                                    {6, 129},
                                                    {6, 63},
                                                    {7, 200},
                                                    {8, 513},
                                                    {8, 255},
                                                    {9, 1027},
                                                    {9, 512},
                                                    {9, 17}}};
    unsigned number = 0;
    for (const Variant &v : kVariants) {
        const std::uint32_t nz = 3U + number % 4U;
        const std::uint32_t nx = v.ny > 150U ? 2U : 5U;
        constexpr std::array<unsigned, 5> kDepths = {16, 32, 8, 2, 20};
        Case c("periodic_limits", {.nx = nx,
                                   .ny = v.ny,
                                   .nz = nz,
                                   .depth = kDepths[number % kDepths.size()],
                                   .is_signed = number % 2U == 1U});
        synthesize(c, number % 3U == 0U ? Data::Extremes : Data::Noisy, random);
        ccsds123::FidelityParams &f = c.predictor.fidelity;
        f.method = static_cast<FidelityMethod>(1U + number % 3U);
        const std::uint8_t depth = largest_limit_depth(c);
        f.absolute.bit_depth =
            number % 2U == 0U ? depth : static_cast<std::uint8_t>(1U + random.below(depth));
        f.relative.bit_depth =
            number % 4U < 2U ? depth : static_cast<std::uint8_t>(1U + random.below(depth));
        f.absolute.assignment = static_cast<ErrorLimitAssignment>((number / 3U) % 2U);
        f.relative.assignment = static_cast<ErrorLimitAssignment>((number / 2U) % 2U);
        f.periodic_update = true;
        f.update_period_exponent = static_cast<std::uint8_t>(v.exponent);
        c.coder(kCoders[(number + number / 3U) % 3U]);
        random_coder_parameters(c, random);
        constexpr std::array<unsigned, 3> kDepthOfInterleaving = {0, 1, 2};
        const unsigned kind = kDepthOfInterleaving[number % 3U];
        c.band_interleaved(kind == 0U ? 1U : (kind == 1U ? nz : 2U));
        random_representatives(c, number % 5U, random);
        finish(c, random);
        emit(c);
        ++number;
    }
}

inline void predictor_cases(const Emit &emit) {
    predictor::register_cases(emit);
    predictor::exponent_cases(emit);
    predictor::initialization_cases(emit);
    predictor::relative_limit_cases(emit);
    predictor::representative_cases(emit);
    predictor::error_limit_cases(emit);
    predictor::edge_cases(emit);
    periodic_cases(emit);
}

} // namespace cross_check

#endif // CCSDS123X0B2_MAIN_CROSS_CHECK_PREDICTOR_CASES_HPP
