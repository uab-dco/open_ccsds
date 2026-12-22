// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Independent reference model of CCSDS 121.0-B-3: the input and output formats
// of the harness fuzz_reference_selftest, and the checks of the model itself. Test code.
//
// Input format of the harness (also what the generator writes):
//   byte 0   bits 0-1: J (0: 8, 1: 16, 2: 32, 3: 64); bit 2: signed samples; bits 3-4: the
//            preprocessor (0: absent, 1: bypass, 2 and 3: unit delay); bit 5: restricted set of
//            code options; bits 6-7 ignored.
//   byte 1   the low 5 bits are n - 1.
//   bytes 2-3 the low 12 bits of the big-endian 16-bit number are r - 1.
//   rest     the samples, ceil(n/8) bytes each, big-endian, the low n bits of the number used
//            (two's complement when signed); a final incomplete sample is ignored, and so are
//            samples beyond the first 8192. The samples are padded to a multiple of J (2.2).
//
// Output: one line per CDS, "<option> <fields>" with the fields (ID, reference sample, FS
// codewords or samples, split bits) separated by '.', then "total <bits>". When the model refuses
// the parameters: "refused <reason>". With no complete sample: "empty".
//
// Properties checked on every input: the decoder returns the (padded) samples and uses exactly
// the bits of the encoder; the length formulas agree with the written bits (inside the encoder).
#ifndef CCSDS121X0B3_FUZZ_REFERENCE_SELFTEST_HPP
#define CCSDS121X0B3_FUZZ_REFERENCE_SELFTEST_HPP

#include "decoder.hpp"
#include "encoder.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace ref121 {

/// A case of the harness.
struct Case {
    Params params;
    std::vector<std::int64_t> samples;
};

/// @param[in] data the bytes of an input.
/// @return the case; it has no samples if there is no complete one or fewer than 4 header bytes.
inline Case parse_case(std::span<const std::uint8_t> data) {
    Case c;
    if (data.size() < 4U) {
        return c;
    }
    constexpr unsigned kJ[4] = {8, 16, 32, 64};
    c.params.j = kJ[data[0] & 3U];
    c.params.is_signed = (data[0] & 4U) != 0U;
    const unsigned pre = (data[0] >> 3U) & 3U;
    c.params.pre = pre == 0U ? Preprocessor::Absent
                             : (pre == 1U ? Preprocessor::Bypass : Preprocessor::UnitDelay);
    c.params.restricted = (data[0] & 32U) != 0U;
    c.params.n = (data[1] & 31U) + 1U;
    c.params.r = (((static_cast<unsigned>(data[2]) << 8U) | data[3]) & 0xFFFU) + 1U;
    const std::size_t width = (c.params.n + 7U) / 8U;
    for (std::size_t at = 4; at + width <= data.size() && c.samples.size() < 8192U; at += width) {
        std::uint64_t raw = 0;
        for (std::size_t i = 0; i < width; ++i) {
            raw = (raw << 8U) | data[at + i];
        }
        raw &= (std::uint64_t{1} << c.params.n) - 1U;
        const bool negative = c.params.is_signed && (raw >> (c.params.n - 1U)) != 0U;
        c.samples.push_back(negative ? static_cast<std::int64_t>(raw) - (std::int64_t{1} << c.params.n)
                                     : static_cast<std::int64_t>(raw));
    }
    return c;
}

/// The inverse of parse_case, for generators.
///
/// @param[in] c a case whose samples are within range.
/// @return the bytes of its input file.
inline std::vector<std::uint8_t> case_bytes(const Case &c) {
    const Params &p = c.params;
    unsigned jcode = 0;
    while ((8U << jcode) != p.j) {
        ++jcode;
    }
    const unsigned pre = p.pre == Preprocessor::Absent ? 0U : (p.pre == Preprocessor::Bypass ? 1U : 2U);
    std::vector<std::uint8_t> out;
    out.push_back(static_cast<std::uint8_t>(jcode | (p.is_signed ? 4U : 0U) | (pre << 3U) |
                                            (p.restricted ? 32U : 0U)));
    out.push_back(static_cast<std::uint8_t>(p.n - 1U));
    out.push_back(static_cast<std::uint8_t>((p.r - 1U) >> 8U));
    out.push_back(static_cast<std::uint8_t>((p.r - 1U) & 0xFFU));
    const std::size_t width = (p.n + 7U) / 8U;
    for (const std::int64_t x : c.samples) {
        const std::uint64_t raw = static_cast<std::uint64_t>(x) & ((std::uint64_t{1} << p.n) - 1U);
        for (std::size_t i = 0; i < width; ++i) {
            out.push_back(static_cast<std::uint8_t>(raw >> (8U * (width - 1U - i))));
        }
    }
    return out;
}

