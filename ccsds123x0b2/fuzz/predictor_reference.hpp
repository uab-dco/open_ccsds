// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// A deliberately simple model of the predictor of CCSDS 123.0-B-2, section 4, written straight
// from the text: every quantity of every sample is kept, vectors are in the order in which the
// standard writes them, every equation is spelled out as printed (case by case, with exact
// integer arithmetic in 128 bits, and without the shortcuts that the core takes), and it uses
// none of the arithmetic of the core. It shares only the parameter types. Test code, not library
// code: slow and wasteful on purpose.
//
// The model does not care about the processing order: step() may be called for the samples in
// any order in which every sample comes after the samples that it depends on, and it checks that
// this is so.
#ifndef CCSDS123X0B2_FUZZ_PREDICTOR_REFERENCE_HPP
#define CCSDS123X0B2_FUZZ_PREDICTOR_REFERENCE_HPP

#include "predictor_case.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace reference123 {

__extension__ typedef __int128 wide;

[[nodiscard]] inline wide two_to(int exponent) {
    testing123::require(exponent >= 0 && exponent < 120);
    wide value = 1;
    for (int i = 0; i < exponent; ++i) {
        value *= 2;
    }
    return value;
}

/// floor(a / b) for b > 0.
[[nodiscard]] inline wide floor_of(wide a, wide b) {
    testing123::require(b > 0);
    wide quotient = a / b;
    if (a % b != 0 && a < 0) {
        --quotient;
    }
    return quotient;
}

/// ceil(a / b) for b > 0.
[[nodiscard]] inline wide ceil_of(wide a, wide b) { return -floor_of(-a, b); }

/// Equation (3).
[[nodiscard]] inline wide modulo(wide m, wide n) { return m - n * floor_of(m, n); }

/// Equation (4).
[[nodiscard]] inline wide mod_star(wide x, int r) {
    return modulo(x + two_to(r - 1), two_to(r)) - two_to(r - 1);
}

/// Equation (5).
[[nodiscard]] inline wide clip(wide x, wide low, wide high) {
    if (x < low) {
        return low;
    }
    return x > high ? high : x;
}

[[nodiscard]] inline wide sgn(wide x) { return x > 0 ? 1 : (x < 0 ? -1 : 0); }
[[nodiscard]] inline wide sgn_plus(wide x) { return x >= 0 ? 1 : -1; }
[[nodiscard]] inline wide magnitude(wide x) { return x < 0 ? -x : x; }
[[nodiscard]] inline wide smallest(wide a, wide b) { return a < b ? a : b; }

/// Every quantity of one sample.
struct Values {
    wide sigma = 0;
    wide d_hat = 0;
    wide s_breve = 0;
    wide s_tilde = 0;
    wide s_hat = 0;
    wide m = 0;
    wide q = 0;
    wide s_prime = 0;
    wide s_double_prime = 0;
    wide delta = 0;
};

class Model {
  public:
    explicit Model(const testing123::PredictorCase &test) : test_(test) {
        const auto &image = test.image;
        d_ = image.dynamic_range;
        if (image.signed_samples) { // equation (10)
            s_min_ = -two_to(d_ - 1);
            s_max_ = two_to(d_ - 1) - 1;
            s_mid_ = 0;
        } else { // equation (9)
            s_min_ = 0;
            s_max_ = two_to(d_) - 1;
            s_mid_ = two_to(d_ - 1);
        }
        nx_ = image.nx;
        omega_ = test.params.weight_resolution;
        representative_.assign(test.sample_count(), std::nullopt);
        central_.assign(test.sample_count(), std::nullopt);
        weights_.resize(image.nz);
    }

    /// Compression of sample (z, y, x).
    Values compress(const ccsds123::Position &at, wide sample) {
        Values v = predict(at);
        const wide delta_residual = sample - v.s_hat; // equation (40)
        const bool first = at.y == 0 && at.x == 0;
        if (first) { // equation (41)
            v.q = delta_residual;
        } else {
            v.q = sgn(delta_residual) * floor_of(magnitude(delta_residual) + v.m, 2 * v.m + 1);
        }
        v.delta = map(at, v, v.q);
        finish(at, v);
        return v;
    }

