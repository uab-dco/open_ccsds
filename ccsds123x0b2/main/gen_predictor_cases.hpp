// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The hand-made cases of the harnesses that share format_predictor.hpp, grouped by intent. Tool
// code: the STL is used freely.
#ifndef CCSDS123X0B2_MAIN_GEN_PREDICTOR_CASES_HPP
#define CCSDS123X0B2_MAIN_GEN_PREDICTOR_CASES_HPP

#include "gen_predictor_spec.hpp"
#include "gen_support.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace gen123 {

/// Adds a case to the harnesses that share the format: every case goes to the differential
/// harness, which reaches all the calculations; the round trip and the decompression harnesses get
/// the folders that matter for what they check (the pipeline in every order; the ranges of the
/// mapped indices).
inline void add(gen::Inventory &inventory, const std::string &folder,
                const std::string &description, const Spec &spec) {
    const std::vector<std::uint8_t> bytes = bytes_of(spec);
    inventory.add("fuzz_predictor_reference", folder, description, bytes);
    if (folder == "local_sums" || folder == "edges" || folder == "periodic") {
        inventory.add("fuzz_predictor_roundtrip", folder, description, bytes);
    }
    if (folder == "fidelity" || folder == "periodic" || folder == "representative") {
        inventory.add("fuzz_predictor_decode", folder, description, bytes);
    }
}

inline const char *name_of(LocalSumType sum) {
    const std::array<const char *, 4> names = {"wide neighbor", "narrow neighbor", "wide column",
                                               "narrow column"};
    return names[static_cast<unsigned>(sum)];
}

inline const char *name_of(FidelityMethod method) {
    const std::array<const char *, 4> names = {"lossless", "absolute", "relative",
                                               "absolute and relative"};
    return names[static_cast<unsigned>(method)];
}

/// Local sum types (4.4) with both prediction modes and the three kinds of order.
inline void add_local_sum_cases(gen::Inventory &inventory) {
    for (unsigned sum = 0; sum < 4U; ++sum) {
        for (const bool full : {true, false}) {
            for (const unsigned order : {0U, 1U, 2U}) {
                Spec s;
                s.sum = static_cast<LocalSumType>(sum);
                s.full = full;
                s.order = order == 2U ? SampleOrder::BandSequential : SampleOrder::BandInterleaved;
                s.depth = order == 1U ? s.nz : 1U;
                s.seed = 10U * sum + 2U * order + (full ? 1U : 0U);
                const char *named = order == 0U ? "BIL" : (order == 1U ? "BIP" : "BSQ");
                add(inventory, "local_sums",
                    std::string(name_of(s.sum)) + ", " + (full ? "full" : "reduced") + ", " + named,
                    s);
            }
        }
    }
}

/// Degenerate and edge shapes (3.2.2, 4.3.1, 4.4.1).
inline void add_edge_cases(gen::Inventory &inventory) {
    for (const std::uint32_t nz : {1U, 2U, 5U}) {
        for (const std::uint32_t ny : {1U, 2U, 3U}) {
            for (const LocalSumType sum : {LocalSumType::WideColumn, LocalSumType::NarrowColumn}) {
                Spec s;
                s.nx = 1;
                s.ny = ny;
                s.nz = nz;
                s.full = false;
                s.sum = sum;
                s.bands = 2;
                s.data_pattern = 2;
                s.seed = 100U + 10U * nz + ny;
                add(inventory, "edges",
                    "NX 1, NY " + gen::num(ny) + ", NZ " + gen::num(nz) + ", " + name_of(sum), s);
            }
        }
    }
    for (const std::uint32_t nx : {2U, 3U}) {
        for (unsigned sum = 0; sum < 4U; ++sum) {
            for (const SampleOrder order :
                 {SampleOrder::BandInterleaved, SampleOrder::BandSequential}) {
                Spec s;
                s.nx = nx;
                s.ny = 4;
                s.nz = 4;
                s.depth = order == SampleOrder::BandInterleaved ? 3U : 1U;
                s.order = order;
                s.sum = static_cast<LocalSumType>(sum);
                s.data_pattern = 2;
                s.seed = 200U + sum;
                add(inventory, "edges",
                    "NX " + gen::num(nx) + ", " + name_of(s.sum) + ", " +
                        (order == SampleOrder::BandSequential ? "BSQ" : "BI depth 3"),
                    s);
            }
        }
    }
    for (const std::uint32_t ny : {1U, 2U}) {
        Spec s;
        s.nx = 16;
        s.ny = ny;
        s.nz = 1;
        s.seed = 300U + ny;
        add(inventory, "edges", "one band, NY " + gen::num(ny), s);
    }
    Spec one;
    one.nx = 1;
    one.ny = 1;
    one.nz = 1;
    one.full = false;
    one.sum = LocalSumType::WideColumn;
    add(inventory, "edges", "a single sample", one);
}

