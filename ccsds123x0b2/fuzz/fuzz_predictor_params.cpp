// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: parameter validation. Input format: format_predictor_params.hpp. Arbitrary sets of
// parameters, many of them just inside or just outside their ranges, are given to the validate
// functions of the core and to Predictor::init, and compared with a plain list of the
// constraints of the standard written in this file.
//
// Properties:
//   - validate_image_params, validate_predictor_params, validate_encoding_params,
//     validate_hybrid_initial_accumulators and validate_header_params accept exactly the sets
//     that satisfy the constraints (each is checked only when the sets before it are valid, as
//     their preconditions require);
//   - Predictor::init returns InvalidImageParameter, InvalidPredictorParameter (also for a bad
//     order, or periodic updating with BSQ order), UnsupportedByConfiguration or
//     InsufficientMemory as documented, for the full build and for reduced builds.
//
// @req 3.2.2 3.3.1 3.5 4.2 4.3 4.4 4.6 4.7.2 4.8.2 4.9.1 4.10.2 4.10.4 5.2.2 5.3 5.4.2 5.4.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds123x0b2/core/header_params.hpp>
#include <ccsds123x0b2/core/predictor.hpp>
#include <devtool/fuzz.hpp>

#include "format_predictor_params.hpp"
#include "predictor_checks.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <vector>

