// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// What the generator of exchange cases (main/cross_check_cases.cpp) needs to describe one case and
// to write it as files: the parameters with their memory, deterministic data synthesis, and the
// writers of the raw image, the header part, the side files and the supplementary table texts.
// The files have the form that main/verify_files.hpp reads. Tool code: the STL is used freely.
#ifndef CCSDS123X0B2_MAIN_CROSS_CHECK_SUPPORT_HPP
#define CCSDS123X0B2_MAIN_CROSS_CHECK_SUPPORT_HPP

#include "verify_files.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace cross_check {

using ccsds123::BandParams;
using ccsds123::EntropyCoderType;
using ccsds123::ErrorLimitAssignment;
using ccsds123::FidelityMethod;
using ccsds123::LocalSumType;
using ccsds123::PredictionMode;
using ccsds123::Sample;
using ccsds123::SampleOrder;
using ccsds123::TableStructure;
using ccsds123::TableType;
using verify123::Bytes;

/// SplitMix64: the same numbers on every platform.
class Random {
  public:
    explicit Random(std::uint64_t seed) : state_(seed) {}

    std::uint64_t next() {
        state_ += 0x9E3779B97F4A7C15ULL;
        std::uint64_t x = state_;
        x = (x ^ (x >> 30U)) * 0xBF58476D1CE4E5B9ULL;
        x = (x ^ (x >> 27U)) * 0x94D049BB133111EBULL;
        return x ^ (x >> 31U);
    }

    /// @return a number from 0 to bound - 1; bound above 0.
    std::uint64_t below(std::uint64_t bound) { return next() % bound; }

    /// @return a number from low to high, both included.
    std::int64_t between(std::int64_t low, std::int64_t high) {
        return low + static_cast<std::int64_t>(below(static_cast<std::uint64_t>(high - low) + 1U));
    }

    /// @return true once in `one_in` times on average.
    bool chance(std::uint64_t one_in) { return below(one_in) == 0U; }

    /// @return one of the values.
    template <typename T, std::size_t N> T pick(const std::array<T, N> &values) {
        return values[static_cast<std::size_t>(below(N))];
    }

  private:
    std::uint64_t state_;
};

/// The shape and type of an image.
struct Shape {
    std::uint32_t nx = 1;
    std::uint32_t ny = 1;
    std::uint32_t nz = 1;
    unsigned depth = 16; ///< D
    bool is_signed = false;
};

/// One case: the parameters, the memory that they refer to, and the image.
struct Case {
    std::string name;
    ccsds123::ImageParams image;
    ccsds123::PredictorParams predictor;
    ccsds123::EncodingParams encoding;
    ccsds123::HeaderParams header;
    std::vector<BandParams> bands;
    std::vector<std::uint8_t> accumulator_table;
    std::vector<std::uint64_t> hybrid_accumulators;
    std::vector<ccsds123::SupplementaryTable> tables;
    std::vector<std::vector<std::uint32_t>> elements;
    verify123::Limits limits;
    std::vector<Sample> samples; ///< in BSQ order
    /// When the samples were built from chosen mapped quantizer indices, those indices.
    std::vector<std::uint32_t> intended;

    Case(std::string case_name, const Shape &shape) : name(std::move(case_name)) {
        image.nx = shape.nx;
        image.ny = shape.ny;
        image.nz = shape.nz;
        image.dynamic_range = static_cast<std::uint8_t>(shape.depth);
        image.signed_samples = shape.is_signed;
        bands.resize(shape.nz);
        samples.assign(std::size_t{shape.nx} * shape.ny * shape.nz, middle());
        if (shape.nx == 1U) {
            predictor.mode = PredictionMode::Reduced;
            predictor.local_sum_type = LocalSumType::WideColumn;
        } else {
            predictor.mode = PredictionMode::Full;
            predictor.local_sum_type = LocalSumType::WideNeighbor;
        }
        predictor.prediction_bands = 3;
    }

    [[nodiscard]] Sample lowest() const { return ccsds123::sample_range(image).lower; }
    [[nodiscard]] Sample highest() const { return ccsds123::sample_range(image).upper; }
    [[nodiscard]] Sample middle() const { return ccsds123::sample_range(image).middle; }