/// The number of prediction bands (4.2) against the ring of central differences.
inline void add_band_cases(gen::Inventory &inventory) {
    for (const unsigned p : {0U, 1U, 2U, 3U, 4U, 7U, 8U, 14U, 15U}) {
        for (const unsigned order : {0U, 1U, 2U}) {
            Spec s;
            s.nx = 4;
            s.ny = 5;
            s.nz = 20;
            s.bands = p;
            s.order = order == 2U ? SampleOrder::BandSequential : SampleOrder::BandInterleaved;
            s.depth = order == 1U ? 7U : 1U;
            s.full = p % 2U == 0U;
            s.sum = order == 1U ? LocalSumType::NarrowNeighbor : LocalSumType::WideNeighbor;
            s.data_pattern = 1;
            s.seed = 400U + p;
            add(inventory, "bands",
                "P " + gen::num(p) + ", NZ 20, " +
                    (order == 2U ? "BSQ" : (order == 1U ? "BI depth 7" : "BIL")),
                s);
        }
    }
}

/// Dynamic range (3.3), both sample types, with data at the ends of the range, and register
/// sizes small enough to wrap (4.7.2).
inline void add_dynamic_range_cases(gen::Inventory &inventory) {
    for (const unsigned d : {2U, 3U, 4U, 8U, 15U, 16U, 17U, 24U, 31U, 32U}) {
        for (const bool is_signed : {false, true}) {
            for (const unsigned pattern : {1U, 2U, 3U}) {
                Spec s;
                s.dynamic_range = d;
                s.is_signed = is_signed;
                s.data_pattern = pattern;
                s.omega = pattern == 3U ? 19U : 4U + d % 16U;
                s.vmin = -6;
                s.vmax = pattern == 3U ? -6 : 9;
                s.da = std::min(d - 1U, 3U);
                s.dr = std::min(d - 1U, 3U);
                s.seed = 500U + d;
                add(inventory, "dynamic_range",
                    "D " + gen::num(d) + (is_signed ? " signed" : " unsigned") + ", data pattern " +
                        gen::num(pattern) + ", smallest register",
                    s);
                if (pattern == 3U) {
                    s.register_size = 64;
                    add(inventory, "dynamic_range",
                        "D " + gen::num(d) + (is_signed ? " signed" : " unsigned") +
                            ", extremes, 64-bit register",
                        s);
                }
            }
        }
    }
}

/// Fidelity control (4.8.2) at the ends of the ranges of the limits.
inline void add_fidelity_cases(gen::Inventory &inventory) {
    for (unsigned method = 0; method < 4U; ++method) {
        for (const unsigned d : {2U, 8U, 16U, 32U}) {
            const unsigned deepest = std::min(d - 1U, 16U);
            const unsigned largest = (1U << deepest) - 1U;
            std::vector<unsigned> limits = {0U};
            if (method != 0U) { // lossless ignores the limits
                limits.push_back(1U);
                if (largest > 1U) {
                    limits.push_back(largest);
                }
            }
            for (const unsigned limit : limits) {
                Spec s;
                s.method = static_cast<FidelityMethod>(method);
                s.dynamic_range = d;
                s.is_signed = limit == 1U;
                s.da = deepest;
                s.dr = deepest;
                s.absolute = limit;
                s.relative = limit;
                s.data_pattern = limit == largest ? 2U : 1U;
                s.seed = 600U + method * 100U + d;
                add(inventory, "fidelity",
                    std::string(name_of(s.method)) + ", D " + gen::num(d) +
                        ", band-independent limit " + gen::num(limit),
                    s);
            }
        }
    }
    for (unsigned method = 1; method < 4U; ++method) {
        for (const unsigned dependence : {0U, 1U, 2U, 3U}) {
            Spec s;
            s.method = static_cast<FidelityMethod>(method);
            s.absolute_dependent = (dependence & 1U) != 0U;
            s.relative_dependent = (dependence & 2U) != 0U;
            s.band_pattern = 1;
            s.dr = 11;
            s.relative = 100;
            s.absolute = 3;
            s.seed = 700U + method * 10U + dependence;
            add(inventory, "fidelity",
                std::string(name_of(s.method)) + ", dependence bits " + gen::num(dependence) +
                    ", random values per band",
                s);
        }
    }
}

