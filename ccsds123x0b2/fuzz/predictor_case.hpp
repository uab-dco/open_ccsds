// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// A predictor test case built from an input of format_predictor.hpp: the image, the parameters,
// the samples (or mapped indices) and the periodic error limit values. Test code: the STL is
// used freely.
#ifndef CCSDS123X0B2_FUZZ_PREDICTOR_CASE_HPP
#define CCSDS123X0B2_FUZZ_PREDICTOR_CASE_HPP

#include "format_predictor.hpp"
#include "test_support.hpp"

#include <ccsds123x0b2/core/sequence.hpp>
#include <ccsds123x0b2/core/symbol.hpp>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace testing123 {

/// The image dimensions of a case.
struct Dimensions {
    std::uint32_t nx = 1;
    std::uint32_t ny = 1;
    std::uint32_t nz = 1;
};

/// Largest number of samples of a case of the ordinary predictor harnesses.
inline constexpr std::uint64_t kSampleBudget = 6000;

/// @param[in] header raw field values.
/// @return the dimensions they stand for, with NY reduced to respect the sample budget.
[[nodiscard]] inline Dimensions dimensions_of(const inputfmt::predictor::Header &header) {
    Dimensions d;
    d.nx = 1U + header.nx % 16U;
    d.ny = header.ny < 200U ? 1U + header.ny % 24U : 25U + 10U * (header.ny - 200U);
    d.nz = 1U + header.nz % 20U;
    if (std::uint64_t{d.nx} * d.ny * d.nz > kSampleBudget) {
        d.ny = static_cast<std::uint32_t>(
            std::max<std::uint64_t>(1U, kSampleBudget / (std::uint64_t{d.nx} * d.nz)));
    }
    return d;
}

/// A deterministic pseudo random function (the finalizer of SplitMix64).
///
/// @return a value that depends on all four arguments.
[[nodiscard]] inline std::uint64_t hash_of(std::uint64_t seed, std::uint64_t a, std::uint64_t b,
                                           std::uint64_t c) {
    std::uint64_t x = seed;
    for (const std::uint64_t part : {a, b, c}) {
        x += 0x9E3779B97F4A7C15ULL + part;
        x = (x ^ (x >> 30U)) * 0xBF58476D1CE4E5B9ULL;
        x = (x ^ (x >> 27U)) * 0x94D049BB133111EBULL;
        x ^= x >> 31U;
    }
    return x;
}

/// A predictor test case. Not copyable: the parameters point into its band table.
class PredictorCase {
  public:
    ccsds123::ImageParams image;
    ccsds123::PredictorParams params;
    ccsds123::EncodingParams encoding; ///< order and interleaving depth
    std::vector<ccsds123::BandParams> bands;

    /// @param[in] input a parsed input.
    /// @param[in] size the dimensions to use.
    PredictorCase(const inputfmt::predictor::Input &input, const Dimensions &size)
        : header_(input.header), data_(input.data) {
        build_image(size);
        build_predictor();
        build_fidelity();
        build_bands();
        require(ccsds123::validate_image_params(image) == ccsds123::Status::Ok);
        require(ccsds123::validate_predictor_params(image, params) == ccsds123::Status::Ok);
        require(ccsds123::validate_encoding_params(image, params, encoding) ==
                ccsds123::Status::Ok);
    }

    /// @param[in] input a parsed input, with the dimensions of its header.
    explicit PredictorCase(const inputfmt::predictor::Input &input)
        : PredictorCase(input, dimensions_of(input.header)) {}

    PredictorCase(const PredictorCase &) = delete;
    PredictorCase &operator=(const PredictorCase &) = delete;

    /// @return NX * NY * NZ.
    [[nodiscard]] std::size_t sample_count() const {
        return std::size_t{image.nx} * image.ny * image.nz;
    }

    /// @param[in] at coordinates of a sample.
    /// @return its place in an array that holds the cube band by band, frame by frame.
    [[nodiscard]] std::size_t index_of(const ccsds123::Position &at) const {
        return (std::size_t{at.z} * image.ny + at.y) * image.nx + at.x;
    }

    /// @return the sequence parameters of the case.
    [[nodiscard]] ccsds123::SequenceParams sequence() const {
        return ccsds123::make_sequence_params(image, params, encoding);
    }

