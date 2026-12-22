// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// What the harnesses of the library layer share: working memory of exactly the needed sizes
// filled with garbage, and the memory of the header tables. Test code: the STL is used freely.
#ifndef CCSDS123X0B2_FUZZ_TOOLS_SUPPORT_HPP
#define CCSDS123X0B2_FUZZ_TOOLS_SUPPORT_HPP

#include "test_support.hpp"

#include <ccsds123x0b2/ccsds123.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace testing123::tools {

/// Working memory of exactly the given sizes, so that the sanitizers see any access outside it,
/// filled with garbage, so that a read before a write changes the results.
struct Buffers {
    std::vector<ccsds123::Sample> representatives;
    std::vector<ccsds123::Sample> central_differences;
    std::vector<ccsds123::WeightVector> weights;
    std::vector<ccsds123::ErrorLimitPair> error_limits;
    std::vector<ccsds123::SampleAdaptiveBandState> sample_adaptive;
    std::vector<ccsds123::HybridEncoderState> hybrid_encoder;
    std::vector<std::uint64_t> hybrid_accumulators;
    std::vector<std::uint32_t> hybrid_values;

    explicit Buffers(const ccsds123::WorkspaceSizes &sizes)
        : representatives(sizes.representatives, 0x2AAAAAAAAAAAAALL),
          central_differences(sizes.central_differences, -0x1555555555555LL),
          weights(sizes.weights), error_limits(sizes.error_limits),
          sample_adaptive(
              sizes.sample_adaptive_states,
              ccsds123::SampleAdaptiveBandState{.accumulator = 0xAAAAAAAAU, .counter = 0x555U}),
          hybrid_encoder(sizes.hybrid_encoder_states),
          hybrid_accumulators(sizes.hybrid_accumulators, 0xAAAAAAAAAAAAULL),
          hybrid_values(sizes.hybrid_values, 0xAAAAAAAAU) {
        ccsds123::WeightVector garbage;
        garbage.directional.fill(0x155555);
        garbage.central.fill(-0x0AAAAA);
        weights.assign(sizes.weights, garbage);
        error_limits.assign(sizes.error_limits,
                            ccsds123::ErrorLimitPair{.absolute = 0xAAAA, .relative = 0x5555});
        for (ccsds123::HybridEncoderState &state : hybrid_encoder) {
            state.accumulator = 0x5555555555ULL;
            state.counter = 0x2AAU;
        }
    }

    [[nodiscard]] ccsds123::Workspace view() {
        return ccsds123::Workspace{.representatives = representatives,
                                   .central_differences = central_differences,
                                   .weights = weights,
                                   .error_limits = error_limits,
                                   .sample_adaptive_states = sample_adaptive,
                                   .hybrid_encoder_states = hybrid_encoder,
                                   .hybrid_accumulators = hybrid_accumulators,
                                   .hybrid_values = hybrid_values};
    }
};

/// The memory of the header tables, of exactly the sizes that the header asks for.
struct HeaderBuffers {
    std::vector<ccsds123::BandParams> bands;
    std::vector<std::uint8_t> accumulator_table;
    std::vector<ccsds123::SupplementaryTable> tables;
    std::vector<std::uint32_t> elements;

    HeaderBuffers(const ccsds123::HeaderSizes &sizes, const ccsds123::BandParams &band,
                  std::uint8_t accumulator)
        : bands(sizes.image.nz, band), accumulator_table(sizes.image.nz, accumulator),
          tables(sizes.supplementary_table_count),
          elements(static_cast<std::size_t>(sizes.supplementary_element_count), 0U) {}

    [[nodiscard]] ccsds123::HeaderMemory memory(const ccsds123::SideInformation &supplied) {
        return ccsds123::HeaderMemory{
            .bands = {bands.data(), bands.size()},
            .accumulator_table = {accumulator_table.data(), accumulator_table.size()},
            .tables = {tables.data(), tables.size()},
            .table_elements = {elements.data(), elements.size()},
            .supplied = supplied};
    }
};

} // namespace testing123::tools

#endif // CCSDS123X0B2_FUZZ_TOOLS_SUPPORT_HPP