    [[nodiscard]] Sample &at(std::uint32_t z, std::uint32_t y, std::uint32_t x) {
        return samples[(std::size_t{z} * image.ny + y) * image.nx + x];
    }

    void coder(EntropyCoderType type) { encoding.coder = type; }

    void band_sequential() { encoding.order = SampleOrder::BandSequential; }

    void band_interleaved(std::uint32_t depth) {
        encoding.order = SampleOrder::BandInterleaved;
        encoding.interleaving_depth = depth;
    }

    /// The predictor without any prediction from other bands: with NX = 1 and lossless
    /// compression the predicted sample is then the previous one (the middle value at t = 0).
    void previous_sample_predictor() {
        predictor.prediction_bands = 0;
        predictor.representative_resolution = 0;
    }

    /// @return the parameters, whose views refer to this object.
    [[nodiscard]] ccsds123::Parameters parameters() const {
        ccsds123::Parameters params;
        params.image = image;
        params.predictor = predictor;
        params.predictor.bands = {bands.data(), bands.size()};
        params.encoding = encoding;
        params.encoding.sample_adaptive.accumulator_table = {accumulator_table.data(),
                                                             accumulator_table.size()};
        params.encoding.hybrid.initial_accumulators = {hybrid_accumulators.data(),
                                                       hybrid_accumulators.size()};
        params.header = header;
        params.header.supplementary_tables = {tables.data(), tables.size()};
        return params;
    }
};

// ---------------------------------------------------------------------------------------------
// Header options and the values that follow from the parameters

/// Sets every header option to the plain choice for the values of the case: an option that a value
/// needs is switched on, and every table that the header can carry is in it.
inline void default_header_options(Case &c) {
    const std::uint32_t nz = c.image.nz;
    bool offsets = false;
    bool damping_varies = false;
    bool offset_varies = false;
    for (std::uint32_t z = 0; z < nz; ++z) {
        const BandParams &band = c.bands[z];
        const unsigned previous = ccsds123::previous_bands(c.predictor.prediction_bands, z);
        offsets = offsets || (c.predictor.mode == PredictionMode::Full && band.intra_band_offset);
        for (unsigned i = 0; i < previous; ++i) {
            offsets = offsets || band.inter_band_offset[i] != 0;
        }
        damping_varies = damping_varies || band.damping != c.bands[0].damping;
        offset_varies = offset_varies || band.offset != c.bands[0].offset;
    }
    ccsds123::HeaderParams &header = c.header;
    header.weight_exponent_offset_flag = offsets;
    header.weight_exponent_offset_table_flag = offsets;
    header.weight_init_table_flag =
        c.predictor.weight_init_method == ccsds123::WeightInitMethod::Custom;
    header.sample_representative_flag = c.predictor.representative_resolution > 0U;
    header.band_varying_damping_flag = header.sample_representative_flag && damping_varies;
    header.damping_table_flag = header.band_varying_damping_flag;
    header.band_varying_offset_flag = header.sample_representative_flag && offset_varies;
    header.offset_table_flag = header.band_varying_offset_flag;
    header.accumulator_init_table_flag = c.encoding.coder == EntropyCoderType::SampleAdaptive &&
                                         !c.encoding.sample_adaptive.use_accumulator_constant;
}

/// Gives every periodic error limit value of the case a value that fits its bit depth: the
/// extremes often, else any value. Values that are already there are kept.
inline void default_limits(Case &c, Random &random) {
    const ccsds123::SequenceParams sequence =
        ccsds123::make_sequence_params(c.image, c.predictor, c.encoding);
    if (!sequence.periodic_update) {
        return;
    }
    const auto fill = [&random](std::vector<std::uint16_t> &values, std::size_t count,
                                unsigned depth) {
        const std::uint64_t largest = (std::uint64_t{1} << depth) - 1U;
        while (values.size() < count) {
            const std::uint64_t kind = random.below(4);
            std::uint64_t value = random.below(largest + 1U);
            if (kind == 0U) {
                value = 0U;
            } else if (kind == 1U) {
                value = largest;
            } else if (kind == 2U) {
                value = random.below(std::min<std::uint64_t>(largest + 1U, 8U));
            }
            values.push_back(static_cast<std::uint16_t>(value));
        }
    };
    const std::size_t periods = ccsds123::update_period_count(sequence);
    fill(c.limits.absolute, periods * ccsds123::absolute_limits_per_period(sequence),
         c.predictor.fidelity.absolute.bit_depth);
    fill(c.limits.relative, periods * ccsds123::relative_limits_per_period(sequence),
         c.predictor.fidelity.relative.bit_depth);
}