    /// @return the input image of the case, every sample inside [smin, smax].
    [[nodiscard]] std::vector<ccsds123::Sample> samples() const {
        std::vector<ccsds123::Sample> cube(sample_count());
        for (std::uint32_t z = 0; z < image.nz; ++z) {
            for (std::uint32_t y = 0; y < image.ny; ++y) {
                for (std::uint32_t x = 0; x < image.nx; ++x) {
                    cube[index_of({.z = z, .y = y, .x = x})] = sample_at({.z = z, .y = y, .x = x});
                }
            }
        }
        return cube;
    }

    /// @return arbitrary D-bit values to be decoded as mapped indices.
    [[nodiscard]] std::vector<std::uint32_t> mapped_indices() const {
        std::vector<std::uint32_t> cube(sample_count());
        for (std::uint32_t z = 0; z < image.nz; ++z) {
            for (std::uint32_t y = 0; y < image.ny; ++y) {
                for (std::uint32_t x = 0; x < image.nx; ++x) {
                    cube[index_of({.z = z, .y = y, .x = x})] =
                        mapped_index_at({.z = z, .y = y, .x = x});
                }
            }
        }
        return cube;
    }

    /// The periodic error limit value of a slot, always inside its range.
    ///
    /// @param[in] kind one of the two error limit kinds.
    /// @param[in] period the update period number.
    /// @param[in] z the band, or 0 for a band-independent limit.
    /// @return A* or az, R* or rz of that period.
    [[nodiscard]] std::uint32_t periodic_limit(ccsds123::SlotKind kind, std::uint32_t period,
                                               std::uint32_t z) const {
        const bool absolute = kind == ccsds123::SlotKind::AbsoluteErrorLimit;
        const ccsds123::ErrorLimitParams &settings =
            absolute ? params.fidelity.absolute : params.fidelity.relative;
        const std::uint32_t largest = ccsds123::max_unsigned_of_width(settings.bit_depth);
        const std::uint64_t random = hash_of(header_.seed, 7U + (absolute ? 0U : 1U), period, z);
        switch (header_.limit_pattern % 3U) {
        case 1:
            // mostly small limits, so that the quantizer stays interesting
            return static_cast<std::uint32_t>((random >> 8U) %
                                              ((random & 3U) == 0U
                                                   ? std::uint64_t{largest} + 1U
                                                   : std::min<std::uint64_t>(4U, largest + 1ULL)));
        case 2:
            return (random & 1U) == 0U ? 0U : largest;
        default:
            return settings.constant;
        }
    }

    /// @return a pseudo random number that depends on the seed of the case and on the argument.
    [[nodiscard]] std::uint64_t random(std::uint64_t what) const {
        return hash_of(header_.seed, 99U, what, 0U);
    }

  private:
    inputfmt::predictor::Header header_;
    std::vector<std::uint8_t> data_;

    void build_image(const Dimensions &size) {
        image.nx = size.nx;
        image.ny = size.ny;
        image.nz = size.nz;
        image.dynamic_range = static_cast<std::uint8_t>(2U + header_.dynamic_range % 31U);
        image.signed_samples = (header_.flags & inputfmt::predictor::kSigned) != 0U;
    }

    void build_predictor() {
        namespace fmt = inputfmt::predictor;
        params.prediction_bands = static_cast<std::uint8_t>(header_.bands % 16U);
        const bool full = (header_.flags & fmt::kFullMode) != 0U && image.nx > 1U;
        params.mode = full ? ccsds123::PredictionMode::Full : ccsds123::PredictionMode::Reduced;
        unsigned sum = (header_.flags >> fmt::kSumShift) & 3U;
        if (image.nx == 1U) {
            sum |= 2U; // column-oriented
        }
        params.local_sum_type = static_cast<ccsds123::LocalSumType>(sum);
        const unsigned omega = 4U + header_.omega % 16U;
        params.weight_resolution = static_cast<std::uint8_t>(omega);
        const unsigned smallest = std::max(32U, image.dynamic_range + omega + 2U);
        params.register_size =
            static_cast<std::uint8_t>(smallest + header_.register_size % (65U - smallest));
        params.update_interval_log2 = static_cast<std::uint8_t>(4U + header_.interval % 8U);
        const int vmin = -6 + header_.vmin % 16;
        params.update_exponent_initial = static_cast<std::int8_t>(vmin);
        params.update_exponent_final = static_cast<std::int8_t>(vmin + header_.vmax % (10 - vmin));
        params.weight_init_method = (header_.flags & fmt::kCustomInit) != 0U
                                        ? ccsds123::WeightInitMethod::Custom
                                        : ccsds123::WeightInitMethod::Default;
        params.weight_init_resolution = static_cast<std::uint8_t>(3U + header_.q % (omega + 1U));
        params.representative_resolution = static_cast<std::uint8_t>(header_.theta % 5U);
        const bool sequential = (header_.flags & fmt::kSequential) != 0U;
        encoding.order = sequential ? ccsds123::SampleOrder::BandSequential
                                    : ccsds123::SampleOrder::BandInterleaved;
        encoding.interleaving_depth = 1U + header_.depth % image.nz;
    }