/// Periodic error limit updating (4.8.2.4) and its place in the sequence (5.4.2.2).
inline void add_periodic_cases(gen::Inventory &inventory) {
    for (const unsigned u : {0U, 1U, 3U, 9U}) {
        for (const std::uint32_t depth : {1U, 3U, 5U}) {
            for (unsigned method = 1; method < 4U; ++method) {
                Spec s;
                s.periodic = true;
                s.period = u;
                s.ny = 20;
                s.depth = depth;
                s.method = static_cast<FidelityMethod>(method);
                s.absolute_dependent = (u + depth) % 2U == 0U;
                s.relative_dependent = (u + method) % 2U == 0U;
                s.limit_pattern = (u + depth + method) % 3U;
                s.absolute = 2;
                s.relative = 5;
                s.seed = 800U + 10U * u + depth;
                add(inventory, "periodic",
                    "u " + gen::num(u) + ", M " + gen::num(depth) + ", " + name_of(s.method) +
                        ", limit pattern " + gen::num(s.limit_pattern),
                    s);
            }
        }
    }
    Spec s;
    s.periodic = true;
    s.period = 9;
    s.nx = 2;
    s.ny = 535; // more than two update periods of 256 or more frames
    s.nz = 2;
    s.method = FidelityMethod::AbsoluteOnly;
    s.limit_pattern = 1;
    add(inventory, "periodic", "u 9 across two update periods", s);
}

/// Sample representatives (4.9): resolution, damping and offset.
inline void add_representative_cases(gen::Inventory &inventory) {
    for (unsigned theta = 0; theta <= 4U; ++theta) {
        const unsigned top = (1U << theta) - 1U;
        for (const unsigned which : {0U, 1U, 2U, 3U}) {
            Spec s;
            s.theta = theta;
            s.damping = (which & 1U) != 0U ? top : 0U;
            s.method = FidelityMethod::AbsoluteOnly;
            s.offset = (which & 2U) != 0U ? top : 0U;
            s.da = 8;
            s.absolute = 40;
            s.omega = theta == 4U ? 4U : 12U;
            s.data_pattern = 2;
            s.is_signed = (which & 1U) != 0U;
            s.seed = 900U + 10U * theta + which;
            add(inventory, "representative",
                "Theta " + gen::num(theta) + ", damping " + gen::num(s.damping) + ", offset " +
                    gen::num(s.offset),
                s);
        }
        Spec lossless;
        lossless.theta = theta;
        lossless.damping = top;
        lossless.data_pattern = 3;
        lossless.seed = 950U + theta;
        add(inventory, "representative",
            "lossless with damping " + gen::num(top) + ", Theta " + gen::num(theta), lossless);
        Spec random = lossless;
        random.method = FidelityMethod::RelativeOnly;
        random.relative = 7;
        random.band_pattern = 2;
        random.data_pattern = 2;
        add(inventory, "representative",
            "relative limits, extreme values per band, Theta " + gen::num(theta), random);
    }
}