    /// Decompression: looks for the quantizer index that has the given mapped index among the
    /// indices that a compressor can produce. Nothing when there is none.
    std::optional<Values> decompress(const ccsds123::Position &at, wide mapped) {
        Values v = predict(at);
        const wide lowest = -floor_of(v.s_hat - s_min_ + v.m, 2 * v.m + 1);
        const wide highest = floor_of(s_max_ - v.s_hat + v.m, 2 * v.m + 1);
        const wide theta = theta_of(at, v);
        const std::array<wide, 6> candidates = {mapped - theta,   theta - mapped,
                                                mapped / 2,       -(mapped / 2),
                                                (mapped + 1) / 2, -((mapped + 1) / 2)};
        std::optional<wide> found;
        for (const wide q : candidates) {
            if (q >= lowest && q <= highest && map(at, v, q) == mapped) {
                testing123::require(!found.has_value() || *found == q); // the mapping is injective
                found = q;
            }
        }
        if (!found.has_value()) {
            return std::nullopt;
        }
        v.q = *found;
        v.delta = mapped;
        finish(at, v);
        return v;
    }

    /// The weight vector of a band, in the order of equations (31) and (32).
    [[nodiscard]] const std::vector<wide> &weights(std::uint32_t z) const { return weights_[z]; }

  private:
    const testing123::PredictorCase &test_;
    int d_ = 0;
    int omega_ = 0;
    wide s_min_ = 0;
    wide s_max_ = 0;
    wide s_mid_ = 0;
    std::uint32_t nx_ = 1;
    std::vector<std::optional<wide>> representative_;
    std::vector<std::optional<wide>> central_;
    std::vector<std::vector<wide>> weights_;
    std::vector<wide> u_; ///< Uz(t) of the sample in progress

    [[nodiscard]] std::size_t index(wide z, wide y, wide x) const {
        testing123::require(z >= 0 && y >= 0 && x >= 0 && x < nx_);
        return test_.index_of({.z = static_cast<std::uint32_t>(z),
                               .y = static_cast<std::uint32_t>(y),
                               .x = static_cast<std::uint32_t>(x)});
    }

    [[nodiscard]] wide rep(wide z, wide y, wide x) const {
        const std::optional<wide> &value = representative_[index(z, y, x)];
        testing123::require(value.has_value()); // processed before: the order is causal
        return *value;
    }

    [[nodiscard]] wide central(wide z, wide y, wide x) const {
        const std::optional<wide> &value = central_[index(z, y, x)];
        testing123::require(value.has_value());
        return *value;
    }

    [[nodiscard]] int prediction_bands_of(std::uint32_t z) const { // equation (18)
        const int p = test_.params.prediction_bands;
        return static_cast<int>(z) < p ? static_cast<int>(z) : p;
    }

    [[nodiscard]] bool full_mode() const {
        return test_.params.mode == ccsds123::PredictionMode::Full;
    }

    // Equation (20).
    [[nodiscard]] wide wide_neighbor_sum(wide z, wide y, wide x) const {
        if (y > 0 && 0 < x && x < wide{nx_} - 1) {
            return rep(z, y, x - 1) + rep(z, y - 1, x - 1) + rep(z, y - 1, x) +
                   rep(z, y - 1, x + 1);
        }
        if (y == 0 && x > 0) {
            return 4 * rep(z, y, x - 1);
        }
        if (y > 0 && x == 0) {
            return 2 * (rep(z, y - 1, x) + rep(z, y - 1, x + 1));
        }
        testing123::require(y > 0 && x == wide{nx_} - 1);
        return rep(z, y, x - 1) + rep(z, y - 1, x - 1) + 2 * rep(z, y - 1, x);
    }

