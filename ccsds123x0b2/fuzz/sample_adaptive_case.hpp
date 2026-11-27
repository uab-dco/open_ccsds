// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Turns the bytes of a harness input (format_sample_adaptive.hpp) into a valid set of parameters
// for the sample-adaptive coder, the mapped quantizer indices and the periodic error limit
// values, and the same parameters for the reference model. Test code, not library code: the STL
// is used freely.
#ifndef CCSDS123X0B2_FUZZ_SAMPLE_ADAPTIVE_CASE_HPP
#define CCSDS123X0B2_FUZZ_SAMPLE_ADAPTIVE_CASE_HPP

#include <ccsds123x0b2/core/encoding_params.hpp>
#include <ccsds123x0b2/core/image_params.hpp>
#include <ccsds123x0b2/core/predictor_params.hpp>
#include <ccsds123x0b2/core/sequence.hpp>
#include <ccsds123x0b2/core/symbol.hpp>

#include "format_sample_adaptive.hpp"
#include "sample_adaptive_reference.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace testing123 {

/// The largest number of samples of an image of the general harnesses.
inline constexpr std::uint64_t kSampleAdaptiveBudget = 24000;

/// The three dimensions of an image.
struct SaDimensions {
    std::uint32_t nx = 1;
    std::uint32_t ny = 1;
    std::uint32_t nz = 1;
};

/// @return the dimensions that the header stands for.
[[nodiscard]] inline SaDimensions
sa_dimensions_of(const inputfmt::sample_adaptive::Header &header) {
    SaDimensions out;
    out.nx = 1U + header.nx % 16U;
    out.ny = header.ny < 200U ? 1U + header.ny % 24U : 25U + 10U * (header.ny - 200U);
    out.nz = 1U + header.nz % 8U;
    while (out.nz > 1U && std::uint64_t{out.nx} * out.ny * out.nz > kSampleAdaptiveBudget) {
        --out.nz;
    }
    return out;
}

/// A well mixed function of its arguments, for everything random.
[[nodiscard]] inline std::uint64_t mix(std::uint64_t seed, std::uint64_t a, std::uint64_t b) {
    std::uint64_t v =
        (seed * 0x9E3779B97F4A7C15ULL) ^ (a * 0xC2B2AE3D27D4EB4FULL) ^ (b * 0x165667B19E3779F9ULL);
    v ^= v >> 30U;
    v *= 0xBF58476D1CE4E5B9ULL;
    v ^= v >> 27U;
    v *= 0x94D049BB133111EBULL;
    return v ^ (v >> 31U);
}

/// Parameters and data of one harness input. It cannot be copied or moved, because the encoder
/// parameters hold a view of the table that it owns.
class SampleAdaptiveCase {
  public:
    /// @param[in] in a parsed input.
    /// @param[in] dimensions the dimensions of the image.
    /// @param[in] with_values whether to make the mapped indices (a decoder needs none).
    SampleAdaptiveCase(const inputfmt::sample_adaptive::Input &in, const SaDimensions &dimensions,
                       bool with_values = true)
        : header_(in.header), data_(in.data) {
        make_parameters(dimensions);
        if (with_values) {
            make_values();
        }
    }
    SampleAdaptiveCase(const SampleAdaptiveCase &) = delete;
    SampleAdaptiveCase &operator=(const SampleAdaptiveCase &) = delete;
    SampleAdaptiveCase(SampleAdaptiveCase &&) = delete;
    SampleAdaptiveCase &operator=(SampleAdaptiveCase &&) = delete;
    ~SampleAdaptiveCase() = default;

    ccsds123::ImageParams image;
    ccsds123::FidelityParams fidelity;
    ccsds123::EncodingParams encoding;
    unsigned word_size = 1; ///< B

    /// @return the largest mapped index, 2^D - 1.
    [[nodiscard]] std::uint32_t largest() const {
        return ccsds123::max_unsigned_of_width(image.dynamic_range);
    }