/// Gives the hybrid coder initial accumulator values when the case has none: for each band zero,
/// the largest value, or any value of a random width.
inline void default_hybrid_accumulators(Case &c, Random &random) {
    if (c.encoding.coder != EntropyCoderType::Hybrid || !c.hybrid_accumulators.empty()) {
        return;
    }
    const unsigned bits =
        unsigned{c.image.dynamic_range} + c.encoding.hybrid.initial_count_exponent;
    const std::uint64_t limit = std::uint64_t{1} << bits;
    for (std::uint32_t z = 0; z < c.image.nz; ++z) {
        const std::uint64_t kind = random.below(8);
        std::uint64_t value = random.below(std::uint64_t{1} << (1U + random.below(bits)));
        if (kind == 0U) {
            value = 0U;
        } else if (kind == 1U) {
            value = limit - 1U;
        }
        c.hybrid_accumulators.push_back(value);
    }
}

/// Sets the fidelity control method with both bit depths and band-independent limits.
///
/// @param[in,out] c the case.
/// @param[in] method the method.
/// @param[in] absolute A*, with DA the fewest bits that hold it, at least 1.
/// @param[in] relative R*, with DR likewise.
inline void fidelity(Case &c, FidelityMethod method, std::uint32_t absolute,
                     std::uint32_t relative) {
    const auto width = [&c](std::uint32_t value) {
        const unsigned bits = std::max(1U, static_cast<unsigned>(std::bit_width(value)));
        return static_cast<std::uint8_t>(
            std::min({bits, unsigned{c.image.dynamic_range} - 1U, 16U}));
    };
    ccsds123::FidelityParams &f = c.predictor.fidelity;
    f.method = method;
    f.absolute.bit_depth = width(absolute);
    f.absolute.constant = static_cast<std::uint16_t>(
        std::min<std::uint32_t>(absolute, (1U << f.absolute.bit_depth) - 1U));
    f.relative.bit_depth = width(relative);
    f.relative.constant = static_cast<std::uint16_t>(
        std::min<std::uint32_t>(relative, (1U << f.relative.bit_depth) - 1U));
}

/// @return the largest DA and DR of the case, min(D - 1, 16).
inline std::uint8_t largest_limit_depth(const Case &c) {
    return static_cast<std::uint8_t>(std::min(unsigned{c.image.dynamic_range} - 1U, 16U));
}

/// Makes the error limits of one kind band-dependent, with a random value for every band.
inline void band_dependent_limits(Case &c, bool absolute, Random &random) {
    ccsds123::ErrorLimitParams &limits =
        absolute ? c.predictor.fidelity.absolute : c.predictor.fidelity.relative;
    limits.assignment = ErrorLimitAssignment::BandDependent;
    const std::uint64_t count = std::uint64_t{1} << limits.bit_depth;
    for (BandParams &band : c.bands) {
        const std::uint64_t kind = random.below(4);
        std::uint64_t value = random.below(count);
        if (kind == 0U) {
            value = 0U;
        } else if (kind == 1U) {
            value = count - 1U;
        }
        (absolute ? band.absolute_error_limit : band.relative_error_limit) =
            static_cast<std::uint16_t>(value);
    }
}

// ---------------------------------------------------------------------------------------------
// Data

enum class Data : std::uint8_t {
    Uniform,   ///< any value of the range
    Extremes,  ///< smin or smax, at random
    Checker,   ///< smin and smax alternating along every coordinate
    Low,       ///< smin and a few values just above it
    High,      ///< smax and a few values just below it
    Smooth,    ///< slow waves with a little noise
    Noisy,     ///< slow waves with noise of a random size
    Spikes,    ///< a constant with rare extreme values
    Steps,     ///< runs of one extreme, then of the other
    NearMiddle ///< the middle value and its neighbors; for signed images around zero
};