    // Equation (21).
    [[nodiscard]] wide narrow_neighbor_sum(wide z, wide y, wide x) const {
        if (y > 0 && 0 < x && x < wide{nx_} - 1) {
            return rep(z, y - 1, x - 1) + 2 * rep(z, y - 1, x) + rep(z, y - 1, x + 1);
        }
        if (y == 0 && x > 0 && z > 0) {
            return 4 * rep(z - 1, y, x - 1);
        }
        if (y > 0 && x == 0) {
            return 2 * (rep(z, y - 1, x) + rep(z, y - 1, x + 1));
        }
        if (y > 0 && x == wide{nx_} - 1) {
            return 2 * (rep(z, y - 1, x - 1) + rep(z, y - 1, x));
        }
        testing123::require(y == 0 && x > 0 && z == 0);
        return 4 * s_mid_;
    }

    // Equation (22).
    [[nodiscard]] wide wide_column_sum(wide z, wide y, wide x) const {
        if (y > 0) {
            return 4 * rep(z, y - 1, x);
        }
        testing123::require(y == 0 && x > 0);
        return 4 * rep(z, y, x - 1);
    }

    // Equation (23).
    [[nodiscard]] wide narrow_column_sum(wide z, wide y, wide x) const {
        if (y > 0) {
            return 4 * rep(z, y - 1, x);
        }
        if (y == 0 && x > 0 && z > 0) {
            return 4 * rep(z - 1, y, x - 1);
        }
        testing123::require(y == 0 && x > 0 && z == 0);
        return 4 * s_mid_;
    }

    [[nodiscard]] wide sum_of(wide z, wide y, wide x) const {
        switch (test_.params.local_sum_type) {
        case ccsds123::LocalSumType::WideNeighbor:
            return wide_neighbor_sum(z, y, x);
        case ccsds123::LocalSumType::NarrowNeighbor:
            return narrow_neighbor_sum(z, y, x);
        case ccsds123::LocalSumType::WideColumn:
            return wide_column_sum(z, y, x);
        case ccsds123::LocalSumType::NarrowColumn:
            break;
        }
        return narrow_column_sum(z, y, x);
    }

    // Equations (25) to (29).
    void build_u(wide z, wide y, wide x, wide sigma) {
        u_.clear();
        if (full_mode()) {
            const wide north = y > 0 ? 4 * rep(z, y - 1, x) - sigma : 0; // (25)
            wide west = 0;                                               // (26)
            wide north_west = 0;                                         // (27)
            if (x > 0 && y > 0) {
                west = 4 * rep(z, y, x - 1) - sigma;
                north_west = 4 * rep(z, y - 1, x - 1) - sigma;
            } else if (x == 0 && y > 0) {
                west = 4 * rep(z, y - 1, x) - sigma;
                north_west = 4 * rep(z, y - 1, x) - sigma;
            }
            u_ = {north, west, north_west};
        }
        for (int i = 1; i <= prediction_bands_of(static_cast<std::uint32_t>(z)); ++i) {
            u_.push_back(central(z - i, y, x));
        }
    }

    [[nodiscard]] wide error_limit(ccsds123::SlotKind kind, const ccsds123::Position &at) const {
        const bool absolute = kind == ccsds123::SlotKind::AbsoluteErrorLimit;
        const ccsds123::FidelityParams &fidelity = test_.params.fidelity;
        const ccsds123::ErrorLimitParams &settings =
            absolute ? fidelity.absolute : fidelity.relative;
        const bool dependent = settings.assignment == ccsds123::ErrorLimitAssignment::BandDependent;
        if (fidelity.periodic_update) {
            const std::uint32_t period = at.y / (1U << fidelity.update_period_exponent);
            return test_.periodic_limit(kind, period, dependent ? at.z : 0U);
        }
        if (!dependent) {
            return settings.constant;
        }
        return absolute ? test_.bands[at.z].absolute_error_limit
                        : test_.bands[at.z].relative_error_limit;
    }

