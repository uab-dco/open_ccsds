// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// An end-to-end test case built from an input of format_tools_roundtrip.hpp: valid parameters of
// every part, the raw image, and the periodic error limit values. Test code: the STL is used
// freely.
#ifndef CCSDS123X0B2_FUZZ_TOOLS_CASE_HPP
#define CCSDS123X0B2_FUZZ_TOOLS_CASE_HPP

#include "format_tools_roundtrip.hpp"
#include "predictor_case.hpp"
#include "test_support.hpp"

#include <ccsds123x0b2/ccsds123.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace testing123::tools {

/// @return the dimensions that an input stands for.
[[nodiscard]] inline Dimensions case_dimensions(const inputfmt::tools_roundtrip::Input &input) {
    namespace fmt = inputfmt::tools_roundtrip;
    const inputfmt::predictor::Header &header = input.predictor.header;
    if (input.header.size < fmt::kWidest) {
        return dimensions_of(header);
    }
    Dimensions d{.nx = 1U + header.nx % 2U, .ny = 1U + header.ny % 2U, .nz = 1U + header.nz % 2U};
    if (input.header.size == fmt::kWidest) {
        d.nx = ccsds123::kMaxDimension;
    } else if (input.header.size == fmt::kTallest) {
        d.ny = ccsds123::kMaxDimension;
    } else {
        d.nz = ccsds123::kMaxDimension;
    }
    return d;
}

/// A test case. Not copyable: the parameters point into its tables.
class ToolsCase {
  public:
    ccsds123::Parameters parameters;
    ccsds123::RawFormat format;
    std::vector<std::uint16_t> absolute_limits; ///< periodic values, in the library's order
    std::vector<std::uint16_t> relative_limits;
    std::vector<std::uint8_t> accumulator_table;
    std::vector<std::uint64_t> initial_accumulators;

    explicit ToolsCase(const inputfmt::tools_roundtrip::Input &input)
        : header_(input.header),
          predictor_(std::make_unique<PredictorCase>(input.predictor, case_dimensions(input))) {
        build_encoding();
        build_header_options();
        build_tables();
        build_limits();
        build_format();
        parameters.image = predictor_->image;
        parameters.predictor = predictor_->params;
        parameters.encoding = encoding_;
        parameters.header = header_params_;
    }

    ToolsCase(const ToolsCase &) = delete;
    ToolsCase &operator=(const ToolsCase &) = delete;

    /// @return the predictor part: bands, samples and the periodic limit values.
    [[nodiscard]] const PredictorCase &predictor() const { return *predictor_; }

    [[nodiscard]] ccsds123::PeriodicLimits limits() const {
        return {.absolute = absolute_limits, .relative = relative_limits};
    }

    /// @return a pseudo random number that depends on the seed of the case and the arguments.
    [[nodiscard]] std::uint64_t random(std::uint64_t what, std::uint64_t which = 0) const {
        return hash_of(predictor_->random(what), 11U, which, 0U);
    }

    /// @param[in] samples the samples, band by band, frame by frame.
    /// @return the raw image of the case, built byte by byte, one loop nest per layout.
    [[nodiscard]] std::vector<std::uint8_t>
    raw_image(const std::vector<ccsds123::Sample> &samples) const {
        const ccsds123::ImageParams &image = parameters.image;
        std::vector<std::uint8_t> raw;
        raw.reserve(samples.size() * format.bytes_per_sample);
        const auto put = [&](std::uint32_t z, std::uint32_t y, std::uint32_t x) {
            const auto bits =
                static_cast<std::uint64_t>(samples[(std::size_t{z} * image.ny + y) * image.nx + x]);
            for (unsigned i = 0; i < format.bytes_per_sample; ++i) {
                const unsigned shift = format.byte_order == common::ByteOrder::Little
                                           ? 8U * i
                                           : 8U * (format.bytes_per_sample - 1U - i);
                raw.push_back(static_cast<std::uint8_t>(bits >> shift));
            }
        };
        if (format.layout == ccsds123::SampleLayout::Bsq) {
            for (std::uint32_t z = 0; z < image.nz; ++z) {
                for (std::uint32_t y = 0; y < image.ny; ++y) {
                    for (std::uint32_t x = 0; x < image.nx; ++x) {
                        put(z, y, x);
                    }
                }
            }
        } else if (format.layout == ccsds123::SampleLayout::Bip) {
            for (std::uint32_t y = 0; y < image.ny; ++y) {
                for (std::uint32_t x = 0; x < image.nx; ++x) {
                    for (std::uint32_t z = 0; z < image.nz; ++z) {
                        put(z, y, x);
                    }
                }
            }
        } else {
            for (std::uint32_t y = 0; y < image.ny; ++y) {
                for (std::uint32_t z = 0; z < image.nz; ++z) {
                    for (std::uint32_t x = 0; x < image.nx; ++x) {
                        put(z, y, x);
                    }
                }
            }
        }
        return raw;
    }