/// Weights (4.6 and 4.10): resolution, initialization, adaptation speed, offsets and clipping.
inline void add_weight_cases(gen::Inventory &inventory) {
    for (const unsigned omega : {4U, 13U, 19U}) {
        for (const unsigned q : {3U, omega + 2U, omega + 3U}) {
            const int half = 1 << (q - 1U);
            for (const int component : {-half, 0, half - 1}) {
                Spec s;
                s.omega = omega;
                s.custom = true;
                s.q = q;
                s.weight_init = component;
                s.seed = 1000U + omega + q;
                add(inventory, "weights",
                    "custom initialization, Omega " + gen::num(omega) + ", Q " + gen::num(q) +
                        ", every component " + std::to_string(component),
                    s);
            }
        }
        Spec s;
        s.omega = omega;
        s.bands = 15;
        s.nz = 18;
        s.nx = 3;
        s.seed = 1100U + omega;
        add(inventory, "weights", "default initialization, P 15, Omega " + gen::num(omega), s);
    }
    for (const int speed : {-6, 9}) {
        for (const int offset : {-6, 5}) {
            for (const unsigned pattern : {2U, 3U}) {
                Spec s;
                s.vmin = speed;
                s.vmax = speed;
                s.weight_offset = offset;
                s.data_pattern = pattern;
                s.dynamic_range = pattern == 2U ? 2U : 32U;
                s.da = pattern == 2U ? 1U : 4U;
                s.dr = s.da;
                s.omega = pattern == 2U ? 19U : 4U;
                s.seed = 1200U;
                add(inventory, "weights",
                    "vmin = vmax = " + std::to_string(speed) + ", offsets " +
                        std::to_string(offset) + ", D " + gen::num(s.dynamic_range) +
                        ", data pattern " + gen::num(pattern),
                    s);
            }
        }
    }
    for (const unsigned interval : {4U, 6U, 11U}) {
        Spec s;
        s.nx = 4;
        s.ny = 295; // long enough for rho to go from vmin to vmax with tinc = 16
        s.nz = 3;
        s.interval_log2 = interval;
        s.vmin = -6;
        s.vmax = 9;
        s.seed = 1300U + interval;
        add(inventory, "weights", "rho from vmin to vmax, log2 tinc " + gen::num(interval), s);
    }
    for (const unsigned p : {0U, 2U, 15U}) {
        Spec reduced;
        reduced.full = false;
        reduced.sum = LocalSumType::NarrowColumn;
        reduced.custom = true;
        reduced.q = 9;
        reduced.weight_init = 37;
        reduced.bands = p;
        add(inventory, "weights", "custom initialization, reduced mode, P " + gen::num(p), reduced);
    }
    Spec offsets;
    offsets.band_pattern = 1;
    offsets.custom = true;
    offsets.q = 10;
    offsets.bands = 15;
    offsets.nz = 18;
    offsets.nx = 3;
    add(inventory, "weights", "random offsets and custom components in every band", offsets);
}

/// Samples given byte by byte in the tail.
inline void add_explicit_cases(gen::Inventory &inventory) {
    Spec ramp;
    ramp.data_pattern = 0;
    ramp.dynamic_range = 8;
    for (unsigned i = 0; i < 240U; ++i) {
        ramp.data.push_back(static_cast<std::uint8_t>(i));
    }
    add(inventory, "explicit", "D 8, bytes 0 to 239 as the samples", ramp);
    Spec constant;
    constant.data_pattern = 4;
    constant.data = {0xFF, 0xFF};
    constant.dynamic_range = 16;
    add(inventory, "explicit", "D 16, constant image at smax", constant);
    constant.is_signed = true;
    constant.data = {0x00, 0x80};
    add(inventory, "explicit", "D 16 signed, constant image at smin", constant);
    Spec spikes = constant;
    spikes.data_pattern = 5;
    spikes.method = FidelityMethod::AbsoluteOnly;
    spikes.absolute = 2;
    add(inventory, "explicit", "constant with random spikes, absolute limit 2", spikes);
    Spec checker;
    checker.data_pattern = 0;
    checker.dynamic_range = 8;
    checker.data = {0x00, 0xFF, 0x00, 0xFF, 0x00, 0xFF, 0x00, 0xFF, 0xFF};
    add(inventory, "explicit", "D 8, alternating 0 and 255", checker);
    Spec empty;
    empty.data_pattern = 0;
    add(inventory, "explicit", "empty tail: every sample 0", empty);
}