    // Equations (42) to (45).
    [[nodiscard]] wide maximum_error(const ccsds123::Position &at, wide s_hat) const {
        using ccsds123::FidelityMethod;
        using ccsds123::SlotKind;
        const FidelityMethod method = test_.params.fidelity.method;
        if (method == FidelityMethod::Lossless) {
            return 0;
        }
        if (method == FidelityMethod::AbsoluteOnly) {
            return error_limit(SlotKind::AbsoluteErrorLimit, at);
        }
        const wide relative =
            floor_of(error_limit(SlotKind::RelativeErrorLimit, at) * magnitude(s_hat), two_to(d_));
        if (method == FidelityMethod::RelativeOnly) {
            return relative;
        }
        return smallest(error_limit(SlotKind::AbsoluteErrorLimit, at), relative);
    }

    // Sections 4.4 to 4.7 and 4.8.2. At t = 0 the maximum error is taken as 0.
    Values predict(const ccsds123::Position &at) {
        Values v;
        const wide z = at.z;
        const wide y = at.y;
        const wide x = at.x;
        const wide t = y * nx_ + x; // equation (13)
        if (t == 0) {               // equation (38), t = 0
            v.s_tilde =
                (test_.params.prediction_bands > 0 && at.z > 0) ? 2 * rep(z - 1, 0, 0) : 2 * s_mid_;
            v.s_hat = floor_of(v.s_tilde, 2);
            return v;
        }
        v.sigma = sum_of(z, y, x);
        build_u(z, y, x, v.sigma);
        const std::vector<wide> &w = weights_[at.z];
        testing123::require(w.size() == u_.size()); // both have Cz components
        for (std::size_t i = 0; i < u_.size(); ++i) {
            v.d_hat += w[i] * u_[i]; // equation (36)
        }
        const int r = test_.params.register_size;
        v.s_breve = clip(mod_star(v.d_hat + two_to(omega_) * (v.sigma - 4 * s_mid_), r) +
                             two_to(omega_ + 2) * s_mid_ + two_to(omega_ + 1),
                         two_to(omega_ + 2) * s_min_,
                         two_to(omega_ + 2) * s_max_ + two_to(omega_ + 1)); // equation (37)
        v.s_tilde = floor_of(v.s_breve, two_to(omega_ + 1));                // equation (38)
        v.s_hat = floor_of(v.s_tilde, 2);                                   // equation (39)
        v.m = maximum_error(at, v.s_hat);
        return v;
    }

    // Equation (56).
    [[nodiscard]] wide theta_of(const ccsds123::Position &at, const Values &v) const {
        if (at.y == 0 && at.x == 0) {
            return smallest(v.s_hat - s_min_, s_max_ - v.s_hat);
        }
        return smallest(floor_of(v.s_hat - s_min_ + v.m, 2 * v.m + 1),
                        floor_of(s_max_ - v.s_hat + v.m, 2 * v.m + 1));
    }

    // Equation (55).
    [[nodiscard]] wide map(const ccsds123::Position &at, const Values &v, wide q) const {
        const wide theta = theta_of(at, v);
        const wide power = modulo(v.s_tilde, 2) == 0 ? 1 : -1; // (-1) to the power of s-tilde
        if (magnitude(q) > theta) {
            return magnitude(q) + theta;
        }
        if (0 <= power * q && power * q <= theta) {
            return 2 * magnitude(q);
        }
        return 2 * magnitude(q) - 1;
    }