  private:
    inputfmt::tools_roundtrip::Header header_;
    std::unique_ptr<PredictorCase> predictor_;
    ccsds123::EncodingParams encoding_;
    ccsds123::HeaderParams header_params_;
    std::vector<ccsds123::SupplementaryTable> tables_;
    std::vector<std::vector<std::uint32_t>> elements_;

    void build_encoding() {
        const ccsds123::ImageParams &image = predictor_->image;
        encoding_ = predictor_->encoding;
        encoding_.output_word_size = static_cast<std::uint8_t>(1U + header_.word % 8U);
        encoding_.coder = static_cast<ccsds123::EntropyCoderType>(header_.coder % 3U);
        const unsigned unary = 8U + header_.unary % 25U;
        const unsigned count_exponent = 1U + header_.count_exponent % 8U;
        const unsigned low = std::max(4U, count_exponent + 1U);
        const unsigned counter = low + header_.counter % (12U - low);
        const unsigned largest_k = std::min(image.dynamic_range - 2U, 14U);

        ccsds123::SampleAdaptiveParams &adaptive = encoding_.sample_adaptive;
        adaptive.unary_length_limit = static_cast<std::uint8_t>(unary);
        adaptive.initial_count_exponent = static_cast<std::uint8_t>(count_exponent);
        adaptive.rescaling_counter_size = static_cast<std::uint8_t>(counter);
        adaptive.use_accumulator_constant = (header_.coder_flags & 1U) == 0U;
        adaptive.accumulator_constant =
            static_cast<std::uint8_t>(header_.constant % (largest_k + 1U));
        if (!adaptive.use_accumulator_constant) {
            accumulator_table.resize(image.nz);
            for (std::uint32_t z = 0; z < image.nz; ++z) {
                accumulator_table[z] = static_cast<std::uint8_t>(random(1, z) % (largest_k + 1U));
            }
            adaptive.accumulator_table = {accumulator_table.data(), accumulator_table.size()};
        }

        ccsds123::HybridParams &hybrid = encoding_.hybrid;
        hybrid.unary_length_limit = adaptive.unary_length_limit;
        hybrid.initial_count_exponent = adaptive.initial_count_exponent;
        hybrid.rescaling_counter_size = adaptive.rescaling_counter_size;
        initial_accumulators.resize(image.nz);
        const std::uint64_t limit = std::uint64_t{1} << (image.dynamic_range + count_exponent);
        for (std::uint32_t z = 0; z < image.nz; ++z) {
            const std::uint64_t noise = random(2, z);
            // zero, the largest value, a small one, or any
            const std::array<std::uint64_t, 4> choices = {
                0U, limit - 1U, (noise >> 8U) % 64U % limit, (noise >> 8U) % limit};
            initial_accumulators[z] = choices[noise % choices.size()];
        }
        hybrid.initial_accumulators = {initial_accumulators.data(), initial_accumulators.size()};

        ccsds123::BlockAdaptiveParams &block = encoding_.block_adaptive;
        block.block_size = static_cast<std::uint8_t>(8U << (header_.block % 4U));
        block.reference_sample_interval = static_cast<std::uint16_t>(1U + header_.interval % 4096U);
        block.restricted_code_options =
            (header_.coder_flags & 2U) != 0U && image.dynamic_range <= 4U;
    }

    void build_header_options() {
        namespace fmt = inputfmt::tools_roundtrip;
        const unsigned flags = header_.header_flags;
        const ccsds123::PredictorParams &values = predictor_->params;
        std::vector<ccsds123::BandParams> &bands = predictor_->bands;
        ccsds123::HeaderParams &h = header_params_;
        h.user_defined_data = header_.user;
        h.weight_exponent_offset_flag = (flags & fmt::kOffsetsFlag) != 0U;
        h.weight_exponent_offset_table_flag =
            h.weight_exponent_offset_flag && (flags & fmt::kOffsetsInHeader) != 0U;
        h.weight_init_table_flag =
            values.weight_init_method == ccsds123::WeightInitMethod::Custom &&
            (flags & fmt::kInitInHeader) != 0U;
        h.sample_representative_flag =
            values.representative_resolution > 0U && (flags & fmt::kNoRepresentativeSubpart) == 0U;
        h.band_varying_damping_flag =
            h.sample_representative_flag && (flags & fmt::kVaryingDamping) != 0U;
        h.damping_table_flag = h.band_varying_damping_flag && (flags & fmt::kDampingInHeader) != 0U;
        h.band_varying_offset_flag =
            h.sample_representative_flag && (flags & fmt::kVaryingOffset) != 0U;
        h.offset_table_flag =
            h.band_varying_offset_flag && (flags & fmt::kOffsetTableInHeader) != 0U;
        h.accumulator_init_table_flag =
            encoding_.coder == ccsds123::EntropyCoderType::SampleAdaptive &&
            !encoding_.sample_adaptive.use_accumulator_constant &&
            (flags & fmt::kAccumulatorInHeader) != 0U;
        // The band values must agree with what the flags declare.
        const std::uint8_t first_damping = bands[0].damping;
        const std::uint8_t first_offset = bands[0].offset;
        for (ccsds123::BandParams &band : bands) {
            if (!h.weight_exponent_offset_flag) {
                band.intra_band_offset = 0;
                band.inter_band_offset = {};
            }
            if (!h.band_varying_damping_flag) {
                band.damping = h.sample_representative_flag ? first_damping : std::uint8_t{0};
            }
            if (!h.band_varying_offset_flag) {
                band.offset = h.sample_representative_flag ? first_offset : std::uint8_t{0};
            }
        }
    }