    void build_fidelity() {
        ccsds123::FidelityParams &fidelity = params.fidelity;
        fidelity.method = static_cast<ccsds123::FidelityMethod>(header_.fidelity & 3U);
        fidelity.absolute.assignment =
            static_cast<ccsds123::ErrorLimitAssignment>((header_.fidelity >> 2U) & 1U);
        fidelity.relative.assignment =
            static_cast<ccsds123::ErrorLimitAssignment>((header_.fidelity >> 3U) & 1U);
        const unsigned deepest = std::min(image.dynamic_range - 1U, 16U);
        fidelity.absolute.bit_depth = static_cast<std::uint8_t>(1U + header_.da % deepest);
        fidelity.relative.bit_depth = static_cast<std::uint8_t>(1U + header_.dr % deepest);
        fidelity.absolute.constant =
            static_cast<std::uint16_t>(header_.absolute % (1U << fidelity.absolute.bit_depth));
        fidelity.relative.constant =
            static_cast<std::uint16_t>(header_.relative % (1U << fidelity.relative.bit_depth));
        fidelity.periodic_update = (header_.flags & inputfmt::predictor::kPeriodic) != 0U &&
                                   fidelity.method != ccsds123::FidelityMethod::Lossless &&
                                   encoding.order == ccsds123::SampleOrder::BandInterleaved;
        fidelity.update_period_exponent = static_cast<std::uint8_t>(header_.period % 10U);
    }

    /// @return a value for one per-band parameter that takes the values low to high.
    [[nodiscard]] std::int64_t band_value(std::uint32_t z, unsigned which, std::int64_t low,
                                          std::int64_t high, std::int64_t uniform) const {
        const std::uint64_t noise = hash_of(header_.seed, 1U, z, which);
        switch (header_.band_pattern % 3U) {
        case 1:
            return low +
                   static_cast<std::int64_t>(noise % static_cast<std::uint64_t>(high - low + 1));
        case 2:
            return (noise & 1U) == 0U ? low : high;
        default:
            return uniform;
        }
    }

    void build_bands() {
        bands.resize(image.nz);
        for (std::uint32_t z = 0; z < image.nz; ++z) {
            build_band_scalars(z);
            build_band_weights(z);
        }
        params.bands = ccsds123::ArrayView<const ccsds123::BandParams>(bands.data(), bands.size());
    }

    void build_band_scalars(std::uint32_t z) {
        ccsds123::BandParams &band = bands[z];
        const auto top = static_cast<std::int64_t>((1U << params.representative_resolution) - 1U);
        band.damping =
            static_cast<std::uint8_t>(band_value(z, 0, 0, top, header_.damping % (top + 1)));
        if (params.fidelity.method != ccsds123::FidelityMethod::Lossless) {
            band.offset =
                static_cast<std::uint8_t>(band_value(z, 1, 0, top, header_.offset % (top + 1)));
        }
        const std::int64_t largest_a = (1 << params.fidelity.absolute.bit_depth) - 1;
        const std::int64_t largest_r = (1 << params.fidelity.relative.bit_depth) - 1;
        band.absolute_error_limit = static_cast<std::uint16_t>(
            band_value(z, 2, 0, largest_a, params.fidelity.absolute.constant));
        band.relative_error_limit = static_cast<std::uint16_t>(
            band_value(z, 3, 0, largest_r, params.fidelity.relative.constant));
    }

