// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Cases of fuzz_bitio_roundtrip for the sample generator. Tool code: the STL is used freely.
#ifndef COMMON_MAIN_GEN_ROUNDTRIP_HPP
#define COMMON_MAIN_GEN_ROUNDTRIP_HPP

#include "../fuzz/format_bitio_roundtrip.hpp"
#include "gen_samples.hpp"

namespace gen {

namespace roundtrip {

using Kind = inputfmt::bitio_roundtrip::Kind;
using Op = inputfmt::bitio_roundtrip::Op;
using Input = inputfmt::bitio_roundtrip::Input;
using Ops = std::vector<Op>;

inline constexpr std::uint64_t kOnes = (std::uint64_t{1} << 56) - 1U;
inline constexpr std::uint64_t kAlternating = 0xAAAAAAAAAAAAAAULL;
inline constexpr std::uint64_t kAlternating5 = 0x55555555555555ULL;

/// @param[in] n width, 0 to 56.
/// @return the n least significant bits set.
inline std::uint64_t mask(unsigned n) { return (std::uint64_t{1} << n) - 1U; }

/// Operation constructors. `variant` is how the harness reads the operation back (0 to 3).
inline Op bit(unsigned b, unsigned variant = 0) {
    return Op{.kind = Kind::Bit, .n = 1, .value = b, .variant = variant, .bytes = {}};
}
inline Op field(unsigned n, std::uint64_t v, unsigned variant = 0) {
    return Op{.kind = Kind::Field, .n = n, .value = v & mask(n), .variant = variant, .bytes = {}};
}
inline Op sfield(unsigned n, std::uint64_t v, unsigned variant = 0) {
    return Op{.kind = Kind::Signed, .n = n, .value = v & mask(n), .variant = variant, .bytes = {}};
}
inline Op align() { return Op{.kind = Kind::Align, .n = 0, .value = 0, .variant = 0, .bytes = {}}; }
inline Op unary(unsigned count, unsigned variant = 0) {
    return Op{.kind = Kind::Unary, .n = 0, .value = count, .variant = variant, .bytes = {}};
}
inline Op bytes(std::vector<std::uint8_t> b, unsigned variant = 0) {
    return Op{.kind = Kind::Bytes, .n = 0, .value = 0, .variant = variant, .bytes = std::move(b)};
}

/// Adds one case, checking that the serialized bytes parse back to the same operations.
///
/// @param[in,out] inv the inventory.
/// @param[in] folder subfolder.
/// @param[in] description one line.
/// @param[in] slack buffer slack, 0 to 11.
/// @param[in] ops the operations.
/// @param[in] mark true for the one-call end mark variant.
inline void add(Inventory &inv, const std::string &folder, const std::string &description,
                unsigned slack, const Ops &ops, bool mark = false) {
    const Input in{.header = {.slack = slack, .one_call_mark = mark}, .ops = ops};
    std::vector<std::uint8_t> file = inputfmt::bitio_roundtrip::serialize(in);
    inputfmt::require(inputfmt::bitio_roundtrip::parse(file) == in);
    inv.add("fuzz_bitio_roundtrip", folder, description, std::move(file));
}

/// Signed values of a width: minimum, maximum, -1, 0, 1.
inline Ops signed_five(unsigned n, unsigned variant = 0) {
    const std::uint64_t min = n == 0 ? 0 : std::uint64_t{1} << (n - 1U);
    const std::uint64_t max = n == 0 ? 0 : min - 1U;
    return {sfield(n, min, variant), sfield(n, max, variant), sfield(n, mask(n), variant),
            sfield(n, 0, variant), sfield(n, 1, variant)};
}

inline void add_cases_1(Inventory &inv) {
    add(inv, "empty", "no operations", 0, {});
    add(inv, "empty", "no operations, slack 5, one-call end mark", 5, {}, true);
    add(inv, "empty", "only align on empty stream", 0, {align()});
    add(inv, "single", "one 1 bit", 0, {bit(1)});
    add(inv, "single", "one 0 bit, slack 3", 3, {bit(0)});
}

inline void add_cases_2(Inventory &inv) {
    for (const unsigned n : {0U, 1U, 7U, 8U, 9U, 31U, 32U, 33U, 55U, 56U}) {
        for (const unsigned slack : {0U, 8U}) {
            add(inv, "widths", "field of " + num(n) + " bits all ones, slack " + num(slack), slack,
                {field(n, kOnes)});
        }
        add(inv, "widths", "field of " + num(n) + " bits alternating after one bit", 1,
            {bit(1), field(n, kAlternating), field(n, kOnes)});
    }

    const Ops three = {field(56, kOnes), field(56, kAlternating), field(56, 0x123456789ABCDEULL)};
    add(inv, "widest", "three 56-bit fields, aligned start", 0, three);
    Ops one_then_three = {bit(1)};
    one_then_three.insert(one_then_three.end(), three.begin(), three.end());
    add(inv, "widest", "1 bit then three 56-bit fields", 2, one_then_three);
    Ops seven = {field(7, 0x55)};
    seven.insert(seven.end(), 4, field(56, kOnes));
    add(inv, "widest", "seven bits then 56-bit fields", 0, seven);
}

inline void add_cases_3(Inventory &inv) {
    Ops bytes8;
    Ops bytes8b;
    Ops bytes9;
    Ops bytes7;
    for (unsigned i = 0; i < 8; ++i) {
        bytes8.push_back(field(8, 0x80U + i));
        bytes8b.push_back(field(8, i));
    }
    for (unsigned i = 0; i < 9; ++i) {
        bytes9.push_back(field(8, 0xFFU - i));
    }
    for (unsigned i = 0; i < 7; ++i) {
        bytes7.push_back(field(8, 0x11U * (i + 1U)));
    }
    add(inv, "exact_fit", "eight 8-bit fields, slack 0", 0, bytes8);
    add(inv, "exact_fit", "eight 8-bit fields, slack 1", 1, bytes8b);
    add(inv, "exact_fit", "nine bytes, slack 0", 0, bytes9);
    add(inv, "exact_fit", "seven bytes, slack 0 (tail path only)", 0, bytes7);
    add(inv, "exact_fit", "63 bits plus align", 0, {field(56, kOnes), field(7, 0x7F), align()});
    add(inv, "exact_fit", "65 bits (one bit over a word)", 3,
        {field(56, kOnes), field(8, 0xFF), bit(1)});

    add(inv, "alignment", "align on aligned stream is a no-op", 0,
        {field(8, 0xA5), align(), field(8, 0x5A), align()});
    add(inv, "alignment", "align after 1 bit", 0, {bit(1), align(), bit(1)});
    add(inv, "alignment", "align after 7 bits", 0, {field(7, 0x7F), align(), field(3, 5)});
    add(inv, "alignment", "repeated aligns", 0, {bit(1), align(), align(), bit(1), align()});
    for (const unsigned count : {1U, 7U, 9U, 57U, 63U}) {
        Ops ops;
        for (unsigned k = 0; k < count; ++k) {
            ops.push_back(bit(k % 3 != 0 ? 1U : 0U));
        }
        ops.push_back(align());
        add(inv, "alignment",
            num(count) + (count == 1 ? " single bit" : " single bits") + " then align", 2, ops);
    }
}

inline void add_cases_4(Inventory &inv) {
    Ops two_hundred;
    for (unsigned k = 0; k < 200; ++k) {
        two_hundred.push_back(bit((k % 2 != 0 || k % 5 == 0) ? 1U : 0U));
    }
    add(inv, "long", "200 one-bit fields", 0, two_hundred);
    Ops widths_twice;
    for (unsigned round = 0; round < 2; ++round) {
        for (unsigned n = 1; n <= 56; ++n) {
            widths_twice.push_back(field(n, kOnes ^ kAlternating));
        }
    }
    add(inv, "long", "mixed widths 1..56 twice", 4, widths_twice);
    Ops with_aligns;
    for (unsigned n = 0; n <= 56; n += 3) {
        with_aligns.push_back(field(n, kAlternating));
        with_aligns.push_back(align());
    }
    add(inv, "long", "mixed widths with aligns", 1, with_aligns);

    // The same operations read back in the three other ways (variants 1 to 3).
    for (unsigned v = 1; v <= 3; ++v) {
        Ops ops;
        for (const unsigned n : {1U, 7U, 8U, 9U, 31U, 32U, 33U, 55U, 56U, 0U}) {
            ops.push_back(field(n, kAlternating5, v));
        }
        ops.push_back(bit(1, v));
        ops.push_back(bit(0, v));
        add(inv, "variants",
            "variant " + num(v) + ": bits and widths 0..56 around 8-bit boundaries", 2, ops);
        add(inv, "variants", "variant " + num(v) + ": odd offset then 56-bit fields", 0,
            {bit(1), field(56, kAlternating, v), field(56, kOnes, v), sfield(5, 0x10, v),
             unary(70, v), bytes({1, 2, 3, 4, 5}, v)});
    }
}

inline void add_cases_5(Inventory &inv) {
    for (const unsigned n : {0U, 1U, 2U, 3U, 8U, 16U, 31U, 32U, 33U, 55U, 56U}) {
        add(inv, "signed", "width " + num(n) + ": min, max, -1, 0, 1", 1, signed_five(n));
    }
    for (unsigned v = 1; v <= 3; ++v) {
        const std::uint64_t min56 = std::uint64_t{1} << 55;
        add(inv, "signed", "variant " + num(v) + ": min and max of width 56 and 1", 0,
            {sfield(56, min56, v), sfield(56, min56 - 1U, v), sfield(1, 1, v), sfield(1, 0, v)});
    }

    for (const unsigned count : {0U, 1U, 2U, 7U, 8U, 55U, 56U, 57U, 62U, 63U, 64U, 65U, 111U, 112U,
                                 113U, 127U, 128U, 200U, 255U}) {
        add(inv, "unary", "unary " + num(count) + " at offset 0", 0, {unary(count)});
        add(inv, "unary", "unary " + num(count) + " after 3 bits, then 1 bit", 2,
            {field(3, 5), unary(count), bit(1)});
    }
    Ops small;
    for (unsigned i = 0; i < 8; ++i) {
        small.push_back(unary(i));
        if (i < 7) {
            small.push_back(unary(0));
        }
    }
    add(inv, "unary", "many small unary values back to back", 0, small);
    add(inv, "unary", "unary 255 four times (long, crosses many words)", 1,
        {unary(255), unary(255), unary(255), unary(255)});
    Ops every_offset;
    for (unsigned i = 0; i < 8; ++i) {
        every_offset.push_back(field(i, 0));
        every_offset.push_back(unary(60 + i));
        every_offset.push_back(align());
    }
    add(inv, "unary", "unary at every offset 0..7", 0, every_offset);
}

inline void add_cases_6(Inventory &inv) {
    add(inv, "bytes", "empty block", 0, {bytes({})});
    add(inv, "bytes", "empty block after a bit (inserts align)", 0, {bit(1), bytes({})});
    add(inv, "bytes", "one byte aligned", 0, {bytes({0xA5})});
    add(inv, "bytes", "one byte after 3 bits (auto align)", 0, {field(3, 5), bytes({0xA5})});
    std::vector<std::uint8_t> sixteen(16);
    std::vector<std::uint8_t> ascending(16);
    for (unsigned i = 0; i < 16; ++i) {
        sixteen[i] = static_cast<std::uint8_t>(0xF0U + i);
        ascending[i] = static_cast<std::uint8_t>(i);
    }
    add(inv, "bytes", "sixteen bytes", 0, {bytes(sixteen)});
    for (const unsigned slack : {0U, 9U}) {
        add(inv, "bytes", "sixteen bytes after 7 bits and before more fields, slack " + num(slack),
            slack, {field(7, 0x7F), bytes(ascending), field(9, 0x1FF)});
    }
    add(inv, "bytes", "several short blocks", 2,
        {bytes({1}), bytes({2, 3}), bytes({0}), bytes({0xFF, 0xFF, 0xFF})});

    // The bit-by-bit end mark: n bits, then the one-call finish_with_end_mark.
    for (unsigned n = 0; n <= 7; ++n) {
        add(inv, "end_mark", num(n) + " bits then one-call end mark", 4, {field(n, kOnes)}, true);
    }
    add(inv, "end_mark", "56 bits then one-call end mark, slack 0", 0, {field(56, kOnes)}, true);
    add(inv, "end_mark", "7 bytes then one-call end mark, slack 0", 0,
        {bytes({1, 2, 3, 4, 5, 6, 7})}, true);
    add(inv, "end_mark", "8 bytes then one-call end mark, slack 11", 11,
        {bytes({1, 2, 3, 4, 5, 6, 7, 8})}, true);
    add(inv, "end_mark", "mixed with unary and signed", 6,
        {sfield(9, 0x100), unary(33), field(5, 3), bytes({0x80, 0x01})}, true);
}

inline void add_cases(Inventory &inv) {
    add_cases_1(inv);
    add_cases_2(inv);
    add_cases_3(inv);
    add_cases_4(inv);
    add_cases_5(inv);
    add_cases_6(inv);
}

/// Cases whose input is built by hand because their lengths are not coherent (or the input is
/// shorter than its header): the serializer cannot produce them.
inline void add_incoherent(Inventory &inv) {
    namespace f = inputfmt;
    namespace fmt = inputfmt::bitio_roundtrip;
    const char *name = "fuzz_bitio_roundtrip";
    inv.add(name, "incoherent", "empty input (shorter than the header)", {});
    std::vector<std::uint8_t> truncated;
    f::put(truncated, 0, fmt::kHeader, 0);
    f::put(truncated, 1, fmt::kOpcode, static_cast<unsigned>(Kind::Field));
    f::put(truncated, 1, fmt::kWidth, 40);
    inv.add(name, "incoherent", "field record cut after its width byte", truncated);
    std::vector<std::uint8_t> claims;
    f::put(claims, 0, fmt::kHeader, 0);
    f::put(claims, 1, fmt::kOpcode, static_cast<unsigned>(Kind::Bytes));
    f::put(claims, 1, fmt::kBytesLength, fmt::kMaxBytes);
    f::put(claims, 1 + fmt::kBytesFixedSize, f::Field{.offset = 0, .size = 1}, 0xAB);
    inv.add(name, "incoherent", "bytes record claims 16 bytes, only 1 remains", claims);
}

} // namespace roundtrip

} // namespace gen

#endif // COMMON_MAIN_GEN_ROUNDTRIP_HPP