inline constexpr std::array<Data, 10> kEveryData = {
    Data::Uniform, Data::Extremes, Data::Checker, Data::Low,   Data::High,
    Data::Smooth,  Data::Noisy,    Data::Spikes,  Data::Steps, Data::NearMiddle};

/// Fills the image with data of one kind.
inline void synthesize(Case &c, Data kind, Random &random) {
    const Sample low = c.lowest();
    const Sample high = c.highest();
    const Sample span = high - low;
    const auto clip = [low, high](Sample value) { return std::clamp(value, low, high); };
    const Sample small = std::min<Sample>(span, 3);
    const unsigned noise_bits = static_cast<unsigned>(random.below(c.image.dynamic_range));
    const Sample base = random.between(low, high);
    const std::uint64_t run_length = 1U + random.below(40);
    std::uint64_t index = 0;
    std::uint64_t left = 0;
    bool upper = false;
    for (std::uint32_t z = 0; z < c.image.nz; ++z) {
        for (std::uint32_t y = 0; y < c.image.ny; ++y) {
            for (std::uint32_t x = 0; x < c.image.nx; ++x, ++index) {
                Sample value = 0;
                const auto wave = [&]() {
                    // a triangle wave along x + 2 y + 3 z, integer arithmetic only
                    const std::uint64_t phase = (x + 2U * std::uint64_t{y} + 3U * z) % 64U;
                    const Sample height = static_cast<Sample>(phase < 32U ? phase : 64U - phase);
                    return low + span / 4 + (span / 2) * height / 32;
                };
                switch (kind) {
                case Data::Uniform:
                    value = random.between(low, high);
                    break;
                case Data::Extremes:
                    value = random.chance(2) ? high : low;
                    break;
                case Data::Checker:
                    value = ((x + y + z) & 1U) != 0U ? high : low;
                    break;
                case Data::Low:
                    value = low + random.between(0, small);
                    break;
                case Data::High:
                    value = high - random.between(0, small);
                    break;
                case Data::Smooth:
                    value = clip(wave() + random.between(-2, 2));
                    break;
                case Data::Noisy: {
                    const Sample amplitude = Sample{1} << noise_bits;
                    value = clip(wave() + random.between(-amplitude, amplitude));
                    break;
                }
                case Data::Spikes:
                    value = random.chance(23) ? (random.chance(2) ? high : low) : base;
                    break;
                case Data::Steps:
                    if (left == 0U) {
                        left = 1U + random.below(run_length);
                        upper = !upper;
                    }
                    --left;
                    value = upper ? high : low;
                    break;
                case Data::NearMiddle:
                    value = clip(c.middle() + random.between(-3, 3));
                    break;
                }
                c.samples[index] = value;
            }
        }
    }
}

/// Builds the samples that give chosen mapped quantizer indices, for NX = 1, lossless
/// compression and the previous-sample predictor (P = 0, Theta = 0): the predicted sample is then
/// the middle value at t = 0 and the previous sample afterwards, and s-tilde is even at t = 0 and
/// odd afterwards (equations (37) to (39)), so that equation (55) can be solved for the sample.
///
/// @param[in,out] c the case.
/// @param[in] mapped delta_z(t) in BSQ order, each below 2^D.
inline void from_mapped_indices(Case &c, std::vector<std::uint32_t> mapped) {
    mapped.resize(c.samples.size(), 0U);
    const Sample low = c.lowest();
    const Sample high = c.highest();
    std::size_t index = 0;
    for (std::uint32_t z = 0; z < c.image.nz; ++z) {
        Sample previous = c.middle();
        for (std::uint32_t y = 0; y < c.image.ny; ++y, ++index) {
            const Sample below = previous - low;
            const Sample above = high - previous;
            const Sample theta = std::min(below, above);
            const Sample value = mapped[index];
            Sample q = 0;
            if (value > 2 * theta) {
                q = above > below ? value - theta : theta - value;
            } else {
                const Sample parity = y == 0U ? 1 : -1;
                q = (mapped[index] & 1U) == 0U ? parity * (value / 2) : -parity * ((value + 1) / 2);
            }
            previous += q;
            c.samples[index] = previous;
        }
    }
    c.intended = std::move(mapped);
}