/// Cases of the decompression harness alone: what the data pattern produces is read as mapped
/// indices, so these choose how many of them the predictor has to refuse.
inline void add_decompression_cases(gen::Inventory &inventory) {
    for (const unsigned d : {2U, 8U, 16U, 32U}) {
        for (const unsigned pattern : {1U, 2U, 3U}) {
            for (const FidelityMethod method :
                 {FidelityMethod::Lossless, FidelityMethod::AbsoluteOnly}) {
                Spec s;
                s.dynamic_range = d;
                s.data_pattern = pattern;
                s.method = method;
                s.da = 1;
                s.dr = 1;
                s.absolute = 1;
                s.is_signed = pattern == 2U;
                s.seed = 1400U + d + pattern;
                inventory.add("fuzz_predictor_decode", "mapped_indices",
                              "D " + gen::num(d) + ", " + name_of(method) + ", index pattern " +
                                  gen::num(pattern),
                              bytes_of(s));
            }
        }
    }
    Spec bytes;
    bytes.dynamic_range = 8;
    bytes.data_pattern = 0;
    for (unsigned i = 0; i < 240U; ++i) {
        bytes.data.push_back(static_cast<std::uint8_t>(255U - i));
    }
    inventory.add("fuzz_predictor_decode", "mapped_indices",
                  "D 8, bytes 255 down to 16 as the mapped indices", bytes_of(bytes));
}

/// Parameters that the reduced builds of the harnesses accept (config.hpp): lossless only,
/// reduced mode only, P at most 3, and all three at once, each with orders, custom weights and,
/// where the build allows it, periodic limits of both kinds.
inline void add_configuration_cases(gen::Inventory &inventory) {
    for (const unsigned variant : {0U, 1U, 2U, 3U, 4U, 5U}) {
        for (const unsigned build : {0U, 1U, 2U, 3U}) {
            Spec s;
            s.bands = build == 3U ? 0U : (build == 2U ? 3U - variant % 3U : 5U);
            s.full = build == 1U || build == 3U ? false : variant % 2U == 0U;
            s.sum = static_cast<LocalSumType>(variant % 4U);
            s.order = variant >= 4U ? SampleOrder::BandSequential : SampleOrder::BandInterleaved;
            s.depth = variant % 2U == 0U ? 1U : s.nz;
            s.custom = variant % 3U == 1U;
            s.q = 6;
            s.weight_init = -3;
            s.weight_offset = 2;
            const bool lossless = build == 0U || build == 3U;
            if (!lossless && variant != 0U) {
                s.method = static_cast<FidelityMethod>(1U + variant % 3U);
                s.absolute_dependent = variant % 2U != 0U;
                s.relative_dependent = variant % 3U != 0U;
                s.band_pattern = variant % 2U;
                s.absolute = 2;
                s.relative = 6;
                s.periodic = variant == 2U || variant == 3U;
                s.period = 1;
                s.limit_pattern = 1;
                s.theta = 2;
                s.damping = s.band_pattern == 0U ? 1U : 0U;
                s.offset = s.band_pattern == 0U ? 3U : 0U;
            }
            s.data_pattern = 2U - variant % 2U;
            s.seed = 1500U + 10U * build + variant;
            const std::array<const char *, 4> names = {"lossless only", "reduced mode only",
                                                       "P at most 3", "smallest"};
            add(inventory, "configurations",
                std::string("for the build with ") + names[build] + ", variant " +
                    gen::num(variant),
                s);
        }
    }
}

inline void add_predictor_cases(gen::Inventory &inventory) {
    add_configuration_cases(inventory);
    add_decompression_cases(inventory);
    add_local_sum_cases(inventory);
    add_edge_cases(inventory);
    add_band_cases(inventory);
    add_dynamic_range_cases(inventory);
    add_fidelity_cases(inventory);
    add_periodic_cases(inventory);
    add_representative_cases(inventory);
    add_weight_cases(inventory);
    add_explicit_cases(inventory);
}

} // namespace gen123

#endif // CCSDS123X0B2_MAIN_GEN_PREDICTOR_CASES_HPP
