// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_header_roundtrip and fuzz_header_writer, described once for the harnesses
// (parse) and for the case generator (serialize). Every input stands for a VALID set of
// everything that the header carries; the large tables are synthesized from a few bytes, so that
// the extreme sizes need only a small file.
//
//   fixed part, 156 bytes (all fields little endian)
//     nx_scale nx ny_scale ny nz_scale nz   each dimension is, by scale % 32: 0 to 29: 1 + v % 8;
//                      30: 1 + v % 600; 31: 1 + v (1 to 65536)
//     depth            D = 2 + v % 31
//     image_flags      bit 0 signed; bit 1 BSQ; bits 2-3 coder (value % 3)
//     user_data        the User-Defined Data byte
//     m (2)            M = NZ when v = 65535, else 1 + v % NZ
//     word             B = 1 + v % 8
//     p                P = v % 16
//     mode             bit 0 reduced mode; bits 1-2 local sum type (NX = 1 forces reduced mode
//                      and a column-oriented type, keeping bit 1)
//     omega            Omega = 4 + v % 16
//     r                R = 64 when v = 255, else low + v % (65 - low), low the smallest R
//     tinc             log2 tinc = 4 + v % 8
//     vmin vmax        vmin = -6 + v % 16; vmax = vmin + v % (10 - vmin)
//     weight_flags     bit 0 custom initialization; bit 1 init table (needs bit 0); bit 2
//                      weight exponent offset flag; bit 3 offset table (needs bit 2)
//     q                Q = 3 + v % (Omega + 1)
//     theta            Theta = v % 5
//     sr_flags         bit 0 Sample Representative Flag (needs Theta > 0); bit 1 band-varying
//                      damping (needs bit 0); bit 2 damping table (needs bit 1); bit 3
//                      band-varying offset (needs bit 0); bit 4 offset table (needs bit 3)
//     fixed_damping    v % 2^Theta (used with the Sample Representative Flag)
//     fixed_offset     v % 2^Theta (used with the flag and not lossless)
//     fidelity         bits 0-1 method; bit 2 periodic updating (not lossless, BI only); bit 3
//                      absolute limits band dependent; bit 4 relative limits band dependent
//     u                u = v % 10
//     da dr            DA, DR = 1 + v % min(D - 1, 16)
//     abs_constant (2) A* = 2^DA - 1 when v = 65535, else v % 2^DA
//     rel_constant (2) R*, likewise with DR
//     umax             Umax = 8 + v % 25
//     gamma0           gamma0 = 1 + v % 8
//     gamma_star       gamma* = low + v % (12 - low), low = max(4, gamma0 + 1)
//     acc_flags        bit 0 K specified; bit 1 accumulator table (sample-adaptive without K)
//     k                K = v % (min(D - 2, 14) + 1)
//     block_size       J = 8 * 2^(v % 4)
//     interval (2)     r = 1 + v % 4096
//     block_flags      bit 0 restricted code options (only when D <= 4)
//     tau              tau = v % 16
//     value_mode       how the values of the per-band and supplementary tables are made,
//                      v % 5: all minimum; all maximum; from the tail bytes, 4 per value,
//                      cyclically; pseudo-random from the seed; minimum and maximum in turn
//     seed (4)         of the pseudo-random values
//     tables           15 records of 7 bytes: type (v % 3); purpose (v % 11: 0 to 4, 10 to
//                      15); structure (v % 4; replaced by zero-dimensional when the elements
//                      of all tables would exceed 2^18); user data (v % 16); depth (DI = 1 +
//                      v % 32, or DF = 1 + v % 23); exponent depth (DE = 2 + v % 7); bias
//                      (v % 2^DE)
//   tail     rest      the bytes of value mode 2
#ifndef CCSDS123X0B2_FUZZ_FORMAT_HEADER_HPP
#define CCSDS123X0B2_FUZZ_FORMAT_HEADER_HPP

#include "../../common/fuzz/format_field.hpp"

#include <algorithm>
#include <array>
#include <ccsds123x0b2/core/header_params.hpp>
#include <cstdint>
#include <span>
#include <type_traits>
#include <vector>

