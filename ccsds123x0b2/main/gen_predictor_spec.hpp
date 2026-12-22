// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// For the case generator of the predictor: a case stated by the values it is meant to have,
// turned into the header of format_predictor.hpp, and checked against the case that the
// harnesses build from those bytes. Tool code: the STL is used freely.
#ifndef CCSDS123X0B2_MAIN_GEN_PREDICTOR_SPEC_HPP
#define CCSDS123X0B2_MAIN_GEN_PREDICTOR_SPEC_HPP

#include "../fuzz/format_predictor.hpp"
#include "../fuzz/predictor_case.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace gen123 {

using ccsds123::FidelityMethod;
using ccsds123::LocalSumType;
using ccsds123::SampleOrder;

/// A predictor case, in terms of the parameter values it is meant to have.
struct Spec {
    std::uint32_t nx = 6;
    std::uint32_t ny = 8;
    std::uint32_t nz = 5;
    unsigned dynamic_range = 12;
    bool is_signed = false;
    SampleOrder order = SampleOrder::BandInterleaved;
    std::uint32_t depth = 1; ///< M
    bool full = true;
    LocalSumType sum = LocalSumType::WideNeighbor;
    bool custom = false;
    unsigned bands = 3; ///< P
    unsigned omega = 13;
    unsigned register_size = 0; ///< 0: the smallest valid value
    unsigned interval_log2 = 4;
    int vmin = -1;
    int vmax = 3;
    unsigned q = 3;
    unsigned theta = 0;
    FidelityMethod method = FidelityMethod::Lossless;
    bool absolute_dependent = false;
    bool relative_dependent = false;
    unsigned da = 4;
    unsigned dr = 4;
    unsigned absolute = 0;
    unsigned relative = 0;
    bool periodic = false;
    unsigned period = 0;       ///< u
    unsigned band_pattern = 0; ///< 0 uniform, 1 random, 2 extremes
    unsigned damping = 0;
    unsigned offset = 0;
    int weight_offset = 0;
    int weight_init = 0; ///< every component of Lambda, in uniform bands
    unsigned data_pattern = 1;
    unsigned limit_pattern = 0;
    std::uint32_t seed = 1;
    std::vector<std::uint8_t> data;
};

[[nodiscard]] inline unsigned smallest_register(const Spec &s) {
    return std::max(32U, s.dynamic_range + s.omega + 2U);
}

[[nodiscard]] inline std::uint8_t flags_of(const Spec &s) {
    namespace fmt = inputfmt::predictor;
    unsigned flags = static_cast<unsigned>(s.sum) << fmt::kSumShift;
    flags |= s.is_signed ? fmt::kSigned : 0U;
    flags |= s.order == SampleOrder::BandSequential ? fmt::kSequential : 0U;
    flags |= s.full ? fmt::kFullMode : 0U;
    flags |= s.custom ? fmt::kCustomInit : 0U;
    flags |= s.periodic ? fmt::kPeriodic : 0U;
    return static_cast<std::uint8_t>(flags);
}

template <typename T> [[nodiscard]] T narrow(std::int64_t value) {
    const auto result = static_cast<T>(value);
    inputfmt::require(static_cast<std::int64_t>(result) == value);
    return result;
}