/// The text of the output of the harness for a case, and the round-trip property.
///
/// @param[in] c a case.
/// @return the text described at the top of this file.
inline std::string run_case(const Case &c) {
    if (c.samples.empty()) {
        return "empty\n";
    }
    const std::vector<std::int64_t> padded = pad_samples(c.params, c.samples);
    const Encoded encoded = encode(c.params, padded);
    if (!encoded.error.empty()) {
        return "refused " + encoded.error + "\n";
    }
    std::string text;
    for (const Cds &cds : encoded.cds) {
        text += cds.option + " " + cds.text + "\n";
    }
    text += "total " + std::to_string(encoded.bits.size()) + "\n";
    // The decoder must give the samples back from the stream with fill bits behind it.
    const Decoded decoded = decode(c.params, fill_to_multiple(encoded.bits, 8U), padded.size());
    model_check(decoded.error.empty(), "the decoder refuses the stream of the encoder");
    model_check(decoded.samples == padded, "the decoder does not return the samples");
    model_check(decoded.bits_used == encoded.bits.size(), "the decoder uses other bits than written");
    return text;
}

// ---------------------------------------------------------------------------------------------
// Checks of the model itself (run once per process)
// ---------------------------------------------------------------------------------------------

/// Table 5-1: every column is prefix-free and complete (Kraft sum 1), and the rows follow the
/// shape printed in the table.
inline void check_table_51() {
    for (std::size_t column = 0; column < kColumns; ++column) {
        std::vector<std::string> ids;
        for (std::size_t row = 0; row < kRows; ++row) {
            if (kTable51[row][column][0] != '\0') {
                ids.emplace_back(kTable51[row][column]);
            }
        }
        std::uint64_t kraft = 0; // in units of 2^-8
        for (std::size_t a = 0; a < ids.size(); ++a) {
            model_check(ids[a].size() <= 8U, "ID longer than 8 bits");
            kraft += std::uint64_t{1} << (8U - ids[a].size());
            for (std::size_t b = 0; b < ids.size(); ++b) {
                model_check(a == b || ids[b].compare(0, ids[a].size(), ids[a]) != 0, "IDs are not prefix-free");
            }
        }
        model_check(kraft == 256U, "the IDs of a column do not fill the code space");
        if (column >= 1U) { // FS and the k options are k + 1 on as many bits as FS has
            const std::size_t width = std::string(kTable51[kRowFirstK][column]).size();
            for (std::size_t k = 0; k <= kMaxK; ++k) {
                const std::string id = kTable51[kRowFirstK + k][column];
                model_check(id.empty() || id == bits_of(k + 1U, static_cast<unsigned>(width)), "k row");
            }
        }
        model_check(std::string(kTable51[kRowNoCompression][column]) ==
                        std::string(std::string(kTable51[kRowNoCompression][column]).size(), '1'),
                    "no-compression is all ones");
    }
}

