// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The hand-made cases of the harnesses that share format_sample_adaptive.hpp (round trip,
// reference, decoding and extreme sizes), grouped by intent. Tool code: the STL is used freely.
#ifndef CCSDS123X0B2_MAIN_GEN_SAMPLE_ADAPTIVE_CASES_HPP
#define CCSDS123X0B2_MAIN_GEN_SAMPLE_ADAPTIVE_CASES_HPP

#include "../fuzz/format_sample_adaptive.hpp"
#include "../fuzz/format_sample_adaptive_extreme.hpp"
#include "../fuzz/sample_adaptive_case.hpp"
#include "../fuzz/sample_adaptive_reference.hpp"
#include "gen_support.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace gen123::sample_adaptive {

namespace fmt = inputfmt::sample_adaptive;

/// The parameters of a case, with their real values. Constraints between them are the business of
/// whoever fills it: input_of checks that the harness reads back what was asked for.
struct Spec {
    std::uint32_t nx = 8;
    std::uint32_t ny = 6;
    std::uint32_t nz = 3;
    unsigned d = 16;
    bool sequential = false;
    std::uint32_t depth = 1;
    unsigned method = 0; ///< fidelity method code
    bool periodic = false;
    unsigned u = 0;
    unsigned da = 1;
    unsigned dr = 1;
    bool absolute_per_band = false;
    bool relative_per_band = false;
    unsigned unary_limit = 18;
    unsigned gamma0 = 1;
    unsigned gamma_star = 6;
    unsigned constant = 0; ///< K; a table is built around it when `table` is set
    bool table = false;
    unsigned table_pattern = 0;
    unsigned data_pattern = 6;
    unsigned limit_pattern = 1;
    unsigned word_size = 1;
    std::uint32_t seed = 1;
    std::vector<std::uint8_t> data;
};

/// @return the harness input that stands for a spec.
inline fmt::Input input_of(const Spec &s) {
    fmt::Input in;
    fmt::Header &h = in.header;
    const auto byte = [](std::uint64_t value) {
        inputfmt::require(value <= 255U);
        return static_cast<std::uint8_t>(value);
    };
    h.nx = byte(s.nx - 1U);
    h.ny = byte(s.ny <= 24U ? s.ny - 1U : 200U + (s.ny - 25U) / 10U);
    h.nz = byte(s.nz - 1U);
    h.dynamic_range = byte(s.d - 2U);
    unsigned flags = s.method << fmt::kMethodShift;
    flags |= s.sequential ? fmt::kSequential : 0U;
    flags |= s.periodic ? fmt::kPeriodic : 0U;
    flags |= s.absolute_per_band ? fmt::kAbsolutePerBand : 0U;
    flags |= s.relative_per_band ? fmt::kRelativePerBand : 0U;
    flags |= s.table ? fmt::kTable : 0U;
    h.flags = byte(flags);
    h.depth = byte(s.depth - 1U);
    h.period = byte(s.u);
    h.da = byte(s.da - 1U);
    h.dr = byte(s.dr - 1U);
    h.unary_limit = byte(s.unary_limit - 8U);
    h.count_exponent = byte(s.gamma0 - 1U);
    h.counter_size = byte(s.gamma_star - std::max(4U, s.gamma0 + 1U));
    h.constant = byte(s.constant);
    h.table_pattern = byte(s.table_pattern);
    h.data_pattern = byte(s.data_pattern);
    h.limit_pattern = byte(s.limit_pattern);
    h.word_size = byte(s.word_size - 1U);
    h.seed = s.seed;
    in.data = s.data;

    const testing123::SaDimensions dimensions = testing123::sa_dimensions_of(h);
    inputfmt::require(dimensions.nx == s.nx && dimensions.ny == s.ny && dimensions.nz == s.nz);
    const testing123::SampleAdaptiveCase read(in, dimensions, false);
    const ccsds123::SampleAdaptiveParams &coder = read.encoding.sample_adaptive;
    inputfmt::require(read.image.dynamic_range == s.d && coder.unary_length_limit == s.unary_limit);
    inputfmt::require(coder.initial_count_exponent == s.gamma0 &&
                      coder.rescaling_counter_size == s.gamma_star);
    inputfmt::require(coder.accumulator_constant == s.constant &&
                      coder.use_accumulator_constant != s.table);
    inputfmt::require((read.encoding.order == ccsds123::SampleOrder::BandSequential) ==
                      s.sequential);
    inputfmt::require(read.encoding.interleaving_depth == s.depth);
    inputfmt::require(read.fidelity.periodic_update == s.periodic);
    inputfmt::require(!s.periodic || (read.fidelity.absolute.bit_depth == s.da &&
                                      read.fidelity.relative.bit_depth == s.dr &&
                                      read.fidelity.update_period_exponent == s.u));
    return in;
}

