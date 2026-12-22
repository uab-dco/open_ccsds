// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Exchange cases of extreme dimensions, header options, every combination of entropy coder,
// fidelity control method and sample order on data that stresses saturation, and cases whose
// parameters are all drawn at random. Tool code: the STL is used freely.
#ifndef CCSDS123X0B2_MAIN_CROSS_CHECK_GENERAL_CASES_HPP
#define CCSDS123X0B2_MAIN_CROSS_CHECK_GENERAL_CASES_HPP

#include "cross_check_predictor_cases.hpp"

#include <algorithm>
#include <cstdint>

namespace cross_check {

/// Each dimension at its maximum, and values around 256, with the other dimensions minimal.
inline void dimension_cases(const Emit &emit) {
    Random random(0xD13);
    struct Variant {
        std::uint32_t nx;
        std::uint32_t ny;
        std::uint32_t nz;
        unsigned depth;
        EntropyCoderType coder;
        std::uint32_t interleaving; ///< M, or 0 for BSQ order
        unsigned bands;             ///< P
    };
    using C = EntropyCoderType;
    constexpr std::array<Variant, 17> kVariants = {{{65536, 1, 1, 12, C::SampleAdaptive, 1, 0},
                                                    {65536, 1, 1, 8, C::Hybrid, 0, 0},
                                                    {65536, 1, 1, 16, C::BlockAdaptive, 1, 0},
                                                    {1, 65536, 1, 12, C::SampleAdaptive, 0, 0},
                                                    {1, 65536, 1, 16, C::Hybrid, 1, 0},
                                                    {1, 65536, 1, 8, C::BlockAdaptive, 0, 0},
                                                    {1, 1, 65536, 16, C::SampleAdaptive, 0, 3},
                                                    {1, 1, 65536, 12, C::Hybrid, 65536, 15},
                                                    {1, 1, 65536, 8, C::BlockAdaptive, 1, 1},
                                                    {2, 1, 32768, 10, C::Hybrid, 0, 2},
                                                    {1, 2, 32769, 14, C::SampleAdaptive, 32769, 15},
                                                    {1, 2, 256, 16, C::SampleAdaptive, 256, 15},
                                                    {2, 2, 257, 16, C::Hybrid, 256, 15},
                                                    {3, 2, 300, 16, C::BlockAdaptive, 255, 5},
                                                    {2, 3, 1025, 6, C::SampleAdaptive, 1024, 2},
                                                    {32767, 2, 1, 16, C::Hybrid, 1, 0},
                                                    {2, 32767, 1, 16, C::SampleAdaptive, 1, 0}}};
    for (const Variant &v : kVariants) {
        Case c("dimensions", {.nx = v.nx, .ny = v.ny, .nz = v.nz, .depth = v.depth});
        synthesize(c, Data::Noisy, random);
        c.predictor.prediction_bands = static_cast<std::uint8_t>(v.bands);
        c.coder(v.coder);
        if (v.interleaving == 0U) {
            c.band_sequential();
        } else {
            c.band_interleaved(v.interleaving);
        }
        finish(c, random);
        emit(c);
    }
}

/// The smallest images: one to four samples.
inline void tiny_cases(const Emit &emit) {
    Random random(0x7147);
    struct Variant {
        std::uint32_t nx;
        std::uint32_t ny;
        std::uint32_t nz;
        unsigned depth;
        bool is_signed;
    };
    constexpr std::array<Variant, 7> kVariants = {{{1, 1, 1, 2, false},
                                                   {1, 1, 1, 32, true},
                                                   {1, 1, 1, 32, false},
                                                   {2, 1, 1, 2, true},
                                                   {1, 2, 1, 16, false},
                                                   {1, 1, 2, 32, true},
                                                   {2, 2, 1, 7, false}}};
    unsigned number = 0;
    for (const Variant &v : kVariants) {
        for (const EntropyCoderType coder : kCoders) {
            Case c(
                "tiny",
                {.nx = v.nx, .ny = v.ny, .nz = v.nz, .depth = v.depth, .is_signed = v.is_signed});
            synthesize(c, number % 2U == 0U ? Data::Extremes : Data::Uniform, random);
            c.coder(coder);
            random_coder_parameters(c, random);
            c.encoding.output_word_size = static_cast<std::uint8_t>(1U + random.below(8));
            if (number % 2U == 0U) {
                c.band_sequential();
            }
            finish(c, random);
            emit(c);
            ++number;
        }
    }
}

/// Supplementary information tables of every type and structure with the extremes of their
/// formats, in numbers up to the largest.
inline void supplementary_cases(const Emit &emit) {
    Random random(0x5077);
    const auto base = [&random](std::uint32_t nx, std::uint32_t ny, std::uint32_t nz) {
        Case c("header_tables", {.nx = nx, .ny = ny, .nz = nz, .depth = 9});
        synthesize(c, Data::Smooth, random);
        return c;
    };
    constexpr std::array<unsigned, 11> kPurposes = {0, 1, 2, 3, 4, 10, 11, 12, 13, 14, 15};
    const auto all_structures = [](unsigned i) { return static_cast<TableStructure>(i % 4U); };
    { // fifteen tables, every type with every structure
        Case c = base(5, 4, 3);
        for (unsigned i = 0; i < 15U; ++i) {
            const auto type = static_cast<TableType>((i / 4U) % 3U);
            const unsigned depth = type == TableType::Float
                                       ? 1U + static_cast<unsigned>(random.below(23))
                                       : 1U + static_cast<unsigned>(random.below(32));
            const unsigned exponent = 2U + static_cast<unsigned>(random.below(7));
            add_table(c, type, all_structures(i), depth, exponent,
                      static_cast<unsigned>(random.below(1U << exponent)),
                      kPurposes[i % kPurposes.size()], i, random);
        }
        finish(c, random);
        emit(c);
    }
    { // the widest and the narrowest formats
        Case c = base(25, 2, 11);
        add_table(c, TableType::UnsignedInteger, TableStructure::TwoDimensionalZx, 32, 2, 0, 0, 15,
                  random);
        add_table(c, TableType::SignedInteger, TableStructure::TwoDimensionalYx, 32, 2, 0, 1, 0,
                  random);
        add_table(c, TableType::SignedInteger, TableStructure::OneDimensional, 1, 2, 0, 4, 1,
                  random);
        add_table(c, TableType::UnsignedInteger, TableStructure::ZeroDimensional, 1, 2, 0, 15, 2,
                  random);
        add_table(c, TableType::Float, TableStructure::TwoDimensionalZx, 23, 8, 127, 2, 3, random);
        add_table(c, TableType::Float, TableStructure::TwoDimensionalYx, 1, 2, 0, 3, 4, random);
        add_table(c, TableType::Float, TableStructure::OneDimensional, 10, 5, 15, 10, 5, random);
        c.coder(EntropyCoderType::Hybrid);
        c.encoding.output_word_size = 8;
        finish(c, random);
        emit(c);
    }
    { // exponent biases at the ends of their range
        Case c = base(21, 3, 2);
        unsigned i = 0;
        for (const unsigned bias : {0U, 255U}) {
            add_table(c, TableType::Float, all_structures(2U + i), 23, 8, bias, 11, i, random);
            add_table(c, TableType::Float, all_structures(3U + i), 3, 8, bias, 12, i, random);
            ++i;
        }
        add_table(c, TableType::Float, TableStructure::TwoDimensionalZx, 7, 2, 3, 13, 9, random);
        c.coder(EntropyCoderType::BlockAdaptive);
        finish(c, random);
        emit(c);
    }
    { // a frame table of one-bit elements over the largest number of frames
        Case c = base(1, 65536, 1);
        add_table(c, TableType::UnsignedInteger, TableStructure::TwoDimensionalYx, 1, 2, 0, 4, 0,
                  random);
        c.previous_sample_predictor();
        c.band_sequential();
        finish(c, random);
        emit(c);
    }
    { // a table with one element per band over the largest number of bands
        Case c = base(1, 1, 65536);
        add_table(c, TableType::SignedInteger, TableStructure::OneDimensional, 17, 2, 0, 1, 7,
                  random);
        add_table(c, TableType::UnsignedInteger, TableStructure::TwoDimensionalZx, 3, 2, 0, 10, 8,
                  random);
        c.predictor.prediction_bands = 2;
        finish(c, random);
        emit(c);
    }
}

/// Tables that the header omits, one at a time and all together; header options that change only
/// the header; the extremes of the user-defined data and of the output word.
inline void header_option_cases(const Emit &emit) {
    Random random(0x4EAD);
    const auto with_every_table = [&random](EntropyCoderType coder) {
        Case c("header_options",
               {.nx = 4, .ny = 5, .nz = 19, .depth = 13, .is_signed = random.chance(2)});
        synthesize(c, Data::Noisy, random);
        c.predictor.prediction_bands = 15;
        fidelity(c, FidelityMethod::AbsoluteOnly, 6, 0);
        random_weight_initialization(c, 5U + static_cast<unsigned>(random.below(8)), random);
        random_weight_offsets(c, random);
        random_representatives(c, 3, random);
        c.coder(coder);
        random_coder_parameters(c, random);
        c.encoding.sample_adaptive.use_accumulator_constant = false;
        c.accumulator_table.clear();
        for (std::uint32_t z = 0; z < c.image.nz; ++z) {
            c.accumulator_table.push_back(static_cast<std::uint8_t>(random.below(12)));
        }
        finish(c, random);
        c.header.user_defined_data = static_cast<std::uint8_t>(random.below(256));
        return c;
    };
    // 0 to 4: one table omitted; 5: all five omitted; 6: none
    for (unsigned omitted = 0; omitted <= 6U; ++omitted) {
        Case c = with_every_table(EntropyCoderType::SampleAdaptive);
        c.header.weight_init_table_flag = omitted != 0U && omitted != 5U;
        c.header.weight_exponent_offset_table_flag = omitted != 1U && omitted != 5U;
        c.header.damping_table_flag = omitted != 2U && omitted != 5U;
        c.header.offset_table_flag = omitted != 3U && omitted != 5U;
        c.header.accumulator_init_table_flag = omitted != 4U && omitted != 5U;
        c.header.user_defined_data = omitted == 5U ? 255U : c.header.user_defined_data;
        emit(c);
    }
    for (const EntropyCoderType coder :
         {EntropyCoderType::Hybrid, EntropyCoderType::BlockAdaptive}) {
        Case c = with_every_table(coder);
        c.header.weight_init_table_flag = false;
        c.header.weight_exponent_offset_table_flag = false;
        c.header.damping_table_flag = false;
        c.header.offset_table_flag = false;
        emit(c);
    }
    // Lossless images whose band-varying offset flag is set, with a table of zeros that is in the
    // header or not.
    for (const bool in_header : {true, false}) {
        Case c("header_options", {.nx = 6, .ny = 6, .nz = 3, .depth = 11});
        synthesize(c, Data::Noisy, random);
        random_representatives(c, 2, random);
        finish(c, random);
        c.header.band_varying_offset_flag = true;
        c.header.offset_table_flag = in_header;
        emit(c);
    }
    // The sample representative subpart with every damping and offset zero, and Theta without
    // the subpart.
    for (const bool present : {true, false}) {
        for (const unsigned theta : {1U, 4U}) {
            Case c("header_options", {.nx = 6, .ny = 6, .nz = 3, .depth = 11});
            synthesize(c, Data::Noisy, random);
            c.predictor.representative_resolution = static_cast<std::uint8_t>(theta);
            fidelity(c, FidelityMethod::AbsoluteOnly, 3, 0);
            finish(c, random);
            c.header.sample_representative_flag = present;
            emit(c);
        }
    }
    // Table flags where no weight vector has a component: reduced mode with P = 0.
    for (const bool in_header : {true, false}) {
        Case c("header_options", {.nx = 6, .ny = 6, .nz = 3, .depth = 11});
        synthesize(c, Data::Noisy, random);
        c.predictor.mode = PredictionMode::Reduced;
        c.predictor.prediction_bands = 0;
        random_weight_initialization(c, 6, random);
        finish(c, random);
        c.header.weight_init_table_flag = in_header;
        c.header.weight_exponent_offset_flag = true;
        c.header.weight_exponent_offset_table_flag = in_header;
        emit(c);
    }
    // Every output word size with every coder on a short image: much of the body is fill.
    for (unsigned size = 2; size <= 8U; ++size) {
        Case c("header_word_size", {.nx = 3, .ny = 4, .nz = 2, .depth = 5U + size});
        synthesize(c, Data::Uniform, random);
        c.coder(kCoders[size % 3U]);
        c.encoding.output_word_size = static_cast<std::uint8_t>(size);
        finish(c, random);
        emit(c);
    }
}

/// Every entropy coder with every fidelity control method in BSQ order and in BI order with the
/// smallest and the largest interleaving depth, on data at the ends of the sample range.
inline void stress_cases(const Emit &emit) {
    Random random(0x57E5);
    constexpr std::array<unsigned, 9> kDepths = {2, 3, 4, 8, 12, 16, 24, 31, 32};
    constexpr std::array<Data, 6> kData = {Data::Extremes, Data::Checker, Data::Steps,
                                           Data::Low,      Data::High,    Data::Spikes};
    unsigned number = 0;
    for (const EntropyCoderType coder : kCoders) {
        for (unsigned method = 0; method < 4U; ++method) {
            for (unsigned order = 0; order < 3U; ++order) {
                Case c("stress", {.nx = 9,
                                  .ny = 16,
                                  .nz = 6,
                                  .depth = kDepths[(number * 4U) % kDepths.size()],
                                  .is_signed = random.chance(2)});
                synthesize(c, kData[(number + number / 6U) % kData.size()], random);
                const std::uint32_t largest = (1U << largest_limit_depth(c)) - 1U;
                if (method != 0U) {
                    const bool small = random.chance(2);
                    fidelity(c, static_cast<FidelityMethod>(method),
                             small ? std::min(largest, 3U) : largest,
                             small ? std::max(1U, largest / 16U) : largest);
                }
                c.coder(coder);
                random_coder_parameters(c, random);
                if (order == 0U) {
                    c.band_sequential();
                } else {
                    c.band_interleaved(order == 1U ? 1U : c.image.nz);
                }
                c.predictor.prediction_bands = static_cast<std::uint8_t>(random.below(7));
                finish(c, random);
                emit(c);
                ++number;
            }
        }
    }
}

/// A case whose parameters are all drawn at random from their valid ranges.
inline Case random_case(Random &random) {
    constexpr std::array<std::uint32_t, 8> kSizes = {1, 2, 3, 4, 7, 12, 17, 33};
    const unsigned depth = static_cast<unsigned>(random.between(2, 32));
    Case c("random", {.nx = random.pick(kSizes),
                      .ny = random.pick(kSizes),
                      .nz = random.pick(kSizes),
                      .depth = depth,
                      .is_signed = random.chance(2)});
    while (c.samples.size() > 4000U) {
        c = Case("random", {.nx = random.pick(kSizes),
                            .ny = random.pick(kSizes),
                            .nz = random.pick(kSizes),
                            .depth = depth,
                            .is_signed = c.image.signed_samples});
    }
    synthesize(c, random.pick(kEveryData), random);
    ccsds123::PredictorParams &p = c.predictor;
    p.prediction_bands = static_cast<std::uint8_t>(random.below(16));
    if (c.image.nx > 1U) {
        p.mode = static_cast<PredictionMode>(random.below(2));
        p.local_sum_type = static_cast<LocalSumType>(random.below(4));
    } else {
        p.local_sum_type = static_cast<LocalSumType>(2U + random.below(2));
    }
    p.weight_resolution = static_cast<std::uint8_t>(random.between(4, 19));
    const unsigned smallest = ccsds123::min_register_size(depth, p.weight_resolution);
    p.register_size = static_cast<std::uint8_t>(
        random.chance(2) ? smallest : static_cast<unsigned>(random.between(smallest, 64)));
    p.update_interval_log2 = static_cast<std::uint8_t>(random.between(4, 11));
    p.update_exponent_initial = static_cast<std::int8_t>(random.between(-6, 9));
    p.update_exponent_final =
        static_cast<std::int8_t>(random.between(p.update_exponent_initial, 9));
    if (random.chance(2)) {
        random_weight_initialization(
            c, static_cast<unsigned>(random.between(3, p.weight_resolution + 3)), random);
    }
    if (random.chance(2)) {
        random_weight_offsets(c, random);
    }
    c.coder(random.pick(kCoders));
    random_coder_parameters(c, random);
    c.encoding.output_word_size = static_cast<std::uint8_t>(random.between(1, 8));
    const bool sequential = random.chance(3);
    if (sequential) {
        c.band_sequential();
    } else {
        c.band_interleaved(static_cast<std::uint32_t>(random.between(1, c.image.nz)));
    }
    const auto method = static_cast<FidelityMethod>(random.below(4));
    if (method != FidelityMethod::Lossless) {
        const auto any_limit = [&c, &random]() {
            const unsigned bits = 1U + static_cast<unsigned>(random.below(largest_limit_depth(c)));
            return static_cast<std::uint32_t>(random.below(std::uint64_t{1} << bits));
        };
        const std::uint32_t absolute = any_limit();
        fidelity(c, method, absolute, any_limit());
        if (!sequential && random.chance(2)) {
            p.fidelity.periodic_update = true;
            p.fidelity.update_period_exponent = static_cast<std::uint8_t>(random.below(4));
        }
        if (ccsds123::uses_absolute_limits(method) && random.chance(2)) {
            band_dependent_limits(c, true, random);
        }
        if (ccsds123::uses_relative_limits(method) && random.chance(2)) {
            band_dependent_limits(c, false, random);
        }
    }
    if (random.chance(2)) {
        random_representatives(c, static_cast<unsigned>(random.below(5)), random);
    }
    finish(c, random);
    c.header.user_defined_data = static_cast<std::uint8_t>(random.below(256));
    ccsds123::HeaderParams &header = c.header;
    header.weight_init_table_flag = header.weight_init_table_flag && !random.chance(4);
    header.weight_exponent_offset_table_flag =
        header.weight_exponent_offset_table_flag && !random.chance(4);
    header.damping_table_flag = header.damping_table_flag && !random.chance(4);
    header.offset_table_flag = header.offset_table_flag && !random.chance(4);
    header.accumulator_init_table_flag = header.accumulator_init_table_flag && !random.chance(4);
    if (random.chance(6)) {
        add_table(c, static_cast<TableType>(random.below(3)),
                  static_cast<TableStructure>(random.below(4)),
                  1U + static_cast<unsigned>(random.below(23)),
                  2U + static_cast<unsigned>(random.below(7)),
                  static_cast<unsigned>(random.below(4)), static_cast<unsigned>(random.below(5)),
                  static_cast<unsigned>(random.below(16)), random);
    }
    return c;
}

inline void random_cases(const Emit &emit) {
    Random random(0x4A9D04);
    for (unsigned i = 0; i < 60U; ++i) {
        Case c = random_case(random);
        emit(c);
    }
}

inline void general_cases(const Emit &emit) {
    dimension_cases(emit);
    tiny_cases(emit);
    supplementary_cases(emit);
    header_option_cases(emit);
    stress_cases(emit);
    random_cases(emit);
}

} // namespace cross_check

#endif // CCSDS123X0B2_MAIN_CROSS_CHECK_GENERAL_CASES_HPP