/// @return the header that stands for the values of the spec.
[[nodiscard]] inline inputfmt::predictor::Header header_of(const Spec &s) {
    inputfmt::predictor::Header h;
    h.nx = narrow<std::uint8_t>(s.nx - 1);
    h.ny =
        s.ny <= 24U ? narrow<std::uint8_t>(s.ny - 1) : narrow<std::uint8_t>(200 + (s.ny - 25) / 10);
    h.nz = narrow<std::uint8_t>(s.nz - 1);
    h.dynamic_range = narrow<std::uint8_t>(s.dynamic_range - 2);
    h.flags = flags_of(s);
    h.bands = narrow<std::uint8_t>(s.bands);
    h.omega = narrow<std::uint8_t>(s.omega - 4);
    h.register_size =
        narrow<std::uint8_t>(s.register_size == 0U ? 0U : s.register_size - smallest_register(s));
    h.interval = narrow<std::uint8_t>(s.interval_log2 - 4);
    h.vmin = narrow<std::uint8_t>(s.vmin + 6);
    h.vmax = narrow<std::uint8_t>(s.vmax - s.vmin);
    h.q = narrow<std::uint8_t>(s.q - 3);
    h.theta = narrow<std::uint8_t>(s.theta);
    h.fidelity =
        narrow<std::uint8_t>(static_cast<unsigned>(s.method) | (s.absolute_dependent ? 4U : 0U) |
                             (s.relative_dependent ? 8U : 0U));
    h.da = narrow<std::uint8_t>(s.da - 1);
    h.dr = narrow<std::uint8_t>(s.dr - 1);
    h.absolute = narrow<std::uint16_t>(s.absolute);
    h.relative = narrow<std::uint16_t>(s.relative);
    h.period = narrow<std::uint8_t>(s.period);
    h.depth = narrow<std::uint8_t>(s.depth - 1);
    h.band_pattern = narrow<std::uint8_t>(s.band_pattern);
    h.damping = narrow<std::uint8_t>(s.damping);
    h.offset = narrow<std::uint8_t>(s.offset);
    h.weight_offset = narrow<std::uint8_t>(s.weight_offset + 6);
    h.weight_init = narrow<std::uint32_t>(s.weight_init + (std::int64_t{1} << (s.q - 1)));
    h.data_pattern = narrow<std::uint8_t>(s.data_pattern);
    h.limit_pattern = narrow<std::uint8_t>(s.limit_pattern);
    h.seed = s.seed;
    return h;
}

/// Aborts unless the case that the harnesses build has the values of the spec: this catches a
/// spec with values that the format cannot express, and any disagreement between the format and
/// this generator.
inline void check_parameters(const Spec &s, const testing123::PredictorCase &c) {
    using inputfmt::require;
    require(c.image.nx == s.nx && c.image.ny == s.ny && c.image.nz == s.nz);
    require(c.image.dynamic_range == s.dynamic_range && c.image.signed_samples == s.is_signed);
    require(c.encoding.order == s.order);
    require(s.order == SampleOrder::BandSequential || c.encoding.interleaving_depth == s.depth);
    require((c.params.mode == ccsds123::PredictionMode::Full) == s.full);
    require(c.params.local_sum_type == s.sum && c.params.prediction_bands == s.bands);
    require(c.params.weight_resolution == s.omega);
    require(c.params.register_size ==
            (s.register_size == 0U ? smallest_register(s) : s.register_size));
    require(c.params.update_interval_log2 == s.interval_log2);
    require(c.params.update_exponent_initial == s.vmin && c.params.update_exponent_final == s.vmax);
    require((c.params.weight_init_method == ccsds123::WeightInitMethod::Custom) == s.custom);
    require(c.params.weight_init_resolution == s.q);
    require(c.params.representative_resolution == s.theta);
    const ccsds123::FidelityParams &f = c.params.fidelity;
    require(f.method == s.method && f.periodic_update == s.periodic);
    require(!s.periodic || f.update_period_exponent == s.period);
    require(f.absolute.bit_depth == s.da && f.relative.bit_depth == s.dr);
    require(f.absolute.constant == s.absolute && f.relative.constant == s.relative);
    if (s.band_pattern == 0U) {
        const ccsds123::BandParams &band = c.bands[0];
        require(band.damping == s.damping && band.offset == s.offset);
        require(band.intra_band_offset == s.weight_offset);
        require(band.central_weight_init[0] == s.weight_init);
        require(band.directional_weight_init[0] == s.weight_init);
        require(band.absolute_error_limit == s.absolute && band.relative_error_limit == s.relative);
    }
}

/// @return the input file of a spec.
[[nodiscard]] inline std::vector<std::uint8_t> bytes_of(const Spec &s) {
    const inputfmt::predictor::Input in{.header = header_of(s), .data = s.data};
    std::vector<std::uint8_t> bytes = inputfmt::predictor::serialize(in);
    inputfmt::require(inputfmt::predictor::parse(bytes) == in);
    const testing123::PredictorCase built(inputfmt::predictor::parse(bytes));
    check_parameters(s, built);
    return bytes;
}

} // namespace gen123

#endif // CCSDS123X0B2_MAIN_GEN_PREDICTOR_SPEC_HPP
