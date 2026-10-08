// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Cases of fuzz_sample_io for the sample generator. Tool code: the STL is used freely.
#ifndef COMMON_MAIN_GEN_SAMPLE_IO_HPP
#define COMMON_MAIN_GEN_SAMPLE_IO_HPP

#include "../fuzz/format_sample_io.hpp"
#include "gen_samples.hpp"

#include <utility>

namespace gen {

namespace sample_io {

using Bytes = std::vector<std::uint8_t>;
using Input = inputfmt::sample_io::Input;

/// Adds one case, checking that the serialized bytes parse back to the same input.
///
/// @param[in,out] inv the inventory.
/// @param[in] folder subfolder.
/// @param[in] description one line.
/// @param[in] offset buffer offset, 0 to 7.
/// @param[in] d destination size selector.
/// @param[in] r spare room selector.
/// @param[in] payload the sample bytes.
inline void add(Inventory &inv, const std::string &folder, const std::string &description,
                unsigned offset, unsigned d, unsigned r, const Bytes &payload) {
    const Input in{.offset = offset, .d = d, .r = r, .payload = payload};
    Bytes bytes = inputfmt::sample_io::serialize(in);
    inputfmt::require(inputfmt::sample_io::parse(bytes) == in);
    inv.add("fuzz_sample_io", folder, description, std::move(bytes));
}

/// @param[in] first first value.
/// @param[in] count number of bytes.
/// @return `count` consecutive byte values from `first`.
inline Bytes ascending(unsigned first, unsigned count) {
    Bytes b;
    for (unsigned i = 0; i < count; ++i) {
        b.push_back(static_cast<std::uint8_t>(first + i));
    }
    return b;
}

inline void add_cases(Inventory &inv) {
    add(inv, "empty", "empty input", 0, 0, 0, {});
    add(inv, "empty", "empty range, destination selector 5", 0, 5, 0, {});
    add(inv, "odd_length", "1 byte", 0, 1, 1, {0x80});
    add(inv, "odd_length", "3 bytes (partial trailing sample for 2 and 4 byte types)", 0, 3, 0,
        {1, 2, 3});
    add(inv, "odd_length", "5 bytes", 0, 5, 2, {1, 2, 3, 4, 5});
    add(inv, "odd_length", "7 bytes", 0, 7, 1, ascending(0xF9, 7));
    add(inv, "even_length", "8 bytes ascending", 0, 8, 0, ascending(1, 8));
    add(inv, "even_length", "16 bytes ascending", 0, 18, 2, ascending(0x10, 16));

    const std::pair<const char *, Bytes> edges[] = {
        {"zeros", Bytes(8, 0x00)},
        {"ones", Bytes(8, 0xFF)},
        {"max_signed_be", {0x7F, 0xFF, 0xFF, 0xFF, 0x7F, 0xFF, 0xFF, 0xFF}},
        {"min_signed_be", {0x80, 0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00}},
        {"max_signed_le", {0xFF, 0xFF, 0xFF, 0x7F, 0xFF, 0xFF, 0xFF, 0x7F}},
        {"min_signed_le", {0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x80}},
        {"minus_two", {0xFF, 0xFF, 0xFF, 0xFE, 0xFE, 0xFF, 0xFF, 0xFF}},
        {"sign_bytes", {0x80, 0x7F, 0x81, 0x7E, 0xFF, 0x00, 0x01, 0xFE}},
    };
    for (const auto &[name, data] : edges) {
        for (const unsigned offset : {0U, 1U, 3U, 7U}) {
            add(inv, "edges", std::string(name) + ", buffer offset " + num(offset), offset, 8,
                offset % 5, data);
        }
        add(inv, "edges", std::string(name) + ", destination smaller than data", 0, 1, 3, data);
        add(inv, "edges", std::string(name) + ", destination larger than data", 0, 255, 4, data);
    }
    add(inv, "byte_order", "distinct bytes 01 02 03 04 05 06 07 08 at offset 5", 5, 4, 0,
        ascending(1, 8));
    add(inv, "byte_order", "0x0102 0x0304 patterns", 0, 4, 1, {1, 2, 3, 4, 1, 2, 3, 4});
    const Bytes wide = {0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0};
    add(inv, "limits", "destination of exactly the number of samples (d = count)", 0, 2, 2, wide);
    add(inv, "limits", "room one sample short (r>=3)", 0, 255, 3, wide);
    add(inv, "limits", "room one sample short, 1 byte", 0, 255, 3, {0xAA});
}

/// Cases whose input is built by hand because the input is shorter than its header: the
/// serializer cannot produce them.
inline void add_incoherent(Inventory &inv) {
    inv.add("fuzz_sample_io", "incoherent", "one byte: the header is cut after the offset", {0x03});
    inv.add("fuzz_sample_io", "incoherent", "two bytes: the header is cut before the room",
            {0x05, 0x07});
}

} // namespace sample_io

} // namespace gen

#endif // COMMON_MAIN_GEN_SAMPLE_IO_HPP