    /// @return the number of samples.
    [[nodiscard]] std::size_t samples() const {
        return static_cast<std::size_t>(image.nx) * image.ny * image.nz;
    }

    /// @return where sample `at` is in a band-major array of the image.
    [[nodiscard]] std::size_t offset_of(const ccsds123::Position &at) const {
        return (static_cast<std::size_t>(at.z) * image.ny + at.y) * image.nx + at.x;
    }

    /// @return delta_{z,y,x}.
    [[nodiscard]] std::uint32_t mapped_index(const ccsds123::Position &at) const {
        return mapped_[offset_of(at)];
    }

    /// @return all mapped indices, band-major.
    [[nodiscard]] const std::vector<std::uint32_t> &mapped() const { return mapped_; }

    /// @return the number of bits of an error limit value of the kind.
    [[nodiscard]] unsigned limit_width(ccsds123::SlotKind kind) const {
        return kind == ccsds123::SlotKind::AbsoluteErrorLimit ? fidelity.absolute.bit_depth
                                                              : fidelity.relative.bit_depth;
    }

    /// @return the periodic error limit value of the slot (kind, z, first frame y).
    [[nodiscard]] std::uint32_t limit_value(bool absolute, std::uint64_t z, std::uint64_t y) const {
        const std::uint32_t top = ccsds123::max_unsigned_of_width(
            absolute ? fidelity.absolute.bit_depth : fidelity.relative.bit_depth);
        const std::uint64_t random = mix(header_.seed, z + (absolute ? 1000003U : 2000003U), y);
        switch (header_.limit_pattern % 3U) {
        case 0:
            return 0U;
        case 1:
            return static_cast<std::uint32_t>(random) & top;
        default:
            return (random & 1U) != 0U ? top : 0U;
        }
    }

    /// @return limit_value of an error limit slot.
    [[nodiscard]] std::uint32_t limit_value(const ccsds123::Slot &slot) const {
        return limit_value(slot.kind == ccsds123::SlotKind::AbsoluteErrorLimit, slot.at.z,
                           slot.at.y);
    }

    /// @return the value of a slot of the sequence.
    [[nodiscard]] std::uint32_t value_of(const ccsds123::Slot &slot) const {
        return slot.kind == ccsds123::SlotKind::MappedIndex ? mapped_index(slot.at)
                                                            : limit_value(slot);
    }

    /// @param[in] with encoder parameters of this case, possibly with another order.
    /// @return the parameters of the entropy coder input sequence.
    [[nodiscard]] ccsds123::SequenceParams sequence(const ccsds123::EncodingParams &with) const {
        ccsds123::PredictorParams predictor;
        predictor.fidelity = fidelity;
        return ccsds123::make_sequence_params(image, predictor, with);
    }

    /// @return the same parameters for the reference model.
    [[nodiscard]] reference123::sample_adaptive::Params reference_params() const {
        reference123::sample_adaptive::Params p;
        p.nx = image.nx;
        p.ny = image.ny;
        p.nz = image.nz;
        p.d = image.dynamic_range;
        const ccsds123::SampleAdaptiveParams &coder = encoding.sample_adaptive;
        p.u_max = coder.unary_length_limit;
        p.gamma0 = coder.initial_count_exponent;
        p.gamma_star = coder.rescaling_counter_size;
        for (std::uint32_t z = 0; z < image.nz; ++z) {
            p.k_second.push_back(coder.use_accumulator_constant ? coder.accumulator_constant
                                                                : table_[z]);
        }
        p.band_sequential = encoding.order == ccsds123::SampleOrder::BandSequential;
        p.m = encoding.interleaving_depth;
        p.periodic = fidelity.periodic_update;
        p.u = fidelity.update_period_exponent;
        const unsigned method = static_cast<unsigned>(fidelity.method);
        p.absolute = method == 1U || method == 3U;
        p.relative = method == 2U || method == 3U;
        p.absolute_band_dependent =
            fidelity.absolute.assignment == ccsds123::ErrorLimitAssignment::BandDependent;
        p.relative_band_dependent =
            fidelity.relative.assignment == ccsds123::ErrorLimitAssignment::BandDependent;
        p.d_a = fidelity.absolute.bit_depth;
        p.d_r = fidelity.relative.bit_depth;
        return p;
    }