    void build_tables() {
        const unsigned count = header_.tables < 250U ? header_.tables % 4U : 15U;
        tables_.resize(count);
        elements_.resize(count);
        for (unsigned i = 0; i < count; ++i) {
            build_table(i);
        }
        header_params_.supplementary_tables = {tables_.data(), tables_.size()};
    }

    void build_table(unsigned i) {
        ccsds123::SupplementaryTable &table = tables_[i];
        const std::uint64_t noise = random(3, i);
        table.type = static_cast<ccsds123::TableType>(noise % 3U);
        const auto purpose = static_cast<unsigned>((noise >> 4U) % 11U);
        table.purpose = static_cast<std::uint8_t>(purpose < 5U ? purpose : purpose + 5U);
        auto structure = static_cast<unsigned>((noise >> 8U) % 4U);
        // two-dimensional tables of the extreme sizes would make the case slow for nothing
        if (std::uint64_t{predictor_->image.nz} * predictor_->image.nx > 4096U && structure == 2U) {
            structure = 1U;
        }
        if (std::uint64_t{predictor_->image.ny} * predictor_->image.nx > 4096U && structure == 3U) {
            structure = 0U;
        }
        table.structure = static_cast<ccsds123::TableStructure>(structure);
        table.user_defined_data = static_cast<std::uint8_t>((noise >> 12U) % 16U);
        table.bit_depth = static_cast<std::uint8_t>(1U + (noise >> 16U) % 32U);
        table.significand_bit_depth = static_cast<std::uint8_t>(1U + (noise >> 24U) % 23U);
        table.exponent_bit_depth = static_cast<std::uint8_t>(2U + (noise >> 32U) % 7U);
        table.exponent_bias =
            static_cast<std::uint8_t>((noise >> 40U) % (1U << table.exponent_bit_depth));
        // only the depths that the type uses are in the header
        if (table.type == ccsds123::TableType::Float) {
            table.bit_depth = 1U;
        } else {
            table.significand_bit_depth = 1U;
            table.exponent_bit_depth = 2U;
            table.exponent_bias = 0U;
        }
        const std::uint64_t size =
            ccsds123::supplementary_element_count(predictor_->image, table.structure);
        const std::uint32_t largest =
            ccsds123::max_unsigned_of_width(ccsds123::supplementary_element_width(table));
        elements_[i].resize(static_cast<std::size_t>(size));
        for (std::size_t n = 0; n < elements_[i].size(); ++n) {
            elements_[i][n] = static_cast<std::uint32_t>(hash_of(noise, 4U, n, 0U)) & largest;
        }
        table.elements = {elements_[i].data(), elements_[i].size()};
    }

    void build_limits() {
        const ccsds123::FidelityParams &fidelity = predictor_->params.fidelity;
        if (!fidelity.periodic_update) {
            return;
        }
        const std::uint32_t periods =
            ((predictor_->image.ny - 1U) >> fidelity.update_period_exponent) + 1U;
        const auto fill = [&](ccsds123::SlotKind kind, const ccsds123::ErrorLimitParams &settings,
                              std::vector<std::uint16_t> &values) {
            const std::uint32_t per_period =
                settings.assignment == ccsds123::ErrorLimitAssignment::BandDependent
                    ? predictor_->image.nz
                    : 1U;
            for (std::uint32_t period = 0; period < periods; ++period) {
                for (std::uint32_t z = 0; z < per_period; ++z) {
                    values.push_back(
                        static_cast<std::uint16_t>(predictor_->periodic_limit(kind, period, z)));
                }
            }
        };
        if (ccsds123::uses_absolute_limits(fidelity.method)) {
            fill(ccsds123::SlotKind::AbsoluteErrorLimit, fidelity.absolute, absolute_limits);
        }
        if (ccsds123::uses_relative_limits(fidelity.method)) {
            fill(ccsds123::SlotKind::RelativeErrorLimit, fidelity.relative, relative_limits);
        }
    }

    void build_format() {
        format.layout = static_cast<ccsds123::SampleLayout>((header_.raw & 3U) % 3U);
        format.byte_order =
            (header_.raw & 4U) != 0U ? common::ByteOrder::Little : common::ByteOrder::Big;
        unsigned bytes = ccsds123::smallest_sample_bytes(predictor_->image.dynamic_range);
        for (unsigned i = 0; i < ((header_.raw >> 3U) & 3U) % 3U && bytes < 4U; ++i) {
            bytes *= 2U;
        }
        format.bytes_per_sample = static_cast<std::uint8_t>(bytes);
    }
};

} // namespace testing123::tools

#endif // CCSDS123X0B2_FUZZ_TOOLS_CASE_HPP