/// @return the largest accumulator initialization value for D (5.4.3.2.3.3).
inline unsigned largest_init(unsigned d) { return std::min(d - 2U, 14U); }

/// A case for the round trip and the reference harnesses.
inline void add(gen::Inventory &inventory, const std::string &folder,
                const std::string &description, const Spec &spec) {
    const std::vector<std::uint8_t> bytes = fmt::serialize(input_of(spec));
    inventory.add("fuzz_sample_adaptive_roundtrip", folder, description, bytes);
    inventory.add("fuzz_sample_adaptive_reference", folder, description, bytes);
}

/// Every kind of dynamic range, with values at the boundaries of the codewords in force.
inline void add_dynamic_range_cases(gen::Inventory &inventory) {
    for (const unsigned d : {2U, 3U, 4U, 8U, 9U, 15U, 16U, 17U, 24U, 29U, 30U, 31U, 32U}) {
        Spec s;
        s.nx = 16;
        s.ny = 24;
        s.nz = 2;
        s.d = d;
        s.constant = largest_init(d) / 2U;
        s.data_pattern = 7;
        s.seed = 100U + d;
        add(inventory, "dynamic_range",
            "D = " + gen::num(d) + ", values next to the codeword boundaries", s);
    }
}

/// Accumulator initialization: both branches of equation (59) and the tables.
inline void add_initialization_cases(gen::Inventory &inventory) {
    const std::vector<std::pair<unsigned, unsigned>> pairs = {
        {2U, 0U},  {3U, 1U},  {16U, 0U}, {16U, 14U}, {17U, 13U}, {17U, 14U}, {24U, 6U},
        {24U, 7U}, {30U, 0U}, {30U, 1U}, {30U, 14U}, {31U, 0U},  {32U, 0U},  {32U, 14U}};
    for (const auto &[d, k] : pairs) {
        Spec s;
        s.d = d;
        s.constant = k;
        s.seed = 200U + 20U * d + k;
        add(inventory, "accumulator_init", "D = " + gen::num(d) + ", K = " + gen::num(k), s);
    }
    for (const unsigned d : {2U, 12U, 16U, 32U}) {
        for (const unsigned pattern : {1U, 2U}) {
            Spec s;
            s.nz = 8;
            s.d = d;
            s.table = true;
            s.table_pattern = pattern;
            s.seed = 600U + 2U * d + pattern;
            add(inventory, "accumulator_init",
                "D = " + gen::num(d) +
                    (pattern == 1U ? ", random table" : ", table of 0 and the largest value"),
                s);
        }
    }
}

/// The unary length limit at both ends of its range.
inline void add_unary_limit_cases(gen::Inventory &inventory) {
    for (const unsigned limit : {8U, 9U, 31U, 32U}) {
        for (const unsigned d : {2U, 8U, 16U, 32U}) {
            Spec s;
            s.nx = 16;
            s.ny = 20;
            s.nz = 2;
            s.d = d;
            s.unary_limit = limit;
            s.gamma_star = 4;
            s.data_pattern = 7;
            s.seed = 700U + 40U * limit + d;
            add(inventory, "unary_limit", "Umax = " + gen::num(limit) + ", D = " + gen::num(d), s);
        }
    }
}

