// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Cases of fuzz_bit_packer for the sample generator. Tool code: the STL is used freely.
#ifndef COMMON_MAIN_GEN_BIT_PACKER_HPP
#define COMMON_MAIN_GEN_BIT_PACKER_HPP

#include "../fuzz/format_bit_packer.hpp"
#include "gen_samples.hpp"

#include <utility>

namespace gen {

namespace bit_packer {

using Record = inputfmt::bit_packer::Record;
using Records = std::vector<Record>;
using Input = inputfmt::bit_packer::Input;

/// Capacity selector that gives the memory sink exactly the bytes of the stream.
inline constexpr unsigned kExact = 9;

inline constexpr std::uint64_t kOnes = ~std::uint64_t{0};
inline constexpr std::uint64_t kAlternating = 0xAAAAAAAAAAAAAAAAULL;

/// @param[in] width field width, 0 to 64.
/// @param[in] value its bits; the ones above width are dropped.
/// @param[in] peek peek before consuming it.
/// @return the record.
inline Record field(unsigned width, std::uint64_t value, bool peek = true) {
    return Record{.width = width, .peek = peek, .value = value & inputfmt::bit_packer::mask(width)};
}

/// The parameters of a case other than its fields.
struct Header {
    unsigned capacity = kExact;
    unsigned cut = 0;
    unsigned skew = 0;
};

/// Adds one case, checking that the serialized bytes parse back to the same input.
///
/// @param[in,out] inv the inventory.
/// @param[in] folder subfolder.
/// @param[in] description one line.
/// @param[in] records the fields.
/// @param[in] header sink capacity selector, bits cut and read width skew.
inline void add(Inventory &inv, const std::string &folder, const std::string &description,
                const Records &records, Header header = {}) {
    const Input in{
        .capacity = header.capacity, .cut = header.cut, .skew = header.skew, .records = records};
    std::vector<std::uint8_t> bytes = inputfmt::bit_packer::serialize(in);
    inputfmt::require(inputfmt::bit_packer::parse(bytes) == in);
    inv.add("fuzz_bit_packer", folder, description, std::move(bytes));
}

inline void add_widths(Inventory &inv) {
    for (const unsigned n : {0U, 1U, 2U, 7U, 8U, 9U, 31U, 32U, 33U, 55U, 56U, 57U, 62U, 63U, 64U}) {
        const std::string w = "width " + num(n) + ": ";
        add(inv, "widths", w + "all ones, three times", Records(3, field(n, kOnes)));
        add(inv, "widths", w + "one bit, then alternating, consumed without peek",
            {field(1, 1), field(n, kAlternating, false), field(n, ~kAlternating, false)});
    }
}

inline void add_word_boundaries(Inventory &inv) {
    // a bits, then b bits: the second field ends below, at or above the end of a word.
    const std::pair<unsigned, unsigned> pairs[] = {{32, 31}, {32, 32}, {32, 33}, {63, 1},
                                                   {63, 2},  {63, 63}, {63, 64}, {1, 62},
                                                   {1, 63},  {1, 64},  {64, 64}};
    for (const auto &[a, b] : pairs) {
        add(inv, "boundary", num(a) + " bits then " + num(b) + " bits",
            {field(a, kAlternating), field(b, kOnes), field(5, 0x15)});
    }
    add(inv, "boundary", "128 bits as single bits", Records(128, field(1, 1)));
    add(inv, "boundary", "zero width fields on a word boundary",
        {field(64, kOnes), field(0, 0), field(0, 0, false), field(64, kAlternating), field(0, 0)});
}

inline void add_cases(Inventory &inv) {
    add(inv, "empty", "no fields", {});
    add(inv, "empty", "only a zero width field", {field(0, 0)});
    add(inv, "empty", "only a zero width field, consumed without peek", {field(0, 0, false)});
    add_widths(inv);
    add_word_boundaries(inv);

    const Records mix = {field(3, 5),  field(17, kAlternating), field(64, 0x0123456789ABCDEFULL),
                         field(33, 1), field(7, 0x55),          field(48, kOnes)};
    for (const unsigned capacity : {0U, 1U, 2U, 8U, 9U, 10U, 17U, 18U}) {
        add(inv, "capacity", "mix, capacity selector " + num(capacity), mix,
            {.capacity = capacity});
    }
    for (const unsigned cut : {1U, 7U, 8U, 9U, 47U, 63U, 64U, 65U, 127U, 128U, 172U, 192U}) {
        add(inv, "cut", "mix, " + num(cut) + " bits cut", mix, {.cut = cut});
    }
    for (const unsigned skew : {1U, 13U, 32U, 63U, 64U}) {
        add(inv, "skew", "mix, read width skew " + num(skew), mix, {.skew = skew});
    }
}

/// Cases whose input is built by hand because the input is incomplete: the serializer cannot
/// produce them.
inline void add_incoherent(Inventory &inv) {
    inv.add("fuzz_bit_packer", "incoherent", "one byte: the header is cut after the capacity",
            {0x09});
    inv.add("fuzz_bit_packer", "incoherent", "the value of a 64 bit field is cut after one byte",
            {0x09, 0x00, 0x00, 0x40, 0xFF});
}

} // namespace bit_packer

} // namespace gen

#endif // COMMON_MAIN_GEN_BIT_PACKER_HPP