// ---------------------------------------------------------------------------------------------
// Supplementary tables

/// Appends a supplementary information table with random element bit patterns; some elements are
/// zero, all ones, or, for a float table, special values.
inline void add_table(Case &c, TableType type, TableStructure structure, unsigned depth,
                      unsigned exponent_bits, unsigned bias, unsigned purpose, unsigned user,
                      Random &random) {
    ccsds123::SupplementaryTable table;
    table.type = type;
    table.structure = structure;
    table.purpose = static_cast<std::uint8_t>(purpose);
    table.user_defined_data = static_cast<std::uint8_t>(user);
    if (type == TableType::Float) {
        table.significand_bit_depth = static_cast<std::uint8_t>(depth);
        table.exponent_bit_depth = static_cast<std::uint8_t>(exponent_bits);
        table.exponent_bias = static_cast<std::uint8_t>(bias);
    } else {
        table.bit_depth = static_cast<std::uint8_t>(depth);
    }
    const unsigned width = ccsds123::supplementary_element_width(table);
    const std::uint64_t all = (std::uint64_t{1} << width) - 1U;
    std::vector<std::uint32_t> elements(
        static_cast<std::size_t>(ccsds123::supplementary_element_count(c.image, structure)));
    std::size_t index = 0;
    for (std::uint32_t &element : elements) {
        std::uint64_t value = random.next() & all;
        if (type == TableType::Float) {
            const std::uint64_t sign = std::uint64_t{1} << (width - 1U);
            const std::uint64_t exponent_all = ((std::uint64_t{1} << exponent_bits) - 1U) << depth;
            const std::uint64_t fraction_all = (std::uint64_t{1} << depth) - 1U;
            const std::array<std::uint64_t, 10> special = {
                0U,                                              // +0
                sign,                                            // -0
                exponent_all,                                    // +infinity
                sign | exponent_all,                             // -infinity
                exponent_all | 1U,                               // a NaN
                sign | exponent_all | fraction_all,              // a NaN
                1U,                                              // the smallest subnormal
                sign | fraction_all,                             // the largest negative subnormal
                (exponent_all - (1ULL << depth)) | fraction_all, // the largest finite value
                std::uint64_t{1} << depth};                      // the smallest normal value
            if (index % 2U == 0U) {
                value = special[(index / 2U) % special.size()];
            }
        } else if (index % 5U == 0U) {
            const std::array<std::uint64_t, 4> special = {0U, all, all >> 1U,
                                                          std::uint64_t{1} << (width - 1U)};
            value = special[(index / 5U) % special.size()];
        }
        element = static_cast<std::uint32_t>(value);
        ++index;
    }
    c.elements.push_back(std::move(elements));
    c.tables.push_back(table);
    for (std::size_t i = 0; i < c.tables.size(); ++i) {
        c.tables[i].elements = {c.elements[i].data(), c.elements[i].size()};
    }
}

/// @return the text of one element, in the form that main/verify_text.hpp compares.
inline std::string element_text(const ccsds123::SupplementaryTable &table, std::uint32_t pattern) {
    if (table.type == TableType::UnsignedInteger) {
        return std::to_string(pattern);
    }
    if (table.type == TableType::SignedInteger) {
        const std::int64_t half = std::int64_t{1} << (table.bit_depth - 1U);
        const std::int64_t value =
            std::int64_t{pattern} - (std::int64_t{pattern} >= half ? 2 * half : 0);
        return std::to_string(value);
    }
    const unsigned fraction_bits = table.significand_bit_depth;
    const std::uint32_t fraction = pattern & ((std::uint32_t{1} << fraction_bits) - 1U);
    const std::uint32_t exponent_mask = (std::uint32_t{1} << table.exponent_bit_depth) - 1U;
    const std::uint32_t exponent = (pattern >> fraction_bits) & exponent_mask;
    const bool negative = (pattern >> (fraction_bits + table.exponent_bit_depth)) != 0U;
    std::array<char, 40> text{};
    if (exponent == exponent_mask) {
        if (fraction == 0U) {
            return negative ? "-INF" : "INF";
        }
        static_cast<void>(
            std::snprintf(text.data(), text.size(), "%sNAN(0x%x)", negative ? "-" : "", fraction));
        return text.data();
    }
    const int bias = static_cast<int>(table.exponent_bias);
    const double scale =
        std::ldexp(static_cast<double>(fraction), -static_cast<int>(fraction_bits));
    const double magnitude = exponent == 0U
                                 ? std::ldexp(scale, 1 - bias)
                                 : std::ldexp(1.0 + scale, static_cast<int>(exponent) - bias);
    static_cast<void>(
        std::snprintf(text.data(), text.size(), "%.17E", negative ? -magnitude : magnitude));
    return text.data();
}