/// 4.4 and the example of CCSDS 120.0-G-4, 3.3.3: the mapper is a bijection of the 2^n values of
/// Delta onto 0 to 2^n - 1 for every predicted value, and the inverse inverts it.
inline void check_mapper() {
    for (unsigned n = 1; n <= 5; ++n) {
        for (const bool is_signed : {false, true}) {
            Params p;
            p.n = n;
            p.is_signed = is_signed;
            const std::int64_t xmin = sample_min(p);
            const std::int64_t xmax = sample_max(p);
            for (std::int64_t xhat = xmin; xhat <= xmax; ++xhat) {
                std::vector<bool> seen(std::size_t{1} << n, false);
                for (std::int64_t x = xmin; x <= xmax; ++x) {
                    const std::uint64_t d = map_error(xhat, x, xmin, xmax);
                    model_check(d < (std::uint64_t{1} << n) && !seen[d], "mapper is not a bijection");
                    seen[d] = true;
                    std::int64_t back = 0;
                    model_check(unmap_error(xhat, d, xmin, xmax, back) && back == x, "unmapper");
                }
            }
        }
    }
    // The example of G-4 3.3.3 (8-bit unsigned, unit delay): {x, predicted value} -> delta.
    const std::int64_t pairs[7][2] = {{101, 101}, {100, 101}, {101, 100}, {99, 101},
                                      {101, 99},  {223, 101}, {100, 223}};
    const std::uint64_t expected[7] = {0, 1, 2, 3, 4, 223, 155};
    for (std::size_t i = 0; i < 7U; ++i) {
        model_check(map_error(pairs[i][1], pairs[i][0], 0, 255) == expected[i], "mapper example of the Green Book");
    }
}

/// A small deterministic generator of numbers (not part of the standard).
struct Lcg {
    std::uint64_t state;
    /// @return the next pseudo-random number, 32 bits.
    std::uint64_t next() {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return state >> 32U;
    }
};

/// Round trips of the encoder and the decoder over deterministic pseudo-random data sets of every
/// kind (constant, smooth, sparse, random), for every parameter combination in a sample.
inline void check_round_trips() {
    Lcg rng{12345};
    const unsigned resolutions[] = {1, 2, 3, 4, 5, 8, 9, 12, 16, 17, 24, 31, 32};
    for (int iteration = 0; iteration < 400; ++iteration) {
        Params p;
        p.n = resolutions[rng.next() % 13U];
        p.j = 8U << (rng.next() % 4U);
        const std::uint64_t r_range = rng.next() % 2U == 0U ? 5U : 140U;
        p.r = 1U + static_cast<unsigned>(rng.next() % r_range);
        p.pre = static_cast<Preprocessor>(rng.next() % 3U);
        p.is_signed = p.pre != Preprocessor::Absent && rng.next() % 2U == 0U;
        p.restricted = rng.next() % 2U == 0U;
        const std::size_t blocks = 1U + rng.next() % 12U;
        const unsigned mode = static_cast<unsigned>(rng.next() % 4U);
        const std::int64_t lo = sample_min(p);
        const std::int64_t span = sample_max(p) - lo + 1;
        std::int64_t current = lo + static_cast<std::int64_t>(rng.next() % static_cast<std::uint64_t>(span));
        Case c;
        c.params = p;
        for (std::size_t i = 0; i < blocks * p.j; ++i) {
            const std::uint64_t roll = rng.next();
            if (mode == 1U) { // smooth
                current += static_cast<std::int64_t>(roll % 5U) - 2;
            } else if (mode == 2U && roll % 40U == 0U) { // sparse bumps
                current = lo + static_cast<std::int64_t>(rng.next() % static_cast<std::uint64_t>(span));
            } else if (mode == 3U) { // random
                current = lo + static_cast<std::int64_t>(rng.next() % static_cast<std::uint64_t>(span));
            }
            current = std::clamp<std::int64_t>(current, lo, lo + span - 1);
            // Absent and bypass preprocessors see the samples as they are: zero for the "constant"
            // and "sparse" modes makes All-Zeros blocks.
            const bool zeroish = p.pre != Preprocessor::UnitDelay && mode < 3U && roll % 7U != 0U;
            c.samples.push_back(zeroish ? std::clamp<std::int64_t>(0, lo, lo + span - 1) : current);
        }
        static_cast<void>(run_case(c)); // aborts on a failed property
    }
}

/// Runs the checks of the model once per process.
inline void run_checks_once() {
    static bool done = false;
    if (!done) {
        done = true;
        check_table_51();
        check_mapper();
        check_round_trips();
    }
}

} // namespace ref121

namespace testing121 {

/// The output that the harness fuzz_reference_selftest defines for an input.
///
/// @param[in] data the bytes of an input.
/// @return the text described in reference/selftest.hpp.
inline std::string reference_selftest_output(std::span<const std::uint8_t> data) {
    ref121::run_checks_once();
    return ref121::run_case(ref121::parse_case(data));
}

} // namespace testing121

#endif // CCSDS121X0B3_FUZZ_REFERENCE_SELFTEST_HPP