namespace inputfmt::header {

/// The raw fields of one supplementary table record.
struct TableRecord {
    std::uint8_t type = 0;
    std::uint8_t purpose = 0;
    std::uint8_t structure = 0;
    std::uint8_t user_data = 0;
    std::uint8_t depth = 0;
    std::uint8_t exponent_depth = 0;
    std::uint8_t bias = 0;
};

/// The raw field values of an input; parameters() gives them their meaning.
struct Input {
    std::uint8_t nx_scale = 0;
    std::uint16_t nx = 0;
    std::uint8_t ny_scale = 0;
    std::uint16_t ny = 0;
    std::uint8_t nz_scale = 0;
    std::uint16_t nz = 0;
    std::uint8_t depth = 14;
    std::uint8_t image_flags = 0;
    std::uint8_t user_data = 0;
    std::uint16_t m = 0;
    std::uint8_t word = 0;
    std::uint8_t p = 0;
    std::uint8_t mode = 0;
    std::uint8_t omega = 0;
    std::uint8_t r = 255;
    std::uint8_t tinc = 0;
    std::uint8_t vmin = 5;
    std::uint8_t vmax = 4;
    std::uint8_t weight_flags = 0;
    std::uint8_t q = 0;
    std::uint8_t theta = 0;
    std::uint8_t sr_flags = 0;
    std::uint8_t fixed_damping = 0;
    std::uint8_t fixed_offset = 0;
    std::uint8_t fidelity = 0;
    std::uint8_t u = 0;
    std::uint8_t da = 0;
    std::uint8_t dr = 0;
    std::uint16_t abs_constant = 0;
    std::uint16_t rel_constant = 0;
    std::uint8_t umax = 10;
    std::uint8_t gamma0 = 0;
    std::uint8_t gamma_star = 0;
    std::uint8_t acc_flags = 1;
    std::uint8_t k = 0;
    std::uint8_t block_size = 1;
    std::uint16_t interval = 4095;
    std::uint8_t block_flags = 0;
    std::uint8_t tau = 0;
    std::uint8_t value_mode = 0;
    std::uint32_t seed = 0;
    std::array<TableRecord, ccsds123::kMaxSupplementaryTables> tables = {};
    std::vector<std::uint8_t> values; ///< the tail
};

/// Calls visit(size in bytes, member) for every fixed field, in file order.
///
/// @param[in,out] input an Input or a const Input.
/// @param[in] visit the function.
template <typename InputType, typename Visit> void for_each_field(InputType &input, Visit visit) {
    visit(1U, input.nx_scale);
    visit(2U, input.nx);
    visit(1U, input.ny_scale);
    visit(2U, input.ny);
    visit(1U, input.nz_scale);
    visit(2U, input.nz);
    visit(1U, input.depth);
    visit(1U, input.image_flags);
    visit(1U, input.user_data);
    visit(2U, input.m);
    visit(1U, input.word);
    visit(1U, input.p);
    visit(1U, input.mode);
    visit(1U, input.omega);
    visit(1U, input.r);
    visit(1U, input.tinc);
    visit(1U, input.vmin);
    visit(1U, input.vmax);
    visit(1U, input.weight_flags);
    visit(1U, input.q);
    visit(1U, input.theta);
    visit(1U, input.sr_flags);
    visit(1U, input.fixed_damping);
    visit(1U, input.fixed_offset);
    visit(1U, input.fidelity);
    visit(1U, input.u);
    visit(1U, input.da);
    visit(1U, input.dr);
    visit(2U, input.abs_constant);
    visit(2U, input.rel_constant);
    visit(1U, input.umax);
    visit(1U, input.gamma0);
    visit(1U, input.gamma_star);
    visit(1U, input.acc_flags);
    visit(1U, input.k);
    visit(1U, input.block_size);
    visit(2U, input.interval);
    visit(1U, input.block_flags);
    visit(1U, input.tau);
    visit(1U, input.value_mode);
    visit(4U, input.seed);
    for (auto &table : input.tables) {
        visit(1U, table.type);
        visit(1U, table.purpose);
        visit(1U, table.structure);
        visit(1U, table.user_data);
        visit(1U, table.depth);
        visit(1U, table.exponent_depth);
        visit(1U, table.bias);
    }
}

inline constexpr std::size_t kFixedSize = 156;
inline constexpr std::size_t kMaxTail = 4096;

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return the fields and the tail.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    std::size_t offset = 0;
    for_each_field(in, [&](unsigned size, auto &member) {
        member = static_cast<std::remove_reference_t<decltype(member)>>(
            get(data, offset, Field{.offset = 0, .size = size}));
        offset += size;
    });
    require(offset == kFixedSize);
    const Region tail = tail_region(data.size(), kFixedSize);
    const std::size_t size = std::min(tail.size, kMaxTail);
    in.values.assign(data.begin() + static_cast<std::ptrdiff_t>(tail.start),
                     data.begin() + static_cast<std::ptrdiff_t>(tail.start + size));
    return in;
}