/// @return the text of a table: a line per band or frame for two dimensions, an element per line
///         otherwise.
inline std::string table_text(const ccsds123::ImageParams &image,
                              const ccsds123::SupplementaryTable &table) {
    const bool two_dimensions = table.structure == TableStructure::TwoDimensionalZx ||
                                table.structure == TableStructure::TwoDimensionalYx;
    const std::size_t line = two_dimensions ? image.nx : 1U;
    std::string text;
    for (std::size_t i = 0; i < table.elements.size(); ++i) {
        text += element_text(table, table.elements[i]);
        text += (i + 1U) % line == 0U ? "\n" : ",";
    }
    return text;
}

// ---------------------------------------------------------------------------------------------
// Files

/// Bits that are collected into bytes, the most significant bit first.
class BitString {
  public:
    /// @param[in] value an unsigned integer below 2^width.
    /// @param[in] width 0 to 64.
    void put(std::uint64_t value, unsigned width) {
        for (unsigned bit = width; bit > 0U; --bit) {
            if (bits_ % 8U == 0U) {
                bytes_.push_back(0U);
            }
            const auto one = static_cast<unsigned>((value >> (bit - 1U)) & 1U);
            bytes_.back() = static_cast<std::uint8_t>(bytes_.back() | (one << (7U - bits_ % 8U)));
            ++bits_;
        }
    }
    void put_signed(std::int64_t value, unsigned width) {
        put(static_cast<std::uint64_t>(value) & ((std::uint64_t{1} << width) - 1U), width);
    }
    void to_byte_boundary() { bits_ = (bits_ + 7U) / 8U * 8U; }
    [[nodiscard]] const Bytes &bytes() const { return bytes_; }

  private:
    Bytes bytes_;
    std::uint64_t bits_ = 0;
};

/// @return the optional tables file: the tables that the header omits, in header order, each as
///         the header would encode it, filled to a byte boundary.
inline Bytes optional_tables_file(const Case &c) {
    const ccsds123::Parameters params = c.parameters();
    const ccsds123::SideInformation omitted = verify123::omitted_tables(params);
    const bool full = c.predictor.mode == PredictionMode::Full;
    const unsigned p = c.predictor.prediction_bands;
    const std::uint32_t nz = c.image.nz;
    BitString bits;
    if (omitted.weight_init) {
        const unsigned q = c.predictor.weight_init_resolution;
        for (std::uint32_t z = 0; z < nz; ++z) {
            for (unsigned i = 0; full && i < 3U; ++i) {
                bits.put_signed(c.bands[z].directional_weight_init[i], q);
            }
            for (unsigned i = 0; i < ccsds123::previous_bands(p, z); ++i) {
                bits.put_signed(c.bands[z].central_weight_init[i], q);
            }
        }
        bits.to_byte_boundary();
    }
    if (omitted.weight_exponent_offsets) {
        for (std::uint32_t z = 0; z < nz; ++z) {
            if (full) {
                bits.put_signed(c.bands[z].intra_band_offset, 4U);
            }
            for (unsigned i = 0; i < ccsds123::previous_bands(p, z); ++i) {
                bits.put_signed(c.bands[z].inter_band_offset[i], 4U);
            }
        }
        bits.to_byte_boundary();
    }
    const unsigned theta = c.predictor.representative_resolution;
    if (omitted.damping) {
        for (std::uint32_t z = 0; z < nz; ++z) {
            bits.put(c.bands[z].damping, theta);
        }
        bits.to_byte_boundary();
    }
    if (omitted.offsets) {
        for (std::uint32_t z = 0; z < nz; ++z) {
            bits.put(c.bands[z].offset, theta);
        }
        bits.to_byte_boundary();
    }
    if (omitted.accumulator_init) {
        for (std::uint32_t z = 0; z < nz; ++z) {
            bits.put(c.accumulator_table[z], 4U);
        }
        bits.to_byte_boundary();
    }
    return bits.bytes();
}