/// The initial count exponent and the rescaling counter size, with bands long enough to rescale.
inline void add_counter_cases(gen::Inventory &inventory) {
    const std::vector<std::pair<unsigned, unsigned>> pairs = {
        {1U, 4U}, {3U, 4U}, {4U, 5U}, {1U, 9U}, {8U, 9U}, {8U, 11U}, {1U, 11U}};
    for (const auto &[gamma0, gamma_star] : pairs) {
        Spec s;
        s.nx = 16;
        s.ny = 275; // 4400 samples: even a counter of 11 bits is rescaled twice
        s.nz = 2;
        s.depth = 2;
        s.gamma0 = gamma0;
        s.gamma_star = gamma_star;
        s.constant = 7;
        s.seed = 800U + 20U * gamma0 + gamma_star;
        add(inventory, "counter",
            "gamma0 = " + gen::num(gamma0) + ", gamma* = " + gen::num(gamma_star), s);
    }
}

/// The accumulator at the top and at the bottom of its range.
inline void add_accumulator_range_cases(gen::Inventory &inventory) {
    Spec s;
    s.nx = 16;
    s.ny = 275;
    s.nz = 1;
    s.d = 32;
    s.gamma0 = 8;
    s.gamma_star = 11;
    s.constant = 14;
    s.data_pattern = 4;
    s.data = {0xFF, 0xFF, 0xFF, 0xFF};
    add(inventory, "accumulator_range",
        "D = 32, gamma* = 11, every value 2^32 - 1: the largest accumulator", s);
    s.data = {0x00};
    add(inventory, "accumulator_range", "D = 32, gamma* = 11, every value 0 after K = 14", s);
    s.d = 2;
    s.constant = 0;
    s.data = {0x03};
    add(inventory, "accumulator_range", "D = 2, every value 3: k stays 0", s);
    s.d = 32;
    s.gamma0 = 1;
    s.gamma_star = 4;
    s.constant = 0;
    s.data_pattern = 3;
    s.data.clear();
    add(inventory, "accumulator_range", "D = 32, gamma* = 4, only 0 and 2^32 - 1", s);
}

/// Every data pattern.
inline void add_data_cases(gen::Inventory &inventory) {
    for (unsigned pattern = 0; pattern < 8U; ++pattern) {
        Spec s;
        s.nx = 12;
        s.ny = 12;
        s.data_pattern = pattern;
        s.constant = 3;
        s.seed = 900U + pattern;
        s.data = {0x00, 0x07, 0x00, 0x00, 0x12, 0x34, 0xFF, 0xFF, 0x00, 0x01, 0x01};
        add(inventory, "data_patterns", "D = 16, data pattern " + gen::num(pattern), s);
    }
}

/// The sample orders of 5.4.2 and degenerate shapes.
inline void add_order_cases(gen::Inventory &inventory) {
    for (const std::uint32_t depth : {1U, 2U, 3U, 6U, 7U}) {
        Spec s;
        s.nz = 7;
        s.depth = depth;
        s.seed = 1000U + depth;
        add(inventory, "orders", "BI, NZ = 7, M = " + gen::num(depth), s);
    }
    Spec sequential;
    sequential.nz = 7;
    sequential.sequential = true;
    sequential.table = true;
    sequential.table_pattern = 1;
    sequential.constant = 5;
    sequential.seed = 1100;
    add(inventory, "orders", "BSQ, NZ = 7, one statistics state, random table", sequential);

    const std::vector<std::vector<std::uint32_t>> shapes = {
        {1, 1, 1}, {1, 1, 8}, {1, 24, 1}, {16, 1, 1}, {1, 2, 2}, {2, 1, 2}, {16, 24, 8}};
    for (const std::vector<std::uint32_t> &shape : shapes) {
        for (const bool bsq : {false, true}) {
            Spec s;
            s.nx = shape[0];
            s.ny = shape[1];
            s.nz = shape[2];
            s.sequential = bsq;
            s.d = 12;
            s.seed = 1200U + 100U * s.nx + 10U * s.ny + s.nz;
            add(inventory, "shapes",
                gen::num(s.nx) + " x " + gen::num(s.ny) + " x " + gen::num(s.nz) +
                    (bsq ? ", BSQ" : ", BIL"),
                s);
        }
    }
}