namespace {

namespace fmt = inputfmt::predictor_params;
using ccsds123::Status;
using testing123::require;
using Int = std::int64_t;

/// Largest NZ for which the per-band parts are built and checked.
constexpr std::uint32_t kMaxBandsChecked = 64;
/// Largest number of table elements that the harness stores.
constexpr std::uint64_t kMaxElements = 4096;

std::uint32_t dimension_of(std::uint8_t code) {
    if (code < 200U) {
        return 1U + code % 5U;
    }
    const std::array<std::uint32_t, 6> special = {0U, 40U, 65535U, 65536U, 65537U, 0xFFFFFFFFU};
    return special[(code - 200U) % special.size()];
}

/// @return 2^bits, for bits below 63.
Int two_to(Int bits) { return static_cast<Int>(std::uint64_t{1} << static_cast<unsigned>(bits)); }

/// The setting counts from `smallest`: byte b stands for smallest + b % 40 - 2.
Int near(Int smallest, std::uint8_t byte) { return smallest + byte % 40U - 2; }

/// A 32-bit code for a value with a range [low, high]: inside it, at one of its edges, or
/// anything.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a range and a code
Int value_near(Int low, Int high, std::uint32_t code) {
    const Int rest = code / 4U;
    switch (code % 4U) {
    case 0:
        return low + rest % (high - low + 1);
    case 1:
        return low - 2 + rest % 3;
    case 2:
        return high + rest % 3;
    default:
        return rest;
    }
}

struct Everything {
    ccsds123::ImageParams image;
    ccsds123::PredictorParams predictor;
    ccsds123::EncodingParams encoding;
    ccsds123::HeaderParams header;
    std::vector<ccsds123::BandParams> bands;
    std::vector<std::uint8_t> accumulator_table;
    std::vector<std::uint64_t> initial_accumulators;
    std::vector<ccsds123::SupplementaryTable> tables;
    std::vector<std::uint32_t> elements;
};

template <typename T> T to(Int value) { return static_cast<T>(value); }

void build_image(const fmt::Input &in, Everything &e) {
    e.image.nx = dimension_of(in.setting[fmt::kNx]);
    e.image.ny = dimension_of(in.setting[fmt::kNy]);
    e.image.nz = dimension_of(in.setting[fmt::kNz]);
    e.image.dynamic_range = to<std::uint8_t>(near(2, in.setting[fmt::kDynamicRange]));
    e.image.signed_samples = (in.setting[fmt::kSigned] & 1U) != 0U;
}

void build_predictor(const fmt::Input &in, Everything &e) {
    const auto &s = in.setting;
    ccsds123::PredictorParams &p = e.predictor;
    p.prediction_bands = to<std::uint8_t>(near(0, s[fmt::kBands]));
    p.mode = static_cast<ccsds123::PredictionMode>(s[fmt::kMode] % 3U);
    p.local_sum_type = static_cast<ccsds123::LocalSumType>(s[fmt::kSumType] % 6U);
    p.weight_resolution = to<std::uint8_t>(near(4, s[fmt::kOmega]));
    const Int smallest_register =
        std::max<Int>(32, Int{e.image.dynamic_range} + p.weight_resolution + 2);
    p.register_size = to<std::uint8_t>(near(smallest_register, s[fmt::kRegister]));
    p.update_interval_log2 = to<std::uint8_t>(near(4, s[fmt::kInterval]));
    p.update_exponent_initial = to<std::int8_t>(near(-6, s[fmt::kVmin]));
    p.update_exponent_final = to<std::int8_t>(near(-6, s[fmt::kVmax]));
    p.weight_init_method = static_cast<ccsds123::WeightInitMethod>(s[fmt::kInitMethod] % 3U);
    p.weight_init_resolution = to<std::uint8_t>(near(3, s[fmt::kQ]));
    p.representative_resolution = to<std::uint8_t>(near(0, s[fmt::kTheta]));
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the three settings of one kind of limit
ccsds123::ErrorLimitParams limit_params(std::uint8_t depth, std::uint8_t assignment,
                                        std::uint32_t constant) {
    ccsds123::ErrorLimitParams limits;
    limits.bit_depth = to<std::uint8_t>(near(1, depth));
    limits.assignment = static_cast<ccsds123::ErrorLimitAssignment>(assignment % 3U);
    const unsigned width = limits.bit_depth <= 16U ? limits.bit_depth : 16U;
    limits.constant = to<std::uint16_t>(value_near(0, two_to(width) - 1, constant));
    return limits;
}

void build_fidelity(const fmt::Input &in, Everything &e) {
    const auto &s = in.setting;
    ccsds123::FidelityParams &f = e.predictor.fidelity;
    f.method = static_cast<ccsds123::FidelityMethod>(s[fmt::kMethod] % 5U);
    f.absolute =
        limit_params(s[fmt::kDa], s[fmt::kAbsoluteAssignment], in.wide[fmt::kAbsoluteConstant]);
    f.relative =
        limit_params(s[fmt::kDr], s[fmt::kRelativeAssignment], in.wide[fmt::kRelativeConstant]);
    f.periodic_update = (s[fmt::kPeriodic] & 1U) != 0U;
    f.update_period_exponent = to<std::uint8_t>(near(0, s[fmt::kPeriodExponent]));
}

/// Puts the per-band values into one chosen band; the others stay zero.
void build_special_band(const fmt::Input &in, Everything &e) {
    const auto &s = in.setting;
    const ccsds123::PredictorParams &p = e.predictor;
    ccsds123::BandParams &band = e.bands[s[fmt::kSpecialBand] % e.bands.size()];
    const unsigned index = s[fmt::kSpecialIndex] % ccsds123::kMaxPredictionBands;
    const unsigned theta = p.representative_resolution <= 4U ? p.representative_resolution : 4U;
    const unsigned q = std::clamp<unsigned>(p.weight_init_resolution, 1U, 22U);
    const Int half = two_to(q - 1U);
    const unsigned da = std::min<unsigned>(p.fidelity.absolute.bit_depth, 16U);
    const unsigned dr = std::min<unsigned>(p.fidelity.relative.bit_depth, 16U);
    band.damping = to<std::uint8_t>(value_near(0, two_to(theta) - 1, s[fmt::kDamping]));
    band.offset = to<std::uint8_t>(value_near(0, two_to(theta) - 1, s[fmt::kOffset]));
    band.intra_band_offset = to<std::int8_t>(near(-6, s[fmt::kIntraOffset]));
    band.inter_band_offset[index] = to<std::int8_t>(near(-6, s[fmt::kInterOffset]));
    band.absolute_error_limit =
        to<std::uint16_t>(value_near(0, two_to(da) - 1, in.wide[fmt::kBandAbsolute]));
    band.relative_error_limit =
        to<std::uint16_t>(value_near(0, two_to(dr) - 1, in.wide[fmt::kBandRelative]));
    band.directional_weight_init[s[fmt::kDirectionalIndex] % 3U] =
        to<std::int32_t>(value_near(-half, half - 1, in.wide[fmt::kDirectionalInit]));
    band.central_weight_init[index] =
        to<std::int32_t>(value_near(-half, half - 1, in.wide[fmt::kCentralInit]));
}

void build_bands(const fmt::Input &in, Everything &e) {
    e.bands.assign(e.image.nz, ccsds123::BandParams{});
    build_special_band(in, e);
    const bool short_table = in.setting[fmt::kBandCount] % 8U == 7U;
    e.predictor.bands = {e.bands.data(), e.bands.size() - (short_table ? 1U : 0U)};
}

void build_sample_adaptive(const fmt::Input &in, Everything &e) {
    const auto &s = in.setting;
    ccsds123::SampleAdaptiveParams &p = e.encoding.sample_adaptive;
    p.unary_length_limit = to<std::uint8_t>(near(8, s[fmt::kUmax]));
    p.initial_count_exponent = to<std::uint8_t>(near(1, s[fmt::kGamma0]));
    p.rescaling_counter_size = to<std::uint8_t>(near(4, s[fmt::kGammaStar]));
    p.use_accumulator_constant = (s[fmt::kUseConstant] & 1U) != 0U;
    p.accumulator_constant = to<std::uint8_t>(near(0, s[fmt::kConstantK]));
    e.accumulator_table.assign(e.image.nz, 0U);
    e.accumulator_table[s[fmt::kSpecialBand] % e.image.nz] =
        to<std::uint8_t>(near(0, s[fmt::kTableValue]));
    const bool short_table = s[fmt::kTableSize] % 8U == 7U;
    p.accumulator_table = {e.accumulator_table.data(),
                           e.accumulator_table.size() - (short_table ? 1U : 0U)};
}

void build_encoding(const fmt::Input &in, Everything &e) {
    const auto &s = in.setting;
    ccsds123::EncodingParams &c = e.encoding;
    c.order = static_cast<ccsds123::SampleOrder>(s[fmt::kOrder] % 3U);
    c.interleaving_depth = to<std::uint32_t>(near(1, s[fmt::kDepth]));
    c.output_word_size = to<std::uint8_t>(near(1, s[fmt::kWordSize]));
    c.coder = static_cast<ccsds123::EntropyCoderType>(s[fmt::kCoder] % 4U);
    build_sample_adaptive(in, e);
    c.hybrid.unary_length_limit = c.sample_adaptive.unary_length_limit;
    c.hybrid.initial_count_exponent = c.sample_adaptive.initial_count_exponent;
    c.hybrid.rescaling_counter_size = c.sample_adaptive.rescaling_counter_size;
    const unsigned bits =
        std::min<unsigned>(unsigned{e.image.dynamic_range} + c.hybrid.initial_count_exponent, 62U);
    e.initial_accumulators.assign(e.image.nz, 0U);
    e.initial_accumulators.back() =
        static_cast<std::uint64_t>(value_near(0, two_to(bits) - 1, in.wide[fmt::kAccumulator]));
    const bool short_table = s[fmt::kTableSize] % 16U == 15U;
    c.hybrid.initial_accumulators = {e.initial_accumulators.data(),
                                     e.initial_accumulators.size() - (short_table ? 1U : 0U)};
    const std::array<std::uint8_t, 8> sizes = {8U, 16U, 32U, 64U, 0U, 4U, 12U, 65U};
    c.block_adaptive.block_size = sizes[s[fmt::kBlockSize] % sizes.size()];
    c.block_adaptive.reference_sample_interval =
        to<std::uint16_t>(value_near(1, 4096, in.wide[fmt::kReferenceInterval]));
    c.block_adaptive.restricted_code_options = (s[fmt::kRestricted] & 1U) != 0U;
}

std::uint64_t element_count_of(const ccsds123::ImageParams &image, unsigned structure) {
    const std::array<std::uint64_t, 4> counts = {1U, image.nz, std::uint64_t{image.nz} * image.nx,
                                                 std::uint64_t{image.ny} * image.nx};
    return structure < counts.size() ? counts[structure] : 0U;
}

void build_table(const fmt::Input &in, Everything &e, ccsds123::SupplementaryTable &t) {
    const auto &s = in.setting;
    t.type = static_cast<ccsds123::TableType>(s[fmt::kTableType] % 4U);
    t.purpose = to<std::uint8_t>(s[fmt::kTablePurpose] % 20U);
    t.structure = static_cast<ccsds123::TableStructure>(s[fmt::kTableStructure] % 5U);
    t.user_defined_data = to<std::uint8_t>(s[fmt::kTableUserData] % 20U);
    t.bit_depth = to<std::uint8_t>(near(1, s[fmt::kTableDepth]));
    t.significand_bit_depth = to<std::uint8_t>(near(1, s[fmt::kTableSignificand]));
    t.exponent_bit_depth = to<std::uint8_t>(near(2, s[fmt::kTableExponent]));
    t.exponent_bias = s[fmt::kTableBias];
    std::uint64_t count = element_count_of(e.image, static_cast<unsigned>(t.structure));
    count = std::min(count, kMaxElements);
    if (s[fmt::kElementCount] % 4U == 1U && count > 0U) {
        --count;
    } else if (s[fmt::kElementCount] % 4U == 2U) {
        ++count;
    }
    e.elements.assign(count, 0U);
    if (count > 0U) {
        const unsigned width =
            std::min<unsigned>(t.type == ccsds123::TableType::Float
                                   ? 1U + t.exponent_bit_depth + t.significand_bit_depth
                                   : t.bit_depth,
                               32U);
        e.elements[s[fmt::kSpecialElement] % count] = static_cast<std::uint32_t>(
            value_near(0, two_to(width) - 1, in.wide[fmt::kElementValue]));
    }
    t.elements = {e.elements.data(), e.elements.size()};
}

void build_header(const fmt::Input &in, Everything &e) {
    const unsigned flags =
        in.setting[fmt::kHeaderFlagsLow] | (unsigned{in.setting[fmt::kHeaderFlagsHigh]} << 8U);
    ccsds123::HeaderParams &h = e.header;
    const auto flag = [flags](unsigned bit) { return ((flags >> bit) & 1U) != 0U; };
    h.weight_exponent_offset_flag = flag(0);
    h.weight_exponent_offset_table_flag = flag(1);
    h.weight_init_table_flag = flag(2);
    h.sample_representative_flag = flag(3);
    h.band_varying_damping_flag = flag(4);
    h.damping_table_flag = flag(5);
    h.band_varying_offset_flag = flag(6);
    h.offset_table_flag = flag(7);
    h.accumulator_init_table_flag = flag(8);
    const std::uint8_t code = in.setting[fmt::kTableCount];
    const std::size_t count = code == 255U ? 16U : code % 3U;
    ccsds123::SupplementaryTable table;
    build_table(in, e, table);
    e.tables.assign(count, table);
    h.supplementary_tables = {e.tables.data(), e.tables.size()};
}

// ---------------------------------------------------------------------------------------------
// The constraints of the standard, written out.

bool in_range(Int value, Int low, Int high) { return value >= low && value <= high; }

bool unsigned_fits(Int value, Int bits) { return in_range(value, 0, two_to(bits) - 1); }

bool signed_fits(Int value, Int bits) {
    return in_range(value, -two_to(bits - 1), two_to(bits - 1) - 1);
}

bool image_is_valid(const ccsds123::ImageParams &image) {
    return in_range(image.nx, 1, 65536) && in_range(image.ny, 1, 65536) &&
           in_range(image.nz, 1, 65536) && in_range(image.dynamic_range, 2, 32);
}

bool limits_are_valid(const Everything &e, const ccsds123::ErrorLimitParams &limits) {
    const Int deepest = std::min<Int>(e.image.dynamic_range - 1, 16);
    const auto assignment = static_cast<int>(limits.assignment);
    if (!in_range(limits.bit_depth, 1, deepest) || !in_range(assignment, 0, 1)) {
        return false;
    }
    return assignment == 1 || e.predictor.fidelity.periodic_update ||
           unsigned_fits(limits.constant, limits.bit_depth);
}

bool fidelity_is_valid(const Everything &e) {
    const ccsds123::FidelityParams &f = e.predictor.fidelity;
    const auto method = static_cast<int>(f.method);
    if (!in_range(method, 0, 3)) {
        return false;
    }
    if (f.periodic_update && (method == 0 || !in_range(f.update_period_exponent, 0, 9))) {
        return false;
    }
    const bool absolute = method == 1 || method == 3;
    const bool relative = method == 2 || method == 3;
    return (!absolute || limits_are_valid(e, f.absolute)) &&
           (!relative || limits_are_valid(e, f.relative));
}

bool band_is_valid(const Everything &e, std::uint32_t z) {
    const ccsds123::PredictorParams &p = e.predictor;
    const ccsds123::BandParams &b = e.bands[z];
    const ccsds123::FidelityParams &f = p.fidelity;
    const auto method = static_cast<int>(f.method);
    const bool full = static_cast<int>(p.mode) == 0;
    const bool custom = static_cast<int>(p.weight_init_method) == 1;
    bool ok = unsigned_fits(b.damping, p.representative_resolution) &&
              unsigned_fits(b.offset, p.representative_resolution) &&
              (method != 0 || b.offset == 0);
    ok = ok && (!full || in_range(b.intra_band_offset, -6, 5));
    for (unsigned i = 0; i < 15U; ++i) {
        const bool used = i < std::min<std::uint32_t>(z, p.prediction_bands);
        ok = ok && (!used || in_range(b.inter_band_offset[i], -6, 5));
        ok = ok &&
             (!used || !custom || signed_fits(b.central_weight_init[i], p.weight_init_resolution));
    }
    for (unsigned i = 0; i < 3U; ++i) {
        ok = ok && (!full || !custom ||
                    signed_fits(b.directional_weight_init[i], p.weight_init_resolution));
    }
    if (!f.periodic_update) {
        if ((method == 1 || method == 3) && static_cast<int>(f.absolute.assignment) == 1) {
            ok = ok && unsigned_fits(b.absolute_error_limit, f.absolute.bit_depth);
        }
        if ((method == 2 || method == 3) && static_cast<int>(f.relative.assignment) == 1) {
            ok = ok && unsigned_fits(b.relative_error_limit, f.relative.bit_depth);
        }
    }
    return ok;
}

bool predictor_is_valid(const Everything &e) {
    const ccsds123::PredictorParams &p = e.predictor;
    const auto mode = static_cast<int>(p.mode);
    const auto sum = static_cast<int>(p.local_sum_type);
    if (!in_range(p.prediction_bands, 0, 15) || !in_range(mode, 0, 1) || !in_range(sum, 0, 3) ||
        (e.image.nx == 1U && (mode != 1 || sum < 2))) {
        return false;
    }
    const Int omega = p.weight_resolution;
    if (!in_range(omega, 4, 19) ||
        !in_range(p.register_size, std::max<Int>(32, e.image.dynamic_range + omega + 2), 64) ||
        !in_range(p.update_interval_log2, 4, 11)) {
        return false;
    }
    if (p.update_exponent_initial < -6 || p.update_exponent_final < p.update_exponent_initial ||
        p.update_exponent_final > 9) {
        return false;
    }
    const auto init = static_cast<int>(p.weight_init_method);
    if (!in_range(init, 0, 1) || (init == 1 && !in_range(p.weight_init_resolution, 3, omega + 3)) ||
        !in_range(p.representative_resolution, 0, 4) || !fidelity_is_valid(e) ||
        p.bands.size() < e.image.nz) {
        return false;
    }
    bool ok = true;
    for (std::uint32_t z = 0; z < e.image.nz; ++z) {
        ok = ok && band_is_valid(e, z);
    }
    return ok;
}

bool adaptive_is_valid(Int umax, Int gamma0, Int gamma_star) {
    return in_range(umax, 8, 32) && in_range(gamma0, 1, 8) &&
           in_range(gamma_star, std::max<Int>(4, gamma0 + 1), 11);
}

bool coder_is_valid(const Everything &e) {
    const ccsds123::EncodingParams &c = e.encoding;
    const Int d = e.image.dynamic_range;
    switch (static_cast<int>(c.coder)) {
    case 0: {
        const ccsds123::SampleAdaptiveParams &a = c.sample_adaptive;
        if (!adaptive_is_valid(a.unary_length_limit, a.initial_count_exponent,
                               a.rescaling_counter_size)) {
            return false;
        }
        const Int largest = std::min<Int>(d - 2, 14);
        if (a.use_accumulator_constant) {
            return in_range(a.accumulator_constant, 0, largest);
        }
        bool ok = a.accumulator_table.size() >= e.image.nz;
        for (std::uint32_t z = 0; ok && z < e.image.nz; ++z) {
            ok = in_range(a.accumulator_table[z], 0, largest);
        }
        return ok;
    }
    case 1:
        return adaptive_is_valid(c.hybrid.unary_length_limit, c.hybrid.initial_count_exponent,
                                 c.hybrid.rescaling_counter_size);
    case 2: {
        const Int j = c.block_adaptive.block_size;
        return (j == 8 || j == 16 || j == 32 || j == 64) &&
               in_range(c.block_adaptive.reference_sample_interval, 1, 4096) &&
               (!c.block_adaptive.restricted_code_options || d <= 4);
    }
    default:
        return false;
    }
}

bool encoding_is_valid(const Everything &e) {
    const ccsds123::EncodingParams &c = e.encoding;
    const auto order = static_cast<int>(c.order);
    if (!in_range(c.output_word_size, 1, 8) || !in_range(order, 0, 1)) {
        return false;
    }
    if (order == 0 && !in_range(c.interleaving_depth, 1, e.image.nz)) {
        return false;
    }
    if (order == 1 && e.predictor.fidelity.periodic_update) {
        return false;
    }
    return coder_is_valid(e);
}

bool table_is_valid(const Everything &e, const ccsds123::SupplementaryTable &t) {
    const auto type = static_cast<int>(t.type);
    const auto structure = static_cast<int>(t.structure);
    if (!in_range(type, 0, 2) || !in_range(t.purpose, 0, 15) || in_range(t.purpose, 5, 9) ||
        !in_range(t.user_defined_data, 0, 15) || !in_range(structure, 0, 3)) {
        return false;
    }
    if (type != 2 && !in_range(t.bit_depth, 1, 32)) {
        return false;
    }
    if (type == 2 &&
        (!in_range(t.significand_bit_depth, 1, 23) || !in_range(t.exponent_bit_depth, 2, 8) ||
         !unsigned_fits(t.exponent_bias, t.exponent_bit_depth))) {
        return false;
    }
    if (t.elements.size() != element_count_of(e.image, static_cast<unsigned>(structure))) {
        return false;
    }
    const Int width = type == 2 ? 1 + t.exponent_bit_depth + t.significand_bit_depth : t.bit_depth;
    bool ok = true;
    for (std::size_t i = 0; i < t.elements.size(); ++i) {
        ok = ok && unsigned_fits(t.elements[i], width);
    }
    return ok;
}

bool header_flags_are_valid(const Everything &e) {
    const ccsds123::HeaderParams &h = e.header;
    const bool custom = static_cast<int>(e.predictor.weight_init_method) == 1;
    const bool sample_adaptive_without_constant =
        static_cast<int>(e.encoding.coder) == 0 &&
        !e.encoding.sample_adaptive.use_accumulator_constant;
    return (!h.weight_exponent_offset_table_flag || h.weight_exponent_offset_flag) &&
           (!h.weight_init_table_flag || custom) &&
           (!h.accumulator_init_table_flag || sample_adaptive_without_constant) &&
           (!h.sample_representative_flag || e.predictor.representative_resolution > 0) &&
           (h.sample_representative_flag || !h.band_varying_damping_flag) &&
           (h.sample_representative_flag || !h.band_varying_offset_flag) &&
           (!h.damping_table_flag || h.band_varying_damping_flag) &&
           (!h.offset_table_flag || h.band_varying_offset_flag);
}

bool header_is_valid(const Everything &e) {
    const ccsds123::HeaderParams &h = e.header;
    bool ok = h.supplementary_tables.size() <= 15U;
    for (std::size_t i = 0; ok && i < h.supplementary_tables.size(); ++i) {
        ok = table_is_valid(e, h.supplementary_tables[i]);
    }
    ok = ok && header_flags_are_valid(e);
    for (std::uint32_t z = 0; ok && z < e.image.nz; ++z) {
        const ccsds123::BandParams &b = e.bands[z];
        ok = (h.sample_representative_flag || (b.damping == 0 && b.offset == 0)) &&
             (h.band_varying_damping_flag || b.damping == e.bands[0].damping) &&
             (h.band_varying_offset_flag || b.offset == e.bands[0].offset);
        if (!h.weight_exponent_offset_flag) {
            ok = ok && (static_cast<int>(e.predictor.mode) != 0 || b.intra_band_offset == 0);
            for (unsigned i = 0; i < 15U; ++i) {
                ok = ok && (i >= std::min<std::uint32_t>(z, e.predictor.prediction_bands) ||
                            b.inter_band_offset[i] == 0);
            }
        }
    }
    return ok;
}

// ---------------------------------------------------------------------------------------------

/// The small functions that derive quantities from parameters, with any codes.
void check_derived(const fmt::Input &in, const Everything &e) {
    const auto &s = in.setting;
    const auto type = static_cast<ccsds123::LocalSumType>(s[fmt::kSumType] % 4U);
    const unsigned code = s[fmt::kSumType] % 4U;
    require(ccsds123::is_narrow(type) == (code == 1U || code == 3U));
    require(ccsds123::is_column_oriented(type) == (code >= 2U));
    const unsigned bands = s[fmt::kBands] % 16U;
    const std::uint32_t z = s[fmt::kSpecialBand];
    const unsigned previous = ccsds123::previous_bands(bands, z);
    require(previous == std::min<std::uint32_t>(bands, z)); // equation (18)
    require(ccsds123::local_difference_count(ccsds123::PredictionMode::Reduced, previous) ==
            previous); // equation (19)
    require(ccsds123::local_difference_count(ccsds123::PredictionMode::Full, previous) ==
            previous + 3U);
    // 4 to 255: deliberately not one of the four codes
    // NOLINTBEGIN(clang-analyzer-optin.core.EnumCastOutOfRange)
    const auto no_structure =
        static_cast<ccsds123::TableStructure>(4U + s[fmt::kElementCount] % 252U);
    // NOLINTEND(clang-analyzer-optin.core.EnumCastOutOfRange)
    require(ccsds123::supplementary_element_count(e.image, no_structure) == 0U);
    ccsds123::PredictorParams too_many = e.predictor;
    too_many.prediction_bands = static_cast<std::uint8_t>(16U + bands);
    for (const bool supported : {ccsds123::config_supports<ccsds123::AllFeatures>(too_many),
                                 ccsds123::config_supports<testing123::LosslessOnly>(too_many),
                                 ccsds123::config_supports<testing123::ReducedOnly>(too_many)}) {
        require(!supported);
    }
}

/// init() with empty memories: the status for the parameters, or InsufficientMemory.
template <typename Config> Status init_status(const Everything &e, ccsds123::SampleOrder order) {
    ccsds123::Predictor<Config> predictor;
    return predictor.init(e.image, e.predictor, order, ccsds123::PredictorMemory{});
}

void check_init(const Everything &e, bool predictor_valid) {
    const auto order = e.encoding.order;
    const bool order_ok =
        order == ccsds123::SampleOrder::BandInterleaved ||
        (order == ccsds123::SampleOrder::BandSequential && !e.predictor.fidelity.periodic_update);
    if (!predictor_valid || !order_ok) {
        for (const Status status : {init_status<ccsds123::AllFeatures>(e, order),
                                    init_status<testing123::Smallest>(e, order),
                                    init_status<testing123::LosslessOnly>(e, order),
                                    init_status<testing123::ReducedOnly>(e, order),
                                    init_status<testing123::FewBands>(e, order)}) {
            require(status == Status::InvalidPredictorParameter);
        }
        return;
    }
    require(init_status<ccsds123::AllFeatures>(e, order) == Status::InsufficientMemory);
    const bool lossless = e.predictor.fidelity.method == ccsds123::FidelityMethod::Lossless;
    const bool reduced = e.predictor.mode == ccsds123::PredictionMode::Reduced;
    const auto expect = [](bool supported) {
        return supported ? Status::InsufficientMemory : Status::UnsupportedByConfiguration;
    };
    require(init_status<testing123::Smallest>(e, order) ==
            expect(e.predictor.prediction_bands == 0 && reduced && lossless));
    require(init_status<testing123::LosslessOnly>(e, order) == expect(lossless));
    require(init_status<testing123::ReducedOnly>(e, order) == expect(reduced));
    require(init_status<testing123::FewBands>(e, order) ==
            expect(e.predictor.prediction_bands <= 3));
}

void check_encoding_and_header(const Everything &e) {
    const bool encoding_valid = encoding_is_valid(e);
    require(ccsds123::validate_encoding_params(e.image, e.predictor, e.encoding) ==
            (encoding_valid ? Status::Ok : Status::InvalidEncodingParameter));
    if (!encoding_valid) {
        return;
    }
    if (e.encoding.coder == ccsds123::EntropyCoderType::Hybrid) {
        const unsigned bits =
            unsigned{e.image.dynamic_range} + e.encoding.hybrid.initial_count_exponent;
        bool ok = e.encoding.hybrid.initial_accumulators.size() >= e.image.nz;
        for (std::uint32_t z = 0; ok && z < e.image.nz; ++z) {
            ok = e.encoding.hybrid.initial_accumulators[z] < (std::uint64_t{1} << bits);
        }
        require(ccsds123::validate_hybrid_initial_accumulators(e.image, e.encoding.hybrid) ==
                (ok ? Status::Ok : Status::InvalidEncodingParameter));
    }
    require(ccsds123::validate_header_params(e.image, e.predictor, e.encoding, e.header) ==
            (header_is_valid(e) ? Status::Ok : Status::InvalidHeaderParameter));
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const fmt::Input in = fmt::parse({data, size});
    Everything e;
    build_image(in, e);
    build_predictor(in, e);
    build_fidelity(in, e);
    const bool image_valid = image_is_valid(e.image);
    require(ccsds123::validate_image_params(e.image) ==
            (image_valid ? Status::Ok : Status::InvalidImageParameter));
    check_derived(in, e);
    if (!image_valid) {
        for (const Status status : {init_status<ccsds123::AllFeatures>(e, e.encoding.order),
                                    init_status<testing123::Smallest>(e, e.encoding.order),
                                    init_status<testing123::LosslessOnly>(e, e.encoding.order),
                                    init_status<testing123::ReducedOnly>(e, e.encoding.order),
                                    init_status<testing123::FewBands>(e, e.encoding.order)}) {
            require(status == Status::InvalidImageParameter);
        }
        return 0;
    }
    if (e.image.nz > kMaxBandsChecked) {
        return 0;
    }
    build_bands(in, e);
    build_encoding(in, e);
    build_header(in, e);
    const bool predictor_valid = predictor_is_valid(e);
    require(ccsds123::validate_predictor_params(e.image, e.predictor) ==
            (predictor_valid ? Status::Ok : Status::InvalidPredictorParameter));
    check_init(e, predictor_valid);
    if (predictor_valid) {
        check_encoding_and_header(e);
    }
    return 0;
}