/// @param[in] in an input with at most kMaxTail tail bytes.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    require(in.values.size() <= kMaxTail);
    std::vector<std::uint8_t> out;
    std::size_t offset = 0;
    for_each_field(in, [&](unsigned size, const auto &member) {
        put(out, offset, Field{.offset = 0, .size = size}, member);
        offset += size;
    });
    require(offset == kFixedSize);
    out.insert(out.end(), in.values.begin(), in.values.end());
    return out;
}

/// The values of the tables, by value mode.
class ValueStream {
  public:
    /// @param[in] in the input; it must outlive the stream.
    explicit ValueStream(const Input &in)
        : tail_(in.values), mode_(in.value_mode % 5U),
          state_(0x9E3779B97F4A7C15ULL ^ (std::uint64_t{in.seed} << 1U)) {}

    /// @param[in] largest the largest value allowed.
    /// @return the next value, 0 to largest.
    [[nodiscard]] std::uint64_t draw(std::uint64_t largest) {
        ++count_;
        std::uint64_t raw = 0;
        switch (mode_) {
        case 0:
            return 0U;
        case 1:
            return largest;
        case 2:
            for (unsigned i = 0; i < 4U && !tail_.empty(); ++i) {
                raw |= std::uint64_t{tail_[at_++ % tail_.size()]} << (8U * i);
            }
            break;
        case 3:
            state_ ^= state_ << 13U; // xorshift
            state_ ^= state_ >> 7U;
            state_ ^= state_ << 17U;
            raw = state_ >> 8U;
            break;
        default:
            return count_ % 2U == 0U ? largest : 0U;
        }
        return largest == ~std::uint64_t{0} ? raw : raw % (largest + 1U);
    }

    /// @param[in] low the smallest value allowed.
    /// @param[in] high the largest value allowed.
    /// @return the next value, low to high.
    [[nodiscard]] std::int64_t draw_signed(std::int64_t low, std::int64_t high) {
        return low + static_cast<std::int64_t>(draw(static_cast<std::uint64_t>(high - low)));
    }

  private:
    std::span<const std::uint8_t> tail_;
    unsigned mode_;
    std::uint64_t state_;
    std::size_t at_ = 0;
    std::uint64_t count_ = 0;
};

/// A set of parameters with the memory its views point into. It can be moved, not copied.
struct ParameterSet {
    ccsds123::ImageParams image;
    ccsds123::PredictorParams predictor;
    ccsds123::EncodingParams encoding;
    ccsds123::HeaderParams header;
    std::vector<ccsds123::BandParams> bands;
    std::vector<std::uint8_t> accumulators;
    std::vector<ccsds123::SupplementaryTable> tables;
    std::vector<std::vector<std::uint32_t>> elements;

    ParameterSet() = default;
    ParameterSet(const ParameterSet &) = delete;
    ParameterSet &operator=(const ParameterSet &) = delete;
    ParameterSet(ParameterSet &&) = default;
    ParameterSet &operator=(ParameterSet &&) = default;
    ~ParameterSet() = default;
};

/// Largest number of supplementary table elements of one input, over all tables.
inline constexpr std::uint64_t kElementBudget = std::uint64_t{1} << 18U;

