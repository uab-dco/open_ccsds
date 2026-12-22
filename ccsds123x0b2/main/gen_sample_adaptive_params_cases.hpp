// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The hand-made cases of fuzz_sample_adaptive_params: every constraint that init checks, at and
// just past its limits. Tool code: the STL is used freely.
#ifndef CCSDS123X0B2_MAIN_GEN_SAMPLE_ADAPTIVE_PARAMS_CASES_HPP
#define CCSDS123X0B2_MAIN_GEN_SAMPLE_ADAPTIVE_PARAMS_CASES_HPP

#include "../fuzz/format_sample_adaptive_params.hpp"
#include "gen_support.hpp"

#include <algorithm>
#include <string>

namespace gen123::sample_adaptive {

namespace params_fmt = inputfmt::sample_adaptive_params;

/// Adds one parameter set. A set that two lists give is kept once, under its first name.
inline void add_params(gen::Inventory &inventory, const std::string &folder,
                       const std::string &description, const params_fmt::Input &in) {
    const std::vector<std::uint8_t> bytes = params_fmt::serialize(in);
    const bool known = std::ranges::any_of(inventory.cases(), [&folder,
                                                               &bytes](const gen::Case &c) {
        return c.harness == "fuzz_sample_adaptive_params" && c.folder == folder && c.bytes == bytes;
    });
    if (!known) {
        inventory.add("fuzz_sample_adaptive_params", folder, description, bytes);
    }
}

/// Adds the sets that differ from `base` in one setting, for each value given.
template <typename Member, std::size_t N>
void add_values(gen::Inventory &inventory, const std::string &folder, const std::string &name,
                const params_fmt::Input &base, Member params_fmt::Input::*member,
                const std::array<std::uint32_t, N> &values) {
    for (const std::uint32_t value : values) {
        params_fmt::Input in = base;
        in.*member = static_cast<Member>(value);
        add_params(inventory, folder, name + " " + gen::num(value), in);
    }
}

/// @return a valid set: 3 x 2 x 4, D = 16, BI order, lossless.
inline params_fmt::Input params_base() {
    params_fmt::Input in;
    in.nx = 3;
    in.ny = 2;
    in.nz = 4;
    return in;
}

/// The image dimensions and D.
inline void add_params_image_cases(gen::Inventory &inventory) {
    using Input = params_fmt::Input;
    const Input base = params_base();
    const std::array<std::uint32_t, 4> dimensions = {0U, 1U, 65536U, 65537U};
    add_values(inventory, "image", "NX", base, &Input::nx, dimensions);
    add_values(inventory, "image", "NY", base, &Input::ny, dimensions);
    add_values(inventory, "image", "NZ", base, &Input::nz, dimensions);
    Input small = base;
    small.da = 1;
    add_values(inventory, "image", "D", small, &Input::dynamic_range,
               std::array<std::uint32_t, 5>{1U, 2U, 31U, 32U, 33U});
}

/// The parameters of the coder.
inline void add_params_coder_cases(gen::Inventory &inventory) {
    using Input = params_fmt::Input;
    const Input base = params_base();
    add_values(inventory, "coder", "Umax", base, &Input::unary_limit,
               std::array<std::uint32_t, 4>{7U, 8U, 32U, 33U});
    add_values(
        inventory, "coder", "gamma0 (gamma* = 11)",
        [] {
            Input in = params_base();
            in.counter_size = 11;
            return in;
        }(),
        &Input::count_exponent, std::array<std::uint32_t, 4>{0U, 1U, 8U, 9U});
    add_values(inventory, "coder", "gamma* (gamma0 = 1)", base, &Input::counter_size,
               std::array<std::uint32_t, 4>{3U, 4U, 11U, 12U});
    Input eight = base;
    eight.count_exponent = 8;
    add_values(inventory, "coder", "gamma* (gamma0 = 8)", eight, &Input::counter_size,
               std::array<std::uint32_t, 3>{8U, 9U, 11U});
    add_values(inventory, "coder", "K (D = 16)", base, &Input::constant,
               std::array<std::uint32_t, 3>{0U, 14U, 15U});
    Input narrow = base;
    narrow.dynamic_range = 5;
    narrow.da = 1;
    add_values(inventory, "coder", "K (D = 5)", narrow, &Input::constant,
               std::array<std::uint32_t, 2>{3U, 4U});
    add_values(inventory, "coder", "sample order code", base, &Input::order,
               std::array<std::uint32_t, 3>{0U, 1U, 2U});

    // the table: its length, and a bad value in its last used element or in the others
    Input table = base;
    table.constant = 200; // ignored with a table
    table.table_value = 14;
    table.odd_value = 14;
    for (const std::uint32_t length : {0U, 1U, 2U}) {
        for (const std::uint32_t order : {0U, 1U}) {
            Input in = table;
            in.order = static_cast<std::uint8_t>(order);
            in.init_kind = static_cast<std::uint8_t>(1U | (length << 1U));
            add_params(inventory, "table",
                       std::string(order == 0U ? "BI" : "BSQ") + ", table length code " +
                           gen::num(length),
                       in);
        }
    }
    table.init_kind = 1;
    add_values(inventory, "table", "last value", table, &Input::odd_value,
               std::array<std::uint32_t, 2>{15U, 255U});
    add_values(inventory, "table", "other values", table, &Input::table_value,
               std::array<std::uint32_t, 2>{0U, 15U});
}

/// The fidelity settings that give the widths of the error limit values.
inline void add_params_fidelity_cases(gen::Inventory &inventory) {
    using Input = params_fmt::Input;
    Input base = params_base();
    base.method = 3;
    add_values(inventory, "fidelity", "method code", base, &Input::method,
               std::array<std::uint32_t, 6>{0U, 1U, 2U, 3U, 4U, 5U});
    for (const std::uint32_t periodic : {0U, 1U}) {
        Input in = base;
        in.periodic = static_cast<std::uint8_t>(periodic);
        const std::string mode = periodic != 0U ? ", periodic" : "";
        add_values(inventory, "fidelity", "DA" + mode, in, &Input::da,
                   std::array<std::uint32_t, 5>{0U, 1U, 15U, 16U, 17U});
        add_values(inventory, "fidelity", "DR" + mode, in, &Input::dr,
                   std::array<std::uint32_t, 4>{0U, 2U, 15U, 16U});
        add_values(inventory, "fidelity", "absolute assignment" + mode, in, &Input::absolute_kind,
                   std::array<std::uint32_t, 2>{1U, 2U});
        add_values(inventory, "fidelity", "relative assignment" + mode, in, &Input::relative_kind,
                   std::array<std::uint32_t, 2>{1U, 2U});
        add_values(inventory, "fidelity", "A*" + mode, in, &Input::constant_a,
                   std::array<std::uint32_t, 2>{255U, 256U});
        add_values(inventory, "fidelity", "R*" + mode, in, &Input::constant_r,
                   std::array<std::uint32_t, 2>{255U, 256U});
        add_values(inventory, "fidelity", "u" + mode, in, &Input::period,
                   std::array<std::uint32_t, 2>{9U, 10U});
    }
    Input lossless = params_base();
    lossless.periodic = 1;
    add_params(inventory, "fidelity", "periodic updating with lossless fidelity", lossless);
    Input sequential = base;
    sequential.periodic = 1;
    sequential.order = 1;
    add_params(inventory, "fidelity", "periodic updating with BSQ order", sequential);
}

/// The size of the state memory, one short, exact and one more.
inline void add_params_memory_cases(gen::Inventory &inventory) {
    for (const std::uint32_t change : {0U, 1U, 2U}) {
        for (const std::uint32_t order : {0U, 1U}) {
            for (const std::uint32_t nz : {1U, 5U, 65536U}) {
                params_fmt::Input in = params_base();
                in.nz = nz;
                in.order = static_cast<std::uint8_t>(order);
                in.init_kind = static_cast<std::uint8_t>(change << 3U);
                add_params(inventory, "memory",
                           std::string(order == 0U ? "BI" : "BSQ") + ", NZ = " + gen::num(nz) +
                               ", state size code " + gen::num(change),
                           in);
            }
        }
    }
}

inline void add_params_cases(gen::Inventory &inventory) {
    add_params_image_cases(inventory);
    add_params_coder_cases(inventory);
    add_params_fidelity_cases(inventory);
    add_params_memory_cases(inventory);
}

} // namespace gen123::sample_adaptive

#endif // CCSDS123X0B2_MAIN_GEN_SAMPLE_ADAPTIVE_PARAMS_CASES_HPP
