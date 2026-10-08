// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Cases of fuzz_bitio_writer for the sample generator. Tool code: the STL is used freely.
#ifndef COMMON_MAIN_GEN_WRITER_HPP
#define COMMON_MAIN_GEN_WRITER_HPP

#include "../fuzz/format_bitio_writer.hpp"
#include "gen_samples.hpp"

namespace gen {

namespace writer {

using Kind = inputfmt::bitio_writer::Kind;
using Op = inputfmt::bitio_writer::Op;
using Input = inputfmt::bitio_writer::Input;
using Ops = std::vector<Op>;
using Bytes = std::vector<std::uint8_t>;

inline constexpr std::uint64_t kOnes = (std::uint64_t{1} << 56) - 1U;
inline constexpr std::uint64_t kAlternating = 0xAAAAAAAAAAAAAAULL;

/// @param[in] n width, 0 to 56.
/// @return the n least significant bits set.
inline std::uint64_t mask(unsigned n) { return (std::uint64_t{1} << n) - 1U; }

inline Op bit(unsigned b) { return Op{.kind = Kind::Bit, .n = 1, .value = b, .bytes = {}}; }
/// write_bits of width n (the harness kind Bits56 when n is 56 is not used here: it is built
/// by wide()).
inline Op bits(unsigned n, std::uint64_t v) {
    return Op{.kind = Kind::Bits, .n = n, .value = v & mask(n), .bytes = {}};
}
inline Op wide(std::uint64_t v) {
    return Op{.kind = Kind::Bits56, .n = 56, .value = v & mask(56), .bytes = {}};
}
inline Op sbits(unsigned n, std::uint64_t v) {
    return Op{.kind = Kind::Signed, .n = n, .value = v & mask(n), .bytes = {}};
}
inline Op align() { return Op{.kind = Kind::Align, .n = 0, .value = 0, .bytes = {}}; }
inline Op unary(unsigned count) {
    return Op{.kind = Kind::Unary, .n = 0, .value = count, .bytes = {}};
}
inline Op block(Bytes b) {
    return Op{.kind = Kind::Bytes, .n = 0, .value = 0, .bytes = std::move(b)};
}
inline Op zero() { return Op{.kind = Kind::Zero, .n = 0, .value = 0, .bytes = {}}; }

/// @param[in] ops operations to append to.
/// @param[in] more operations appended.
/// @return the concatenation.
inline Ops cat(Ops ops, const Ops &more) {
    ops.insert(ops.end(), more.begin(), more.end());
    return ops;
}

/// @param[in] op one operation.
/// @param[in] times repetitions.
/// @return the operation repeated.
inline Ops rep(const Op &op, unsigned times) { return Ops(times, op); }

/// Adds one case, checking that the serialized bytes parse back to the same operations.
///
/// @param[in,out] inv the inventory.
/// @param[in] folder subfolder.
/// @param[in] description one line.
/// @param[in] capacity buffer capacity in bytes, 0 to 39.
/// @param[in] ops the operations.
/// @param[in] mark true to finish with finish_with_end_mark().
inline void add(Inventory &inv, const std::string &folder, const std::string &description,
                unsigned capacity, const Ops &ops, bool mark = false) {
    const Input in{.capacity = capacity, .end_mark = mark, .ops = ops};
    Bytes bytes = inputfmt::bitio_writer::serialize(in);
    inputfmt::require(inputfmt::bitio_writer::parse(bytes) == in);
    inv.add("fuzz_bitio_writer", folder, description, std::move(bytes));
}

/// @param[in] count number of bytes.
/// @return `count` write_bits(8) operations of the values 0xA0, 0xA1, ...
inline Ops byte_fields(unsigned count) {
    Ops ops;
    for (unsigned i = 0; i < count; ++i) {
        ops.push_back(bits(8, 0xA0U + i));
    }
    return ops;
}

inline void add_cases_1(Inventory &inv) {
    add(inv, "empty", "zero capacity, no writes", 0, {});
    add(inv, "empty", "zero capacity, align only", 0, {align(), align()});
    add(inv, "empty", "zero capacity, zero width field", 0, {zero()});
    add(inv, "empty", "zero capacity, end mark only (overflow)", 0, {}, true);
    add(inv, "overflow", "zero capacity, one bit", 0, {bit(1)});
    add(inv, "overflow", "zero capacity, widest field", 0, {wide(kOnes)});

    for (const unsigned cap : {1U, 7U, 8U, 9U, 16U}) {
        const std::string c = "capacity " + num(cap) + ": ";
        add(inv, "exact_fit", c + "exactly " + num(cap * 8) + " bits as bytes", cap,
            byte_fields(cap));
        add(inv, "overflow", c + num(cap * 8) + " bits then one more bit", cap,
            cat(byte_fields(cap), {bit(1)}));
        add(inv, "overflow", c + num(cap * 8 - 1) + " single bits then align (fits)", cap,
            cat(rep(bit(1), cap * 8 - 1), {align()}));
        add(inv, "overflow", c + "one bit over, then align", cap,
            cat(rep(bit(1), cap * 8 + 1), {align()}));
        add(inv, "end_mark", c + "exactly full then end mark (overflows)", cap, byte_fields(cap),
            true);
        add(inv, "end_mark", c + "one bit short of full then end mark (fits)", cap,
            rep(bit(1), cap * 8 - 1), true);
        add(inv, "end_mark", c + "byte aligned data minus one byte then end mark", cap,
            byte_fields(cap - 1), true);
    }
}

inline void add_cases_2(Inventory &inv) {
    add(inv, "overflow", "capacity 7: 56 + 1 bits", 7, {wide(kOnes), bit(1)});
    add(inv, "overflow", "capacity 8: field straddles the end", 8,
        {wide(kOnes), bits(4, 0xF), bits(8, 0xAB)});
    add(inv, "overflow", "capacity 12: keeps writing after overflow", 12,
        rep(wide(kAlternating), 5));
    Ops mix;
    for (unsigned n = 1; n < 40; ++n) {
        mix.push_back(bits(n, kAlternating));
    }
    add(inv, "fast_path", "capacity 39, long mix", 39, mix);
    add(inv, "alignment", "capacity 3: bit, align, bit, align, field", 3,
        {bit(1), align(), bit(1), align(), bits(8, 0xCC)});
}

inline void add_cases_3(Inventory &inv) {
    for (const unsigned n : {0U, 1U, 2U, 8U, 16U, 32U, 56U}) {
        const std::uint64_t min = n == 0 ? 0 : std::uint64_t{1} << (n - 1U);
        add(inv, "signed", "capacity 20: width " + num(n) + " min, max, -1", 20,
            {sbits(n, min), sbits(n, n == 0 ? 0 : min - 1U), sbits(n, mask(n))});
    }
    add(inv, "signed", "capacity 3: signed overflowing the end", 3,
        {sbits(56, kOnes), sbits(9, 0x100)});

    for (const unsigned count : {0U, 1U, 55U, 56U, 57U, 111U, 112U, 200U, 255U}) {
        add(inv, "unary", "capacity 39: unary " + num(count), 39, {unary(count)});
        add(inv, "unary", "capacity 5: unary " + num(count) + " may overflow", 5,
            {bit(1), unary(count), unary(count)});
    }
    add(inv, "unary", "capacity 39: unary 255 twice (512 bits do not fit: overflows)", 39,
        {unary(255), unary(255)});
    add(inv, "unary", "capacity 2: unary exactly 15 fits", 2, {unary(15)});
    add(inv, "unary", "capacity 2: unary 16 overflows", 2, {unary(16)});
}

inline void add_cases_4(Inventory &inv) {
    Bytes zero_to_seven;
    Bytes one_to_eleven;
    for (unsigned i = 0; i < 8; ++i) {
        zero_to_seven.push_back(static_cast<std::uint8_t>(i));
    }
    for (unsigned i = 1; i <= 11; ++i) {
        one_to_eleven.push_back(static_cast<std::uint8_t>(i));
    }
    add(inv, "bytes", "capacity 8: aligned block fits exactly", 8, {block(zero_to_seven)});
    add(inv, "bytes", "capacity 11: 11 bytes in one call", 11, {block(one_to_eleven)});
    add(inv, "bytes", "capacity 5: block does not fit (partial copy)", 5, {block(one_to_eleven)});
    add(inv, "bytes", "capacity 5: unaligned block refused", 5, {bit(1), block({1, 2})});
    add(inv, "bytes", "capacity 5: unaligned then aligned block", 5,
        {bit(1), block({0xAA}), align(), block({0xBB, 0xCC})});
    add(inv, "bytes", "capacity 6: empty blocks everywhere", 6,
        {block({}), bit(1), block({}), align(), block({})});
    add(inv, "bytes", "capacity 20: blocks and fields", 20,
        {block({1, 2}), bits(8, 0x77), block({3}), bits(12, 0xABC), align(), block({4, 5, 6})});
    add(inv, "bytes", "capacity 4: bytes after overflow", 4,
        {wide(kOnes), block({0xEE, 0xEE}), align(), block({1}), block({})});
    add(inv, "end_mark", "capacity 10: mixed content with end mark", 10,
        {sbits(9, 0x100), unary(20), block({0x55})}, true);
}

inline void add_cases(Inventory &inv) {
    add_cases_1(inv);
    add_cases_2(inv);
    add_cases_3(inv);
    add_cases_4(inv);
}

/// Cases whose input is built by hand because their lengths are not coherent (or the input is
/// shorter than its header): the serializer cannot produce them.
inline void add_incoherent(Inventory &inv) {
    namespace f = inputfmt;
    namespace fmt = inputfmt::bitio_writer;
    const char *name = "fuzz_bitio_writer";
    inv.add(name, "incoherent", "empty input (no header)", {});
    Bytes claims;
    f::put(claims, 0, fmt::kHeader, 20);
    f::put(claims, 1, fmt::kOpcode, static_cast<unsigned>(Kind::Bytes));
    f::put(claims, 1, fmt::kBytesLength, fmt::kMaxBytes);
    claims.insert(claims.end(), {0xAB, 0xCD, 0xEF});
    inv.add(name, "incoherent", "bytes record claims 11 bytes, only 3 remain", claims);
    Bytes cut;
    f::put(cut, 0, fmt::kHeader, 20);
    f::put(cut, 1, fmt::kOpcode, static_cast<unsigned>(Kind::Bits56));
    f::put(cut, 1, f::Field{.offset = 1, .size = 2}, 0xFFFF);
    inv.add(name, "incoherent", "56-bit record cut after 2 of its 7 value bytes", cut);
}

} // namespace writer

} // namespace gen

#endif // COMMON_MAIN_GEN_WRITER_HPP