    void build_band_weights(std::uint32_t z) {
        ccsds123::BandParams &band = bands[z];
        const std::int64_t uniform_offset = -6 + header_.weight_offset % 12;
        const std::int64_t half = std::int64_t{1} << (params.weight_init_resolution - 1U);
        const std::int64_t uniform_init =
            static_cast<std::int64_t>(header_.weight_init % static_cast<std::uint64_t>(2 * half)) -
            half;
        band.intra_band_offset = static_cast<std::int8_t>(band_value(z, 4, -6, 5, uniform_offset));
        for (unsigned i = 0; i < ccsds123::kMaxPredictionBands; ++i) {
            band.inter_band_offset[i] =
                static_cast<std::int8_t>(band_value(z, 10U + i, -6, 5, uniform_offset));
            band.central_weight_init[i] =
                static_cast<std::int32_t>(band_value(z, 30U + i, -half, half - 1, uniform_init));
        }
        for (unsigned i = 0; i < ccsds123::kDirectionalDifferences; ++i) {
            band.directional_weight_init[i] =
                static_cast<std::int32_t>(band_value(z, 50U + i, -half, half - 1, uniform_init));
        }
    }

    /// @return value number `index` of the tail taken as ceil(D / 8) bytes per value, cycled,
    ///         reduced to D bits; 0 for an empty tail.
    [[nodiscard]] std::uint32_t tail_value(std::uint64_t index) const {
        if (data_.empty()) {
            return 0U;
        }
        const unsigned width = (image.dynamic_range + 7U) / 8U;
        std::uint64_t value = 0;
        for (unsigned i = 0; i < width; ++i) {
            value |= std::uint64_t{data_[(index * width + i) % data_.size()]} << (8U * i);
        }
        return static_cast<std::uint32_t>(value & ((std::uint64_t{1} << image.dynamic_range) - 1U));
    }

    /// @return the sample whose D-bit two's complement or unsigned representation is `bits`.
    [[nodiscard]] ccsds123::Sample sample_of_bits(std::uint32_t bits) const {
        auto value = static_cast<std::int64_t>(bits);
        const std::int64_t half = std::int64_t{1} << (image.dynamic_range - 1U);
        if (image.signed_samples && value >= half) {
            value -= 2 * half;
        }
        return value;
    }

    [[nodiscard]] ccsds123::Sample smooth_sample(const ccsds123::Position &at,
                                                 std::uint64_t noise) const {
        const ccsds123::SampleRange range = ccsds123::sample_range(image);
        const std::int64_t span = range.upper - range.lower;
        // a slow ramp across the three dimensions, a different level per band, and a little noise
        const std::int64_t ramp = (span / 512) * ((at.x + 2 * at.y) % 64) +
                                  (span / 64) * static_cast<std::int64_t>(at.z % 8U);
        const std::int64_t value =
            range.lower + span / 4 + ramp + static_cast<std::int64_t>(noise % 7U) - 3;
        return std::clamp(value, range.lower, range.upper);
    }

    [[nodiscard]] ccsds123::Sample sample_at(const ccsds123::Position &at) const {
        const ccsds123::SampleRange range = ccsds123::sample_range(image);
        const std::uint64_t index = index_of(at);
        const std::uint64_t noise = hash_of(header_.seed, 2U, index, 0U);
        const auto uniform = static_cast<std::int64_t>(
            (noise >> 8U) % static_cast<std::uint64_t>(range.upper - range.lower + 1));
        switch (header_.data_pattern % 6U) {
        case 1:
            return smooth_sample(at, noise);
        case 2:
            return range.lower + uniform;
        case 3:
            return (noise & 1U) == 0U ? range.lower : range.upper;
        case 4:
            return sample_of_bits(tail_value(0));
        case 5:
            return (noise & 15U) == 0U ? range.lower + uniform : sample_of_bits(tail_value(0));
        default:
            return sample_of_bits(tail_value(index));
        }
    }

    [[nodiscard]] std::uint32_t mapped_index_at(const ccsds123::Position &at) const {
        const std::uint64_t largest = (std::uint64_t{1} << image.dynamic_range) - 1U;
        const std::uint64_t index = index_of(at);
        const std::uint64_t noise = hash_of(header_.seed, 3U, index, 0U);
        const auto uniform = static_cast<std::uint32_t>((noise >> 8U) % (largest + 1U));
        switch (header_.data_pattern % 6U) {
        case 1:
            return static_cast<std::uint32_t>(std::min<std::uint64_t>((noise >> 8U) % 4U, largest));
        case 2:
            return uniform;
        case 3:
            return (noise & 1U) == 0U ? 0U : static_cast<std::uint32_t>(largest);
        case 4:
            return tail_value(0);
        case 5:
            return (noise & 15U) == 0U ? uniform : tail_value(0);
        default:
            return tail_value(index);
        }
    }
};

} // namespace testing123

#endif // CCSDS123X0B2_FUZZ_PREDICTOR_CASE_HPP