    // Section 4.6.3.
    void initialize_weights(std::uint32_t z) {
        const int previous = prediction_bands_of(z);
        std::vector<wide> &w = weights_[z];
        w.clear();
        if (test_.params.weight_init_method == ccsds123::WeightInitMethod::Default) {
            if (full_mode()) {
                w = {0, 0, 0}; // equation (34)
            }
            wide value = 7 * two_to(omega_) / 8; // equation (33)
            for (int i = 1; i <= previous; ++i) {
                w.push_back(value);
                value = floor_of(value, 8);
            }
            return;
        }
        const ccsds123::BandParams &band = test_.bands[z];
        std::vector<wide> lambda;
        if (full_mode()) {
            lambda = {band.directional_weight_init[0], band.directional_weight_init[1],
                      band.directional_weight_init[2]};
        }
        for (int i = 1; i <= previous; ++i) {
            lambda.push_back(band.central_weight_init[static_cast<std::size_t>(i - 1)]);
        }
        const int q = test_.params.weight_init_resolution;
        // equation (35); ceil(2^(Omega+2-Q) - 1) = ceil((2^(Omega+2) - 2^Q) / 2^Q)
        const wide added = ceil_of(two_to(omega_ + 2) - two_to(q), two_to(q));
        w.resize(lambda.size());
        const wide scale = two_to(omega_ + 3 - q);
        std::transform(lambda.begin(), lambda.end(), w.begin(),
                       [scale, added](wide component) { return scale * component + added; });
    }

    // Section 4.10.
    void update_weights(const ccsds123::Position &at, const Values &v) {
        const wide t = wide{at.y} * nx_ + at.x;
        const wide error = 2 * v.s_prime - v.s_tilde; // equation (49)
        const wide v_min = test_.params.update_exponent_initial;
        const wide v_max = test_.params.update_exponent_final;
        const wide t_inc = two_to(test_.params.update_interval_log2);
        const wide rho = clip(v_min + floor_of(t - nx_, t_inc), v_min, v_max) + d_ - omega_; // (50)
        const wide w_min = -two_to(omega_ + 2);                                              // (30)
        const wide w_max = two_to(omega_ + 2) - 1;
        const ccsds123::BandParams &band = test_.bands[at.z];
        std::vector<wide> &w = weights_[at.z];
        const std::size_t directional = full_mode() ? 3U : 0U;
        for (std::size_t j = 0; j < w.size(); ++j) {
            const int offset =
                j < directional ? band.intra_band_offset : band.inter_band_offset[j - directional];
            const int k = static_cast<int>(rho) + offset;
            // floor(1/2 (sgn+(e) 2^-k d + 1)), equations (51) to (54), as an exact fraction
            const wide step = k >= 0 ? floor_of(sgn_plus(error) * u_[j] + two_to(k), two_to(k + 1))
                                     : floor_of(sgn_plus(error) * u_[j] * two_to(-k) + 1, 2);
            w[j] = clip(w[j] + step, w_min, w_max);
        }
    }

    // Sections 4.9, 4.5.1, 4.6.3 and 4.10.
    void finish(const ccsds123::Position &at, Values &v) {
        const bool first = at.y == 0 && at.x == 0;
        if (first) {
            // s'(0) is not given by equation (48) with the m of 4.8.2.1; the sample is exact.
            v.s_prime = v.s_hat + v.q;
            v.s_double_prime = v.s_prime; // equation (46), t = 0
        } else {
            v.s_prime = clip(v.s_hat + v.q * (2 * v.m + 1), s_min_, s_max_); // (48)
            const int theta_resolution = test_.params.representative_resolution;
            const wide phi = test_.bands[at.z].damping;
            const wide psi = test_.bands[at.z].offset;
            const wide numerator = 4 * (two_to(theta_resolution) - phi) *
                                       (v.s_prime * two_to(omega_) -
                                        sgn(v.q) * v.m * psi * two_to(omega_ - theta_resolution)) +
                                   phi * v.s_breve - phi * two_to(omega_ + 1);
            const wide doubled = floor_of(numerator, two_to(omega_ + theta_resolution + 1)); // (47)
            v.s_double_prime = floor_of(doubled + 1, 2);                                     // (46)
        }
        representative_[index(at.z, at.y, at.x)] = v.s_double_prime;
        if (first) {
            initialize_weights(at.z);
            return;
        }
        central_[index(at.z, at.y, at.x)] = 4 * v.s_double_prime - v.sigma; // equation (24)
        update_weights(at, v);
    }
};

} // namespace reference123

#endif // CCSDS123X0B2_FUZZ_PREDICTOR_REFERENCE_HPP
