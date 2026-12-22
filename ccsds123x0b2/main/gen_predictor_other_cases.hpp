// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The hand-made cases of fuzz_predictor_extreme and fuzz_sequence. Tool code: the STL is used
// freely.
#ifndef CCSDS123X0B2_MAIN_GEN_PREDICTOR_OTHER_CASES_HPP
#define CCSDS123X0B2_MAIN_GEN_PREDICTOR_OTHER_CASES_HPP

#include "../fuzz/format_predictor_extreme.hpp"
#include "../fuzz/format_sequence.hpp"
#include "gen_predictor_spec.hpp"
#include "gen_support.hpp"

#include <string>
#include <vector>

namespace gen123 {

/// One extreme case: which dimension takes its maximum, and the other two.
struct Extreme {
    unsigned which = 0;  ///< 0 NX, 1 NY, 2 NZ
    unsigned first = 1;  ///< the first other dimension, in the order NX, NY, NZ; 1 to 4
    unsigned second = 1; ///< the second one, 1 to 4
};

inline void add_extreme(gen::Inventory &inventory, const std::string &description,
                        const Extreme &shape, const Spec &spec) {
    namespace fmt = inputfmt::predictor_extreme;
    fmt::Input in;
    in.which = narrow<std::uint8_t>(shape.which);
    in.length = 65535;
    in.others = narrow<std::uint8_t>((shape.first - 1U) | ((shape.second - 1U) << 2U));
    in.rest.header = header_of(spec);
    in.rest.data = spec.data;
    std::vector<std::uint8_t> bytes = fmt::serialize(in);
    inputfmt::require(fmt::parse(bytes) == in);
    const testing123::Dimensions size = fmt::dimensions(in);
    const std::array<std::uint32_t, 3> got = {size.nx, size.ny, size.nz};
    inputfmt::require(got[shape.which] == 65536U);
    inputfmt::require(got[shape.which == 0U ? 1U : 0U] == shape.first);
    inputfmt::require(got[shape.which == 2U ? 1U : 2U] == shape.second);
    inventory.add("fuzz_predictor_extreme", "extreme", description, std::move(bytes));
}

/// @req 3.2.2 Each dimension at its maximum, with the others small.
inline void add_extreme_cases(gen::Inventory &inventory) {
    Spec s;
    add_extreme(inventory, "NX 65536, one frame, one band, full, wide neighbor", {0, 1, 1}, s);
    s.sum = LocalSumType::NarrowNeighbor;
    s.method = FidelityMethod::AbsoluteOnly;
    s.absolute = 3;
    add_extreme(inventory, "NX 65536, two frames, narrow neighbor, absolute limit", {0, 2, 1}, s);
    s.order = SampleOrder::BandSequential;
    s.bands = 1;
    add_extreme(inventory, "NX 65536, two bands, BSQ, narrow neighbor", {0, 1, 2}, s);

    Spec tall;
    tall.full = false;
    tall.sum = LocalSumType::WideColumn;
    add_extreme(inventory, "NY 65536, NX 1, one band, wide column", {1, 1, 1}, tall);
    tall.full = true;
    tall.sum = LocalSumType::WideNeighbor;
    tall.periodic = true;
    tall.method = FidelityMethod::RelativeOnly;
    tall.relative = 5;
    tall.limit_pattern = 1;
    tall.vmax = 9;
    tall.interval_log2 = 11;
    add_extreme(inventory, "NY 65536, NX 2, periodic relative limits with u 0", {1, 2, 1}, tall);
    Spec tall_sequential;
    tall_sequential.full = false;
    tall_sequential.sum = LocalSumType::NarrowColumn;
    tall_sequential.order = SampleOrder::BandSequential;
    tall_sequential.dynamic_range = 32;
    tall_sequential.is_signed = true;
    tall_sequential.data_pattern = 3;
    tall_sequential.omega = 19;
    add_extreme(inventory, "NY 65536, NX 1, two bands, BSQ, D 32 extremes", {1, 1, 2},
                tall_sequential);

    Spec deep;
    deep.full = false;
    deep.sum = LocalSumType::WideColumn;
    deep.bands = 15;
    deep.depth = 1;
    add_extreme(inventory, "NZ 65536, one pixel, P 15", {2, 1, 1}, deep);
    deep.full = true;
    deep.sum = LocalSumType::NarrowNeighbor;
    deep.bands = 3;
    deep.custom = true;
    deep.q = 8;
    deep.band_pattern = 1;
    add_extreme(inventory, "NZ 65536, NX 2, narrow neighbor, custom weights per band", {2, 2, 1},
                deep);
    Spec deep_sequential;
    deep_sequential.full = false;
    deep_sequential.sum = LocalSumType::NarrowColumn;
    deep_sequential.order = SampleOrder::BandSequential;
    deep_sequential.method = FidelityMethod::AbsoluteAndRelative;
    deep_sequential.absolute_dependent = true;
    deep_sequential.relative_dependent = true;
    deep_sequential.band_pattern = 1;
    add_extreme(inventory, "NZ 65536, NY 2, BSQ, band-dependent limits", {2, 1, 2},
                deep_sequential);
    Spec deep_periodic;
    deep_periodic.full = false;
    deep_periodic.sum = LocalSumType::WideColumn;
    deep_periodic.periodic = true;
    deep_periodic.method = FidelityMethod::AbsoluteAndRelative;
    deep_periodic.absolute_dependent = true;
    deep_periodic.relative_dependent = true;
    deep_periodic.limit_pattern = 1;
    add_extreme(inventory, "NZ 65536, periodic band-dependent limits of both kinds", {2, 1, 1},
                deep_periodic);
}

inline void add_sequence(gen::Inventory &inventory, const std::string &folder,
                         const std::string &description, const inputfmt::sequence::Input &in) {
    std::vector<std::uint8_t> bytes = inputfmt::sequence::serialize(in);
    inputfmt::require(inputfmt::sequence::parse(bytes) == in);
    inventory.add("fuzz_sequence", folder, description, std::move(bytes));
}

/// @req 5.4.2 Every order, sub-frame depth and kind of periodic limit.
inline void add_sequence_cases(gen::Inventory &inventory) {
    // header: nx, ny, nz codes, flags, M code, u code
    const std::vector<std::uint8_t> walk = {0x81, 0x7F, 0x7E, 0x05, 0x84, 0xFF, 0xFE, 0x01,
                                            0x00, 0x21, 0x20, 0xC1, 0x40, 0x7F, 0x7F, 0x7E};
    for (const unsigned depth : {0U, 1U, 2U, 6U}) {
        add_sequence(inventory, "orders", "NX 4, NY 3, NZ 7, BI with M " + gen::num(depth + 1U),
                     {{3, 2, 6, 0, static_cast<std::uint16_t>(depth), 0}, walk});
    }
    add_sequence(inventory, "orders", "NX 4, NY 3, NZ 7, BSQ", {{3, 2, 6, 1, 0, 0}, walk});
    add_sequence(inventory, "orders", "a single sample", {{0, 0, 0, 0, 0, 0}, walk});
    add_sequence(inventory, "orders", "a single sample, BSQ", {{0, 0, 0, 1, 0, 0}, walk});
    for (const unsigned kinds : {1U, 2U, 3U}) {
        for (const unsigned dependence : {0U, 1U, 2U, 3U}) {
            const auto flags = static_cast<std::uint8_t>(2U | (kinds << 2U) | (dependence << 4U));
            add_sequence(inventory, "periodic",
                         "periodic u 1, limit kinds " + gen::num(kinds) + ", dependence bits " +
                             gen::num(dependence) + ", M 3",
                         {{2, 4, 4, flags, 2, 1}, walk});
        }
    }
    add_sequence(inventory, "periodic", "u 0: limits before every frame",
                 {{1, 5, 3, 14, 3, 0}, walk});
    add_sequence(inventory, "periodic", "u 9, 700 frames", {{0, 255, 2, 62, 1, 9}, walk});
    add_sequence(inventory, "periodic", "periodic with no kind of limit: indices only",
                 {{2, 3, 2, 2, 0, 1}, walk});
    add_sequence(inventory, "periodic", "periodic flag with BSQ is ignored",
                 {{2, 3, 2, 15, 0, 1}, walk});
}

} // namespace gen123

#endif // CCSDS123X0B2_MAIN_GEN_PREDICTOR_OTHER_CASES_HPP