  private:
    void make_parameters(const SaDimensions &dimensions) {
        namespace fmt = inputfmt::sample_adaptive;
        const fmt::Header &h = header_;
        image.nx = dimensions.nx;
        image.ny = dimensions.ny;
        image.nz = dimensions.nz;
        const unsigned d = 2U + h.dynamic_range % 31U;
        image.dynamic_range = static_cast<std::uint8_t>(d);

        const bool sequential = (h.flags & fmt::kSequential) != 0U;
        encoding.order = sequential ? ccsds123::SampleOrder::BandSequential
                                    : ccsds123::SampleOrder::BandInterleaved;
        encoding.interleaving_depth = 1U + h.depth % image.nz;
        encoding.coder = ccsds123::EntropyCoderType::SampleAdaptive;
        word_size = 1U + h.word_size % 8U;
        encoding.output_word_size = static_cast<std::uint8_t>(word_size);

        fidelity.method =
            static_cast<ccsds123::FidelityMethod>((h.flags >> fmt::kMethodShift) & 3U);
        fidelity.periodic_update = !sequential && (h.flags & fmt::kPeriodic) != 0U &&
                                   fidelity.method != ccsds123::FidelityMethod::Lossless;
        fidelity.update_period_exponent = static_cast<std::uint8_t>(h.period % 10U);
        const unsigned depth_limit = std::min(d - 1U, 16U);
        fidelity.absolute.bit_depth = static_cast<std::uint8_t>(1U + h.da % depth_limit);
        fidelity.relative.bit_depth = static_cast<std::uint8_t>(1U + h.dr % depth_limit);
        fidelity.absolute.assignment = (h.flags & fmt::kAbsolutePerBand) != 0U
                                           ? ccsds123::ErrorLimitAssignment::BandDependent
                                           : ccsds123::ErrorLimitAssignment::BandIndependent;
        fidelity.relative.assignment = (h.flags & fmt::kRelativePerBand) != 0U
                                           ? ccsds123::ErrorLimitAssignment::BandDependent
                                           : ccsds123::ErrorLimitAssignment::BandIndependent;
        make_coder_parameters(d);
    }

    void make_coder_parameters(unsigned d) {
        namespace fmt = inputfmt::sample_adaptive;
        const fmt::Header &h = header_;
        ccsds123::SampleAdaptiveParams &coder = encoding.sample_adaptive;
        coder.unary_length_limit = static_cast<std::uint8_t>(8U + h.unary_limit % 25U);
        const unsigned gamma0 = 1U + h.count_exponent % 8U;
        coder.initial_count_exponent = static_cast<std::uint8_t>(gamma0);
        const unsigned low = std::max(4U, gamma0 + 1U);
        coder.rescaling_counter_size =
            static_cast<std::uint8_t>(low + h.counter_size % (12U - low));
        const unsigned largest_init = std::min(d - 2U, 14U);
        const unsigned constant = h.constant % (largest_init + 1U);
        coder.use_accumulator_constant = (h.flags & fmt::kTable) == 0U;
        coder.accumulator_constant = static_cast<std::uint8_t>(constant);
        if (coder.use_accumulator_constant) {
            return;
        }
        for (std::uint32_t z = 0; z < image.nz; ++z) {
            const std::uint64_t random = mix(h.seed, z, 3000017U);
            std::uint64_t value = constant;
            if (h.table_pattern % 3U == 1U) {
                value = random % (largest_init + 1U);
            } else if (h.table_pattern % 3U == 2U) {
                value = (random & 1U) != 0U ? largest_init : 0U;
            }
            table_.push_back(static_cast<std::uint8_t>(value));
        }
        coder.accumulator_table =
            ccsds123::ArrayView<const std::uint8_t>(table_.data(), table_.size());
    }

