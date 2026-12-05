// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the POT of regions (core/pot_region.hpp). Input format: format_pot_region.hpp.
//
// Properties, for NZ from 1 to 40 sequences of 1 to 300 samples, every precision, 1 to 4 regions in
// sequence, both flip modes, 32-bit and 64-bit samples, signed and unsigned samples of 1 to 31
// bits:
//   - the side information (means, B, C and the flip of every operation) and every output sequence
//     R(z) of the core equal the reference (reference_pot.hpp), which composes the reference
//     structure, the exact training and the lifting of the text, and the output texts agree;
//   - the inverse (core and reference) returns the input exactly;
//   - the flips that a decoder derives from B and C and from the previous region (equation 81) are
//     the flips of the encoder;
//   - in the stable mode a flip changes between two consecutive regions only where both B are -1
//   and
//     the sign of C changes (the output texts show the flips; the hand cases give the sequences);
//   - range (G120.3 table 5-2, informative): every output sample of the reference fits as a signed
//     integer the number of bits that the table gives for n + U (the bit depth of the samples) and
//     Omega, for n + U up to 16.
//
// @req 4.5.5, 4.5.6, 4.5.7, 4.5.9, G120.3 5.2.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "format_pot_region.hpp"
#include "output_pot_region.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace {

using testing122x1::require;

/// @param[in] depth n + U, 1 to 16.
/// @param[in] omega 9 to 16.
/// @return the bits of table 5-2 of G120.3, typed from the table.
unsigned table_5_2(unsigned depth, unsigned omega) {
    static const unsigned rows[16][2] = {{4, 4},   {5, 7},   {7, 7},   {7, 8},   {8, 8},   {9, 9},
                                         {10, 10}, {11, 11}, {12, 12}, {13, 13}, {14, 14}, {15, 15},
                                         {16, 16}, {17, 17}, {18, 18}, {19, 19}};
    return omega == 9U ? rows[depth - 1U][0] : rows[depth - 1U][1];
}

/// The range property on the reference output.
///
/// @param[in] in the input.
void check_range(const inputfmt::pot::RegionInput &in) {
    if (in.literal || in.depth > 16) {
        return;
    }
    const testing122x1::RefStructure structure =
        testing122x1::reference_structure(static_cast<int>(in.bands));
    const std::vector<std::vector<testing122x1::Sequence>> samples =
        inputfmt::pot::region_samples(in);
    testing122x1::RefRegionInfo previous;
    const std::int64_t limit = testing122x1::pow2_i64(table_5_2(in.depth, in.omega) - 1U);
    for (unsigned r = 0; r < in.regions; ++r) {
        testing122x1::RefRegionInfo info;
        const std::vector<testing122x1::Sequence> outputs = testing122x1::reference_region_forward(
            structure, samples[r], in.omega, in.stable, r > 0 ? &previous : nullptr, info);
        for (const testing122x1::Sequence &sequence : outputs) {
            for (const std::int64_t value : sequence) {
                require(value >= -limit && value < limit);
            }
        }
        previous = info;
    }
}

/// What the forward and inverse transforms refuse, and that a refusal changes nothing.
void check_refusals() {
    using namespace ccsds122x1;
    for (const std::uint32_t bands : {1U, 3U}) {
        const testing122x1::PlanMemory memory(bands);
        std::vector<std::int32_t> data(static_cast<std::size_t>(bands) * 4U, 5);
        data[1] = 9;
        const std::vector<std::int32_t> original = data;
        std::vector<std::int64_t> means(bands, 0);
        std::vector<std::int32_t> b(bands, 1);
        std::vector<std::int32_t> c(bands, 0);
        std::vector<std::uint8_t> flip(bands, 0);
        const PotSideInfo info{.means = ArrayView<std::int64_t>(means.data(), means.size()),
                               .b = ArrayView<std::int32_t>(b.data(), b.size()),
                               .c = ArrayView<std::int32_t>(c.data(), c.size()),
                               .flip = ArrayView<std::uint8_t>(flip.data(), flip.size())};
        const ArrayView<std::int32_t> view(data.data(), data.size());
        for (const unsigned omega : {0U, 8U, 17U, 255U}) {
            require(pot_region_forward(memory.plan, view, 4, omega, FlipMode::Stable, nullptr,
                                       info) == Status::InvalidParameter);
            require(pot_region_inverse(memory.plan, view, 4, omega, info) ==
                    Status::InvalidParameter);
            require(data == original);
        }
        if (bands > 1U) {
            for (const std::int32_t bad_b : {0, 2, -2}) {
                info.b[0] = bad_b;
                require(pot_region_inverse(memory.plan, view, 4, 9, info) ==
                        Status::InvalidParameter);
                require(data == original);
            }
            info.b[0] = 1;
            for (const std::int32_t bad_c : {-129, 128, 1048576}) {
                info.c[1] = bad_c;
                require(pot_region_inverse(memory.plan, view, 4, 9, info) ==
                        Status::InvalidParameter);
                require(data == original);
            }
        }
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    require(testing122x1::region_output(input) == testing122x1::region_reference_output(input));
    check_range(inputfmt::pot::parse_region(input));
    check_refusals();
    return 0;
}