/// Periodic error limit values, and near-lossless settings that put none in the body.
inline void add_limit_cases(gen::Inventory &inventory) {
    for (const unsigned method : {1U, 2U, 3U}) {
        for (const unsigned bands : {0U, 1U, 2U, 3U}) {
            Spec s;
            s.nx = 5;
            s.ny = 9;
            s.nz = 4;
            s.depth = 1U + bands;
            s.method = method;
            s.periodic = true;
            s.u = bands % 3U;
            s.da = bands % 2U == 0U ? 16U - 1U : 1U;
            s.dr = bands / 2U == 0U ? 5U : 15U;
            s.absolute_per_band = (bands & 1U) != 0U;
            s.relative_per_band = (bands & 2U) != 0U;
            s.limit_pattern = 1U + bands % 2U;
            s.seed = 1300U + 10U * method + bands;
            add(inventory, "error_limits",
                "periodic, method " + gen::num(method) + ", absolute " +
                    (s.absolute_per_band ? "per band" : "band independent") + ", relative " +
                    (s.relative_per_band ? "per band" : "band independent") +
                    ", u = " + gen::num(s.u),
                s);
        }
    }
    Spec widest;
    widest.d = 32;
    widest.method = 3;
    widest.periodic = true;
    widest.u = 9;
    widest.ny = 24;
    widest.da = 16;
    widest.dr = 16;
    widest.limit_pattern = 2;
    add(inventory, "error_limits", "periodic, DA = DR = 16, u = 9: one period", widest);
    Spec narrowest = widest;
    narrowest.d = 2;
    narrowest.da = 1;
    narrowest.dr = 1;
    narrowest.u = 0;
    add(inventory, "error_limits", "periodic, D = 2, DA = DR = 1, u = 0", narrowest);
    Spec zero = widest;
    zero.limit_pattern = 0;
    zero.u = 1;
    add(inventory, "error_limits", "periodic, every limit 0", zero);
    Spec fixed;
    fixed.method = 3;
    add(inventory, "error_limits", "near-lossless without periodic updating: no limits in the body",
        fixed);
}

/// Every output word size.
inline void add_word_size_cases(gen::Inventory &inventory) {
    for (unsigned word = 1; word <= 8U; ++word) {
        Spec s;
        s.nx = 3;
        s.ny = 3;
        s.nz = 2;
        s.d = 9;
        s.word_size = word;
        s.seed = 1400U + word;
        add(inventory, "word_size", "B = " + gen::num(word), s);
    }
}

/// @return the bytes of a string of '0' and '1', other characters ignored, padded with zeros.
inline std::vector<std::uint8_t> bytes_of_bits(const testing123::String &bits) {
    std::vector<std::uint8_t> out;
    std::size_t count = 0;
    for (const char c : bits) {
        if (c != '0' && c != '1') {
            continue;
        }
        if (count % 8U == 0U) {
            out.push_back(0U);
        }
        if (c == '1') {
            out.back() = static_cast<std::uint8_t>(out.back() | (0x80U >> (count % 8U)));
        }
        ++count;
    }
    return out;
}

/// A case of the decoding harness: parameters and a body.
inline void add_decode(gen::Inventory &inventory, const std::string &folder,
                       const std::string &description, Spec spec,
                       const std::vector<std::uint8_t> &body) {
    spec.data = body;
    inventory.add("fuzz_sample_adaptive_decode", folder, description,
                  fmt::serialize(input_of(spec)));
}