    /// @return value number `index` of the tail, read as ceil(D / 8) bytes, the tail cycled.
    [[nodiscard]] std::uint32_t from_tail(std::uint64_t index) const {
        if (data_.empty()) {
            return 0U;
        }
        const std::uint64_t bytes = (image.dynamic_range + 7U) / 8U;
        std::uint64_t value = 0;
        for (std::uint64_t i = 0; i < bytes; ++i) {
            value =
                (value << 8U) | data_[static_cast<std::size_t>((index * bytes + i) % data_.size())];
        }
        return static_cast<std::uint32_t>(value) & largest();
    }

    /// @return a value next to a boundary of the codewords of code parameter k.
    [[nodiscard]] std::uint32_t around_parameter(unsigned k, std::uint64_t random) const {
        const std::uint64_t step = std::uint64_t{1} << k;
        const std::uint64_t escape = encoding.sample_adaptive.unary_length_limit * step;
        const std::array<std::uint64_t, 9> choices = {0U,
                                                      largest(),
                                                      step - 1U,
                                                      step,
                                                      escape - 1U,
                                                      escape,
                                                      escape - step,
                                                      escape - step - 1U,
                                                      escape + step - 1U};
        return static_cast<std::uint32_t>(
            std::min<std::uint64_t>(choices[random % choices.size()], largest()));
    }

    /// @return mapped index number t of band z by the data pattern, which is not 7.
    [[nodiscard]] std::uint32_t patterned(std::uint64_t z, std::uint64_t t) const {
        const std::uint64_t index = z * image.nx * image.ny + t;
        const std::uint64_t random = mix(header_.seed, z, t);
        const auto low = static_cast<std::uint32_t>(random >> 32U) & largest();
        switch (header_.data_pattern % 8U) {
        case 0:
            return from_tail(index);
        case 1:
            return std::min(static_cast<std::uint32_t>(random % 5U), largest());
        case 2:
            return low;
        case 3:
            return (random & 1U) != 0U ? largest() : 0U;
        case 4:
            return from_tail(0U);
        case 5:
            return random % 37U == 0U ? largest() : 0U;
        default:
            return static_cast<std::uint32_t>(std::uint64_t{low} >>
                                              (random % (image.dynamic_range + 1U)));
        }
    }

    void make_values() {
        const reference123::sample_adaptive::Params p = reference_params();
        const std::uint64_t per_band = std::uint64_t{image.nx} * image.ny;
        mapped_.assign(samples(), 0U);
        for (std::uint32_t z = 0; z < image.nz; ++z) {
            reference123::sample_adaptive::Statistics statistics(p.d, p.k_second[z], p.gamma0,
                                                                 p.gamma_star);
            for (std::uint64_t t = 0; t < per_band; ++t) {
                const auto at = static_cast<std::size_t>(z * per_band + t);
                if (header_.data_pattern % 8U != 7U) {
                    mapped_[at] = patterned(z, t);
                    continue;
                }
                if (t > 1U) {
                    statistics.next(mapped_[at - 1U]);
                }
                const std::uint64_t random = mix(header_.seed, z, t);
                mapped_[at] = around_parameter(t == 0U ? 0U : statistics.k(), random);
            }
        }
    }

    inputfmt::sample_adaptive::Header header_;
    std::vector<std::uint8_t> data_;
    std::vector<std::uint8_t> table_;
    std::vector<std::uint32_t> mapped_;
};

} // namespace testing123

#endif // CCSDS123X0B2_FUZZ_SAMPLE_ADAPTIVE_CASE_HPP