namespace detail {

inline std::uint32_t dimension(std::uint8_t scale, std::uint16_t value) {
    switch (scale % 32U) {
    case 30:
        return 1U + value % 600U;
    case 31:
        return 1U + value;
    default:
        return 1U + value % 8U;
    }
}

inline void image_of(const Input &in, ParameterSet &set) {
    set.image.nx = dimension(in.nx_scale, in.nx);
    set.image.ny = dimension(in.ny_scale, in.ny);
    set.image.nz = dimension(in.nz_scale, in.nz);
    set.image.dynamic_range = static_cast<std::uint8_t>(2U + in.depth % 31U);
    set.image.signed_samples = (in.image_flags & 1U) != 0U;
}

inline void predictor_scalars(const Input &in, ParameterSet &set) {
    ccsds123::PredictorParams &p = set.predictor;
    const bool narrow_image = set.image.nx == 1U;
    p.prediction_bands = static_cast<std::uint8_t>(in.p % 16U);
    p.mode = narrow_image || (in.mode & 1U) != 0U ? ccsds123::PredictionMode::Reduced
                                                  : ccsds123::PredictionMode::Full;
    unsigned sum = (in.mode >> 1U) & 3U;
    if (narrow_image) {
        sum = 2U + (sum & 1U);
    }
    p.local_sum_type = static_cast<ccsds123::LocalSumType>(sum);
    const unsigned omega = 4U + in.omega % 16U;
    p.weight_resolution = static_cast<std::uint8_t>(omega);
    const unsigned low = std::max(32U, set.image.dynamic_range + omega + 2U);
    p.register_size = static_cast<std::uint8_t>(in.r == 255U ? 64U : low + in.r % (65U - low));
    p.update_interval_log2 = static_cast<std::uint8_t>(4U + in.tinc % 8U);
    const int vmin = -6 + static_cast<int>(in.vmin % 16U);
    p.update_exponent_initial = static_cast<std::int8_t>(vmin);
    p.update_exponent_final = static_cast<std::int8_t>(vmin + in.vmax % (10 - vmin));
    p.weight_init_method = (in.weight_flags & 1U) != 0U ? ccsds123::WeightInitMethod::Custom
                                                        : ccsds123::WeightInitMethod::Default;
    p.weight_init_resolution = static_cast<std::uint8_t>(3U + in.q % (omega + 1U));
    p.representative_resolution = static_cast<std::uint8_t>(in.theta % 5U);
}

inline void header_flags(const Input &in, ParameterSet &set) {
    ccsds123::HeaderParams &h = set.header;
    const auto bit = [](std::uint8_t flags, unsigned n) { return ((flags >> n) & 1U) != 0U; };
    h.user_defined_data = in.user_data;
    h.weight_init_table_flag = bit(in.weight_flags, 0) && bit(in.weight_flags, 1);
    h.weight_exponent_offset_flag = bit(in.weight_flags, 2);
    h.weight_exponent_offset_table_flag = h.weight_exponent_offset_flag && bit(in.weight_flags, 3);
    h.sample_representative_flag =
        set.predictor.representative_resolution > 0U && bit(in.sr_flags, 0);
    h.band_varying_damping_flag = h.sample_representative_flag && bit(in.sr_flags, 1);
    h.damping_table_flag = h.band_varying_damping_flag && bit(in.sr_flags, 2);
    h.band_varying_offset_flag = h.sample_representative_flag && bit(in.sr_flags, 3);
    h.offset_table_flag = h.band_varying_offset_flag && bit(in.sr_flags, 4);
}

inline std::uint16_t limit_constant(std::uint16_t raw, unsigned depth) {
    const std::uint32_t largest = (1U << depth) - 1U;
    return static_cast<std::uint16_t>(raw == 65535U ? largest : raw % (largest + 1U));
}

inline void fidelity_of(const Input &in, ParameterSet &set) {
    ccsds123::FidelityParams &f = set.predictor.fidelity;
    const bool bsq = set.encoding.order == ccsds123::SampleOrder::BandSequential;
    f.method = static_cast<ccsds123::FidelityMethod>(in.fidelity & 3U);
    f.periodic_update =
        f.method != ccsds123::FidelityMethod::Lossless && !bsq && (in.fidelity & 4U) != 0U;
    f.update_period_exponent = static_cast<std::uint8_t>(in.u % 10U);
    const unsigned deepest = std::min(set.image.dynamic_range - 1U, 16U);
    f.absolute.bit_depth = static_cast<std::uint8_t>(1U + in.da % deepest);
    f.relative.bit_depth = static_cast<std::uint8_t>(1U + in.dr % deepest);
    f.absolute.assignment = (in.fidelity & 8U) != 0U
                                ? ccsds123::ErrorLimitAssignment::BandDependent
                                : ccsds123::ErrorLimitAssignment::BandIndependent;
    f.relative.assignment = (in.fidelity & 16U) != 0U
                                ? ccsds123::ErrorLimitAssignment::BandDependent
                                : ccsds123::ErrorLimitAssignment::BandIndependent;
    f.absolute.constant = limit_constant(in.abs_constant, f.absolute.bit_depth);
    f.relative.constant = limit_constant(in.rel_constant, f.relative.bit_depth);
}

inline void encoding_of(const Input &in, ParameterSet &set) {
    ccsds123::EncodingParams &e = set.encoding;
    e.order = (in.image_flags & 2U) != 0U ? ccsds123::SampleOrder::BandSequential
                                          : ccsds123::SampleOrder::BandInterleaved;
    e.interleaving_depth = in.m == 65535U ? set.image.nz : 1U + in.m % set.image.nz;
    e.output_word_size = static_cast<std::uint8_t>(1U + in.word % 8U);
    e.coder = static_cast<ccsds123::EntropyCoderType>(((in.image_flags >> 2U) & 3U) % 3U);
    const auto umax = static_cast<std::uint8_t>(8U + in.umax % 25U);
    const unsigned gamma0 = 1U + in.gamma0 % 8U;
    const unsigned low = std::max(4U, gamma0 + 1U);
    const auto gamma_star = static_cast<std::uint8_t>(low + in.gamma_star % (12U - low));
    e.sample_adaptive.unary_length_limit = umax;
    e.sample_adaptive.rescaling_counter_size = gamma_star;
    e.sample_adaptive.initial_count_exponent = static_cast<std::uint8_t>(gamma0);
    e.sample_adaptive.use_accumulator_constant = (in.acc_flags & 1U) != 0U;
    const unsigned largest_k = std::min(set.image.dynamic_range - 2U, 14U);
    e.sample_adaptive.accumulator_constant = static_cast<std::uint8_t>(in.k % (largest_k + 1U));
    set.header.accumulator_init_table_flag =
        e.coder == ccsds123::EntropyCoderType::SampleAdaptive &&
        !e.sample_adaptive.use_accumulator_constant && (in.acc_flags & 2U) != 0U;
    e.hybrid.unary_length_limit = umax;
    e.hybrid.rescaling_counter_size = gamma_star;
    e.hybrid.initial_count_exponent = static_cast<std::uint8_t>(gamma0);
    e.block_adaptive.block_size = static_cast<std::uint8_t>(8U << (in.block_size % 4U));
    e.block_adaptive.reference_sample_interval =
        static_cast<std::uint16_t>(1U + in.interval % 4096U);
    e.block_adaptive.restricted_code_options =
        set.image.dynamic_range <= 4U && (in.block_flags & 1U) != 0U;
}

/// An error limit of a band: in its range where it is used, any value where it is ignored.
inline std::uint16_t band_limit(const ccsds123::FidelityParams &f, bool used,
                                const ccsds123::ErrorLimitParams &limits, ValueStream &values) {
    const bool in_use = used && !f.periodic_update &&
                        limits.assignment == ccsds123::ErrorLimitAssignment::BandDependent;
    return static_cast<std::uint16_t>(values.draw(in_use ? (1U << limits.bit_depth) - 1U : 65535U));
}

inline void band_representative(const Input &in, const ParameterSet &set, ValueStream &values,
                                ccsds123::BandParams &band) {
    if (!set.header.sample_representative_flag) {
        return; // damping and offset are zero
    }
    const unsigned largest = (1U << set.predictor.representative_resolution) - 1U;
    const bool lossless = set.predictor.fidelity.method == ccsds123::FidelityMethod::Lossless;
    band.damping = static_cast<std::uint8_t>(set.header.band_varying_damping_flag
                                                 ? values.draw(largest)
                                                 : in.fixed_damping % (largest + 1U));
    if (!lossless) {
        band.offset = static_cast<std::uint8_t>(set.header.band_varying_offset_flag
                                                    ? values.draw(largest)
                                                    : in.fixed_offset % (largest + 1U));
    }
}

/// A weight exponent offset in use, which is zero unless the flag allows others.
inline std::int8_t weight_offset(const ParameterSet &set, ValueStream &values) {
    return static_cast<std::int8_t>(
        set.header.weight_exponent_offset_flag ? values.draw_signed(-6, 5) : 0);
}

inline void band_weights(const ParameterSet &set, std::uint32_t z, ValueStream &values,
                         ccsds123::BandParams &band) {
    const bool full = set.predictor.mode == ccsds123::PredictionMode::Full;
    const bool custom = set.predictor.weight_init_method == ccsds123::WeightInitMethod::Custom;
    const std::int64_t half = std::int64_t{1} << (set.predictor.weight_init_resolution - 1U);
    const unsigned previous = std::min<std::uint32_t>(z, set.predictor.prediction_bands);
    // Values that are ignored get arbitrary contents.
    band.intra_band_offset =
        full ? weight_offset(set, values) : static_cast<std::int8_t>(values.draw_signed(-128, 127));
    for (unsigned i = 0; i < ccsds123::kMaxPredictionBands; ++i) {
        band.inter_band_offset[i] = i < previous
                                        ? weight_offset(set, values)
                                        : static_cast<std::int8_t>(values.draw_signed(-128, 127));
        band.central_weight_init[i] = static_cast<std::int32_t>(
            custom && i < previous ? values.draw_signed(-half, half - 1)
                                   : values.draw_signed(INT32_MIN, INT32_MAX));
    }
    std::ranges::generate(band.directional_weight_init, [&] {
        return static_cast<std::int32_t>(custom && full ? values.draw_signed(-half, half - 1)
                                                        : values.draw_signed(INT32_MIN, INT32_MAX));
    });
}

inline void bands_of(const Input &in, ValueStream &values, ParameterSet &set) {
    const ccsds123::FidelityParams &f = set.predictor.fidelity;
    set.bands.resize(set.image.nz);
    for (std::uint32_t z = 0; z < set.image.nz; ++z) {
        ccsds123::BandParams &band = set.bands[z];
        band.absolute_error_limit =
            band_limit(f, ccsds123::uses_absolute_limits(f.method), f.absolute, values);
        band.relative_error_limit =
            band_limit(f, ccsds123::uses_relative_limits(f.method), f.relative, values);
        band_representative(in, set, values, band);
        band_weights(set, z, values, band);
    }
    if (set.encoding.coder == ccsds123::EntropyCoderType::SampleAdaptive &&
        !set.encoding.sample_adaptive.use_accumulator_constant) {
        const unsigned largest = std::min(set.image.dynamic_range - 2U, 14U);
        set.accumulators.resize(set.image.nz);
        std::ranges::generate(set.accumulators,
                              [&] { return static_cast<std::uint8_t>(values.draw(largest)); });
    }
}

inline ccsds123::SupplementaryTable table_of(const TableRecord &record) {
    ccsds123::SupplementaryTable table;
    table.type = static_cast<ccsds123::TableType>(record.type % 3U);
    const unsigned purpose = record.purpose % 11U;
    table.purpose = static_cast<std::uint8_t>(purpose < 5U ? purpose : purpose + 5U);
    table.structure = static_cast<ccsds123::TableStructure>(record.structure % 4U);
    table.user_defined_data = static_cast<std::uint8_t>(record.user_data % 16U);
    if (table.type == ccsds123::TableType::Float) {
        table.significand_bit_depth = static_cast<std::uint8_t>(1U + record.depth % 23U);
        table.exponent_bit_depth = static_cast<std::uint8_t>(2U + record.exponent_depth % 7U);
        table.exponent_bias =
            static_cast<std::uint8_t>(record.bias % (1U << table.exponent_bit_depth));
    } else {
        table.bit_depth = static_cast<std::uint8_t>(1U + record.depth % 32U);
    }
    return table;
}

inline void tables_of(const Input &in, ValueStream &values, ParameterSet &set) {
    const unsigned tau = in.tau % 16U;
    std::uint64_t used = 0;
    set.elements.resize(tau);
    for (unsigned i = 0; i < tau; ++i) {
        ccsds123::SupplementaryTable table = table_of(in.tables.at(i));
        std::uint64_t count = ccsds123::supplementary_element_count(set.image, table.structure);
        // One element is left for each of the tables still to come.
        if (used + count + (tau - 1U - i) > kElementBudget) {
            table.structure = ccsds123::TableStructure::ZeroDimensional;
            count = 1U;
        }
        used += count;
        const unsigned width = ccsds123::supplementary_element_width(table);
        const std::uint64_t largest = (std::uint64_t{1} << width) - 1U;
        set.elements[i].resize(static_cast<std::size_t>(count));
        std::ranges::generate(set.elements[i],
                              [&] { return static_cast<std::uint32_t>(values.draw(largest)); });
        table.elements = {set.elements[i].data(), set.elements[i].size()};
        set.tables.push_back(table);
    }
}

} // namespace detail

/// @param[in] in raw field values.
/// @return the valid parameters they stand for.
[[nodiscard]] inline ParameterSet parameters(const Input &in) {
    ParameterSet set;
    detail::image_of(in, set);
    detail::predictor_scalars(in, set);
    detail::header_flags(in, set);
    detail::encoding_of(in, set);
    detail::fidelity_of(in, set);
    ValueStream values(in);
    detail::tables_of(in, values, set);
    detail::bands_of(in, values, set);
    set.predictor.bands = {set.bands.data(), set.bands.size()};
    set.encoding.sample_adaptive.accumulator_table = {set.accumulators.data(),
                                                      set.accumulators.size()};
    set.header.supplementary_tables = {set.tables.data(), set.tables.size()};
    return set;
}

} // namespace inputfmt::header

#endif // CCSDS123X0B2_FUZZ_FORMAT_HEADER_HPP