/// Bodies written bit by bit from the text, one boundary of the codewords each. With gamma0 = 1
/// the code parameter at t = 1 is k'z (note of 5.4.3.2.3.3).
inline void add_codeword_cases(gen::Inventory &inventory) {
    const auto zeros = [](unsigned count) { return testing123::String(count, '0'); };
    const auto ones = [](unsigned count) { return testing123::String(count, '1'); };
    Spec s;
    s.nx = 2;
    s.ny = 1;
    s.nz = 1;
    s.d = 8;
    s.unary_limit = 8;
    const testing123::String first = "00000101 ";
    add_decode(inventory, "codewords", "D = 8, k = 0: the longest unary form, value 7", s,
               bytes_of_bits(first + zeros(7) + "1"));
    add_decode(inventory, "codewords", "D = 8, k = 0: the smallest escaped value, 8", s,
               bytes_of_bits(first + zeros(8) + "00001000"));
    add_decode(inventory, "codewords", "D = 8, k = 0: escape with 7, which is refused", s,
               bytes_of_bits(first + zeros(8) + "00000111"));
    add_decode(inventory, "codewords", "D = 8, k = 0: escape with 255", s,
               bytes_of_bits(first + zeros(8) + ones(8)));
    add_decode(inventory, "codewords", "D = 8: cut inside the escaped value", s,
               bytes_of_bits(first + zeros(8)));
    add_decode(inventory, "codewords", "D = 8: cut inside the first value", s, {});

    Spec narrow = s;
    narrow.d = 4;
    narrow.constant = 2;
    narrow.unary_limit = 32;
    add_decode(inventory, "codewords", "D = 4, k = 2: unary form of the largest value, 15", narrow,
               bytes_of_bits("0101 0001 11"));
    add_decode(inventory, "codewords", "D = 4, k = 2: unary form of 16, which is refused", narrow,
               bytes_of_bits("0101 00001 00"));
    add_decode(inventory, "codewords", "D = 4, k = 2: 31 zeros and a one, refused", narrow,
               bytes_of_bits("0101 " + zeros(31) + "1 11"));
    add_decode(inventory, "codewords", "D = 4, k = 2: escape of 32 zeros, refused", narrow,
               bytes_of_bits("0101 " + zeros(32) + " 1111"));

    Spec two = s;
    two.d = 2;
    add_decode(inventory, "codewords", "D = 2: unary form of 3", two, bytes_of_bits("10 0001"));
    add_decode(inventory, "codewords", "D = 2: unary form of 4, refused", two,
               bytes_of_bits("10 00001"));
    add_decode(inventory, "codewords", "D = 2: every escape is refused", two,
               bytes_of_bits("10 00000000 11"));

    Spec wide = s;
    wide.d = 32;
    wide.constant = 14; // k'z = 30
    add_decode(inventory, "codewords", "D = 32, k = 30: unary form of 2^32 - 1", wide,
               bytes_of_bits(ones(32) + "0001" + ones(30)));
    add_decode(inventory, "codewords", "D = 32, k = 30: unary form of 2^32, refused", wide,
               bytes_of_bits(ones(32) + "00001" + zeros(30)));
    add_decode(inventory, "codewords", "D = 32, k = 30: escape of 8 zeros, refused", wide,
               bytes_of_bits(ones(32) + zeros(8) + ones(32)));
    wide.constant = 0;
    wide.unary_limit = 32;
    add_decode(inventory, "codewords", "D = 32, Umax = 32, k = 0: the longest codeword, 64 bits",
               wide, bytes_of_bits(ones(32) + zeros(32) + ones(32)));
}

/// @return the body that the reference model writes for a spec.
inline std::vector<std::uint8_t> reference_body(const Spec &spec) {
    const fmt::Input in = input_of(spec);
    const testing123::SampleAdaptiveCase test(in, testing123::sa_dimensions_of(in.header));
    const auto delta = [&test](std::uint64_t z, std::uint64_t y, std::uint64_t x) {
        ccsds123::Position at;
        at.z = static_cast<std::uint32_t>(z);
        at.y = static_cast<std::uint32_t>(y);
        at.x = static_cast<std::uint32_t>(x);
        return std::uint64_t{test.mapped_index(at)};
    };
    const auto limit = [&test](bool absolute, std::uint64_t z, std::uint64_t y) {
        return std::uint64_t{test.limit_value(absolute, z, y)};
    };
    return bytes_of_bits(
        reference123::sample_adaptive::body(test.reference_params(), delta, limit));
}