/// @return the file of periodic error limit values: 16-bit big-endian numbers, for every update
///         period the absolute values and then the relative ones.
inline Bytes error_limits_file(const Case &c) {
    const ccsds123::SequenceParams sequence =
        ccsds123::make_sequence_params(c.image, c.predictor, c.encoding);
    BitString bits;
    if (sequence.periodic_update) {
        const std::size_t absolute = ccsds123::absolute_limits_per_period(sequence);
        const std::size_t relative = ccsds123::relative_limits_per_period(sequence);
        for (std::size_t period = 0; period < ccsds123::update_period_count(sequence); ++period) {
            for (std::size_t i = 0; i < absolute; ++i) {
                bits.put(c.limits.absolute[period * absolute + i], 16U);
            }
            for (std::size_t i = 0; i < relative; ++i) {
                bits.put(c.limits.relative[period * relative + i], 16U);
            }
        }
    }
    return bits.bytes();
}

/// @return the file of hybrid initial accumulator values, NZ numbers of D + gamma0 bits filled to
///         a byte boundary; empty with another coder.
inline Bytes accumulators_file(const Case &c) {
    BitString bits;
    if (c.encoding.coder == EntropyCoderType::Hybrid) {
        const unsigned width =
            unsigned{c.image.dynamic_range} + c.encoding.hybrid.initial_count_exponent;
        for (const std::uint64_t value : c.hybrid_accumulators) {
            bits.put(value, width);
        }
    }
    return bits.bytes();
}

/// @return the raw image: 32-bit big-endian samples in BSQ order.
inline Bytes raw_file(const Case &c) {
    BitString bits;
    for (const Sample sample : c.samples) {
        bits.put_signed(sample, 32U);
    }
    return bits.bytes();
}

/// @return the name of the raw image file of a case.
inline std::string raw_name(const Case &c) {
    return c.name + (c.image.signed_samples ? "-s32be-" : "-u32be-") + std::to_string(c.image.nz) +
           "x" + std::to_string(c.image.ny) + "x" + std::to_string(c.image.nx) + ".raw";
}

/// @return whether the file was written.
inline bool write_file(const std::filesystem::path &path, const Bytes &bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char *>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    out.close();
    return static_cast<bool>(out);
}

inline bool write_text(const std::filesystem::path &path, const std::string &text) {
    return write_file(path, Bytes(text.begin(), text.end()));
}

/// Writes the files of a case.
///
/// @return whether every file was written.
inline bool write_case(const std::filesystem::path &directory, const Case &c) {
    const ccsds123::Parameters params = c.parameters();
    bool ok =
        write_file(directory / raw_name(c), raw_file(c)) &&
        write_file(directory / (c.name + "-hdr.bin"), verify123::written_header(params)) &&
        write_file(directory / (c.name + "-optional_tables.bin"), optional_tables_file(c)) &&
        write_file(directory / (c.name + "-error_limits.bin"), error_limits_file(c)) &&
        write_file(directory / (c.name + "-hybrid_initial_accumulators.bin"), accumulators_file(c));
    for (std::size_t i = 0; i <= 15U; ++i) {
        const std::string text =
            i < c.tables.size() ? table_text(c.image, params.header.supplementary_tables[i]) : "";
        ok = ok && write_text(directory / (c.name + "-sit_" + std::to_string(i) + ".txt"), text);
    }
    return ok;
}

} // namespace cross_check

#endif // CCSDS123X0B2_MAIN_CROSS_CHECK_SUPPORT_HPP