/// Garbage, and bodies of the reference model, whole, cut short, extended and damaged.
inline void add_body_cases(gen::Inventory &inventory) {
    for (const unsigned d : {2U, 16U, 32U}) {
        Spec s;
        s.d = d;
        s.unary_limit = d == 32U ? 32U : 8U;
        add_decode(inventory, "garbage", "D = " + gen::num(d) + ", empty body", s, {});
        add_decode(inventory, "garbage", "D = " + gen::num(d) + ", 300 zero bytes", s,
                   std::vector<std::uint8_t>(300, 0x00));
        add_decode(inventory, "garbage", "D = " + gen::num(d) + ", 300 bytes of ones", s,
                   std::vector<std::uint8_t>(300, 0xFF));
        std::vector<std::uint8_t> noise;
        for (std::uint64_t i = 0; i < 300U; ++i) {
            noise.push_back(static_cast<std::uint8_t>(testing123::mix(d, i, 7U)));
        }
        add_decode(inventory, "garbage", "D = " + gen::num(d) + ", 300 random bytes", s, noise);
    }

    Spec plain;
    plain.constant = 4;
    plain.depth = 2;
    Spec bsq = plain;
    bsq.sequential = true;
    bsq.d = 7;
    Spec periodic = plain;
    periodic.method = 3;
    periodic.periodic = true;
    periodic.u = 1;
    periodic.da = 6;
    periodic.dr = 9;
    periodic.absolute_per_band = true;
    const std::vector<std::pair<const char *, Spec>> specs = {
        {"BI", plain}, {"BSQ", bsq}, {"periodic limits", periodic}};
    for (const auto &[name, spec] : specs) {
        const std::vector<std::uint8_t> body = reference_body(spec);
        const std::string title = std::string(name) + ": ";
        add_decode(inventory, "bodies", title + "whole body", spec, body);
        std::vector<std::uint8_t> changed = body;
        changed.pop_back();
        add_decode(inventory, "bodies", title + "one byte short", spec, changed);
        changed.resize(body.size() / 2U);
        add_decode(inventory, "bodies", title + "half of it", spec, changed);
        changed = body;
        changed.insert(changed.end(), {0x00, 0xFF, 0x00});
        add_decode(inventory, "bodies", title + "three more bytes", spec, changed);
        changed = body;
        changed[body.size() / 2U] = static_cast<std::uint8_t>(changed[body.size() / 2U] ^ 0x10U);
        add_decode(inventory, "bodies", title + "one bit flipped", spec, changed);
    }
}

/// One case of the extreme sizes harness.
inline void add_extreme(gen::Inventory &inventory, const std::string &description,
                        std::uint8_t dimension, std::uint8_t size, const Spec &spec) {
    // the three dimensions of the spec stand for the two small ones: their header bytes % 3
    inventory.add("fuzz_sample_adaptive_extreme", "sizes", description,
                  inputfmt::sample_adaptive_extreme::serialize(dimension, size, input_of(spec)));
}

/// NX, NY and NZ at and near their maximum (3.2.2).
inline void add_extreme_cases(gen::Inventory &inventory) {
    Spec small;
    small.nx = 1;
    small.ny = 1;
    small.nz = 1;
    const std::vector<const char *> names = {"NX", "NY", "NZ"};
    for (std::uint8_t dimension = 0; dimension < 3U; ++dimension) {
        Spec s = small;
        s.seed = 2000U + dimension;
        add_extreme(inventory, std::string(names[dimension]) + " = 65536, the others 1, BI",
                    dimension, 0, s);
        s.d = 32;
        s.sequential = true;
        s.gamma_star = 11;
        s.constant = 14;
        add_extreme(inventory,
                    std::string(names[dimension]) + " = 65536, the others 1, BSQ, D = 32",
                    dimension, 0, s);
    }
    Spec bip = small;
    bip.nx = 2;
    bip.ny = 1;
    bip.nz = 1;
    bip.depth = 1;
    bip.table = true;
    bip.table_pattern = 1;
    bip.constant = 6;
    add_extreme(inventory, "NZ = 65536, NX = 2, NY = 1, BIL, a random table", 2, 0, bip);
    Spec limits = small;
    limits.method = 3;
    limits.periodic = true;
    limits.da = 3;
    limits.dr = 4;
    limits.absolute_per_band = true;
    limits.relative_per_band = true;
    add_extreme(inventory, "NY = 65536, periodic limits at every frame", 1, 0, limits);
    add_extreme(inventory, "NZ = 65536, periodic limits for every band", 2, 0, limits);
    Spec two = small;
    two.d = 2;
    add_extreme(inventory, "NX = 65535, D = 2", 0, 1, two);
    add_extreme(inventory, "NY = 32769, D = 16", 1, 2, small);
}

} // namespace gen123::sample_adaptive

#endif // CCSDS123X0B2_MAIN_GEN_SAMPLE_ADAPTIVE_CASES_HPP
