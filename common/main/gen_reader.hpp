// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Cases of fuzz_bitio_reader for the sample generator. Tool code: the STL is used freely.
#ifndef COMMON_MAIN_GEN_READER_HPP
#define COMMON_MAIN_GEN_READER_HPP

#include "../fuzz/format_bitio_reader.hpp"
#include "gen_samples.hpp"

namespace gen {

namespace reader {

using Kind = inputfmt::bitio_reader::Kind;
using Step = inputfmt::bitio_reader::Step;
using Input = inputfmt::bitio_reader::Input;
using Bytes = std::vector<std::uint8_t>;
using Steps = std::vector<Step>;

/// Step constructors, named after what the forward reader does.
inline Step read_bit() { return Step{.kind = Kind::ReadBit, .argument = 0}; }
inline Step read(unsigned n) { return Step{.kind = Kind::ReadBits, .argument = n}; }
inline Step align() { return Step{.kind = Kind::Align, .argument = 0}; }
inline Step read56() { return Step{.kind = Kind::Read56, .argument = 0}; }
inline Step peek(unsigned n) { return Step{.kind = Kind::Peek, .argument = n}; }
inline Step skip(unsigned n) { return Step{.kind = Kind::Skip, .argument = n}; }
inline Step peek_skip(unsigned n) { return Step{.kind = Kind::PeekSkip, .argument = n}; }
inline Step sread(unsigned n) { return Step{.kind = Kind::Signed, .argument = n}; }
inline Step unary() { return Step{.kind = Kind::Unary, .argument = 0}; }
inline Step seek(unsigned argument) { return Step{.kind = Kind::Seek, .argument = argument}; }
inline Step read_bytes(unsigned count) { return Step{.kind = Kind::ReadBytes, .argument = count}; }
inline Step rewind() { return Step{.kind = Kind::Rewind, .argument = 0}; }

/// Concatenates step lists.
inline Steps cat(Steps a, const Steps &b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

/// @param[in] step a step.
/// @param[in] times repetitions.
/// @return the step repeated.
inline Steps rep(const Step &step, unsigned times) { return Steps(times, step); }

/// Adds one case, checking that the serialized bytes parse back to the same input.
///
/// @param[in,out] inv the inventory.
/// @param[in] folder subfolder.
/// @param[in] description one line.
/// @param[in] stream the stream (at most 255 bytes).
/// @param[in] steps the read script.
inline void add(Inventory &inv, const std::string &folder, const std::string &description,
                const Bytes &stream, const Steps &steps) {
    const Input in{.stream = stream, .steps = steps};
    Bytes bytes = inputfmt::bitio_reader::serialize(in);
    const auto parsed = inputfmt::bitio_reader::parse(bytes);
    inputfmt::require(parsed.has_value() && *parsed == in);
    inv.add("fuzz_bitio_reader", folder, description, std::move(bytes));
}

inline Bytes pattern8() { return {0xA5, 0x5A, 0xC3, 0x3C, 0x0F, 0xF0, 0x81, 0x18}; }
inline Bytes pattern10() {
    Bytes b = pattern8();
    b.push_back(0x7E);
    b.push_back(0xE7);
    return b;
}
inline Bytes repeat(const Bytes &b, unsigned times) {
    Bytes out;
    for (unsigned i = 0; i < times; ++i) {
        out.insert(out.end(), b.begin(), b.end());
    }
    return out;
}
inline Bytes zeros(unsigned count) { return Bytes(count, 0); }

inline void add_cases_1(Inventory &inv) {
    add(inv, "empty", "empty stream, one bit read", {}, {read_bit()});
    add(inv, "empty", "empty stream, align then 56 bits", {}, {align(), read56()});
    add(inv, "empty", "empty stream, zero-width read", {}, {read(0)});
    add(inv, "empty", "no script at all", {0xA5}, {});
    add(inv, "empty", "empty stream: peek, skip, signed, unary, seek, bytes, rewind", {},
        {peek(5), skip(3), sread(4), unary(), seek(0), seek(255), read_bytes(0), read_bytes(3),
         rewind(), peek_skip(9)});

    add(inv, "exact_fit", "1 byte, 8 single bits then one more", {0xA5}, rep(read_bit(), 9));
    add(inv, "exact_fit", "1 byte as 8-bit field then 1-bit field", {0xA5}, {read(8), read_bit()});
    add(inv, "exact_fit", "7 bytes as 56-bit field then 1 bit", {1, 2, 3, 4, 5, 6, 7},
        {read56(), read_bit()});
    add(inv, "exact_fit", "8 bytes: 56 + 8 bits then overrun", {1, 2, 3, 4, 5, 6, 7, 8},
        {read56(), read(8), read_bit()});
    add(inv, "exact_fit", "9 bytes: 56 + 16 bits",
        {0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89}, {read56(), read(16)});
    add(inv, "exact_fit", "16 bytes all ones read 56 x 3", Bytes(16, 0xFF), rep(read56(), 3));

    add(inv, "overrun", "3 bytes, 56-bit read (truncated)", {0x81, 0x42, 0x24}, {read56()});
    add(inv, "overrun", "3 bytes, 56-bit read twice", {0xFF, 0xFF, 0xFF},
        {read56(), read56(), read_bit()});
    Steps walking;
    for (const unsigned n : {1U, 2U, 3U, 5U, 8U, 13U, 21U, 34U, 56U, 56U}) {
        walking.push_back(read(n));
    }
    add(inv, "overrun", "12 bytes, widths walking through the end",
        repeat({0xFF, 0x01, 0x80, 0x7E}, 3), walking);

    add(inv, "alignment", "align on empty script start", {0xF0, 0x0F},
        {align(), read_bit(), align(), read_bit(), align()});
    add(inv, "alignment", "3 bits then align then field", {0xE7, 0x18, 0x99},
        {read(3), align(), read(12)});
    add(inv, "alignment", "7 bits, align at last bit of byte", {0xFF, 0x80},
        {read(7), align(), read_bit(), align()});
    add(inv, "alignment", "align at the end of the buffer after partial byte", {0xFF},
        {read(5), align(), align(), read_bit()});
    add(inv, "alignment", "align after overrun", {0xFF}, {read(8), read_bit(), align(), align()});

    Steps widths11;
    for (unsigned n = 1; n <= 11; ++n) {
        widths11.push_back(read(n));
    }
    add(inv, "pattern", "8 bytes pattern, widths 1..11", pattern8(), widths11);
    Bytes dense17;
    for (unsigned i = 0; i < 17; ++i) {
        dense17.push_back(static_cast<std::uint8_t>((i * 37U + 11U) & 255U));
    }
    Steps all_widths;
    for (unsigned n = 0; n <= 56; ++n) {
        all_widths.push_back(read(n));
    }
    add(inv, "pattern", "17 bytes all widths 0..56", dense17, all_widths);

    for (unsigned k = 0; k < 8; ++k) {
        add(inv, "backward_mark", "single byte, end mark at bit " + num(k),
            {static_cast<std::uint8_t>(0x80U >> k)}, {read_bit(), read_bit(), read(7)});
    }
    for (unsigned k = 0; k < 8; ++k) {
        const auto last = static_cast<std::uint8_t>((0xFFU << k) & 0xFFU);
        char hex[8];
        static_cast<void>(std::snprintf(hex, sizeof hex, "0x%02X", static_cast<unsigned>(last)));
        add(inv, "backward_mark", std::string("two bytes, last byte ") + hex, {0xA5, last},
            {read(9), read_bit(), read(8), read56()});
    }
    add(inv, "backward_mark", "invalid: last byte zero", {0xFF, 0x00},
        {read_bit(), read(8), read56()});
    add(inv, "backward_mark", "invalid: all zero", {0, 0, 0}, {read(16)});
    add(inv, "backward_mark", "empty buffer backward", {}, {read56()});

    for (const unsigned size : {6U, 7U, 8U, 9U, 10U}) {
        for (const std::uint8_t mark :
             {std::uint8_t{0x01}, std::uint8_t{0x80}, std::uint8_t{0x10}}) {
            Bytes stream;
            for (unsigned i = 0; i + 1 < size; ++i) {
                stream.push_back(static_cast<std::uint8_t>((i * 53U + 7U) & 255U));
            }
            stream.push_back(mark);
            char hex[8];
            static_cast<void>(
                std::snprintf(hex, sizeof hex, "0x%02X", static_cast<unsigned>(mark)));
            add(inv, "backward_window",
                num(size) + " bytes, last byte " + hex + ": windows around 57 bits left", stream,
                {read56(), read_bit(), read56(), read(7), read56(), read_bit(), read_bit()});
        }
    }
    Bytes dense16(16, 0xFF);
    dense16.back() = 0x80;
    add(inv, "backward_window", "read 56 until start, 16 bytes dense", dense16, rep(read56(), 4));
    add(inv, "backward_window", "read single bits to the start and beyond", {0xB6, 0x4D, 0x01},
        rep(read_bit(), 20));
    add(inv, "backward_window", "zero-width reads", {0xB6, 0x01}, {read(0), read_bit(), read(0)});
}

inline void add_cases_2(Inventory &inv) {
    Steps peek_skip_widths;
    for (unsigned n = 0; n < 56; n += 5) {
        peek_skip_widths.push_back(peek_skip(n));
    }
    add(inv, "peek_skip", "peek then skip, widths 0..56 on 10 bytes", pattern10(),
        peek_skip_widths);
    add(inv, "peek_skip", "peek does not consume: peek 56 three times then read", pattern10(),
        {peek(56), peek(56), peek(56), read56(), peek(30)});
    add(inv, "peek_skip", "peek past the end is zero padded and not an overrun", {0xFF, 0x81},
        {read(10), peek(56), peek(0), peek(7)});
    add(inv, "peek_skip", "peek exactly at the end", {0xFF, 0x81}, {read(16), peek(1), peek(56)});
    add(inv, "peek_skip", "skip past the end sets overrun", {0xFF}, {skip(4), skip(5), peek(3)});
    add(inv, "peek_skip", "skip 56 from a fresh reader on a long stream", pattern10(),
        {skip(56), peek(24), skip(24)});
    add(inv, "peek_skip", "skip 0 and peek 0", pattern10(), {skip(0), peek(0), peek_skip(0)});
    Steps loop12;
    for (unsigned i = 0; i < 12; ++i) {
        loop12.push_back(peek(12));
        loop12.push_back(skip(7));
    }
    add(inv, "peek_skip", "prefix decode loop: peek 12 skip 7 repeated", repeat(pattern10(), 2),
        loop12);
    Steps loop5;
    for (unsigned i = 0; i < 5; ++i) {
        loop5.push_back(peek(12));
        loop5.push_back(skip(9));
    }
    add(inv, "peek_skip", "prefix decode near the end: peek 12 skip 9", {0xA5, 0x5A, 0xC3}, loop5);

    add(inv, "signed", "widths 1,2,3,8,9 on pattern", {0x80, 0x7F, 0xFF, 0x00, 0x81, 0x7E},
        {sread(1), sread(2), sread(3), sread(8), sread(9), sread(0), sread(5)});
    add(inv, "signed", "56-bit min (0x80 00...) then max",
        {0x80, 0, 0, 0, 0, 0, 0, 0x7F, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}, {sread(56), sread(56)});
    Bytes sign_ones(7, 0xFF);
    sign_ones.insert(sign_ones.end(), 7, 0x00);
    add(inv, "signed", "56-bit all ones is -1 and all zero is 0", sign_ones,
        {sread(56), sread(56), sread(56)});
    add(inv, "signed", "sign bit past the end (zero)", {0xFF}, {read(5), sread(8), sread(3)});
}

inline void add_cases_3(Inventory &inv) {
    add(inv, "unary", "all-ones stream: every code is 0", {0xFF, 0xFF}, rep(unary(), 17));
    Bytes eight_zero_one = zeros(7);
    eight_zero_one.push_back(0x01);
    add(inv, "unary", "single 1 bit at the end of 8 zero bytes", eight_zero_one, rep(unary(), 2));
    Bytes eight_zero_80 = zeros(7);
    eight_zero_80.push_back(0x80);
    add(inv, "unary", "single 1 bit at the start of last byte (MSB first) after 7 zero bytes",
        eight_zero_80, rep(unary(), 2));
    for (const unsigned count : {0U, 1U, 6U, 7U, 8U, 9U, 14U, 15U, 16U}) {
        Bytes stream = zeros(count);
        stream.push_back(0x18);
        stream.push_back(0xFF);
        add(inv, "unary", num(count) + " zero bytes then 0x18 then 0xFF", stream, rep(unary(), 3));
    }
    add(inv, "unary", "unterminated: all zero stream", zeros(5),
        {unary(), unary(), read_bit(), unary()});
    add(inv, "unary", "unterminated 1 byte then overrun reads", {0x00}, rep(unary(), 3));
    add(inv, "unary", "unterminated after 3 bits", {0x00, 0x00}, {read(3), unary(), align()});
    add(inv, "unary", "unary at the very end then past the end", {0x01},
        {read(7), unary(), unary()});
    Bytes long_one = zeros(23);
    long_one.push_back(0x01);
    add(inv, "unary", "long zeros across several words, 1 in last bit", long_one, {unary()});
    Bytes long_80 = zeros(23);
    long_80.push_back(0x80);
    add(inv, "unary", "long zeros across several words, 1 in first bit of last byte", long_80,
        {unary()});
    Bytes refill = {0xF0};
    refill.insert(refill.end(), 9, 0x00);
    refill.push_back(0x04);
    refill.push_back(0x00);
    add(inv, "unary", "unary after reading some bits, zeros across a refill", refill,
        {read(4), unary(), unary()});
    add(inv, "unary", "unary right after a peek (accumulator already holds 56 bits or more)",
        pattern10(), {peek(1), unary(), peek(1), unary(), peek(56), unary(), unary()});
}

inline void add_cases_4(Inventory &inv) {
    add(inv, "seek", "seek 0 on a fresh reader", pattern10(), {seek(0), read56()});
    add(inv, "seek", "seek forward, read, rewind, read", pattern10(),
        {seek(100), read(20), rewind(), read(20)});
    add(inv, "seek", "seek to exactly size_bits (255 maps beyond: use sizes)", {0xFF, 0x00},
        {seek(255), read_bit()});
    add(inv, "seek", "seek out of range leaves the reader unchanged", pattern10(),
        {read(13), seek(255), read(5)});
    for (const unsigned argument : {1U, 2U, 31U, 32U, 64U, 127U, 128U, 200U, 254U}) {
        add(inv, "seek", "seek argument " + num(argument) + " then read 9 bits", pattern10(),
            {seek(argument), read(9), seek(argument), peek(9)});
    }
    add(inv, "seek", "seek clears an overrun", {0xFF}, {read(8), read_bit(), seek(0), read(8)});
    add(inv, "seek", "rewind after overrun", {0xFF, 0x00},
        {read(16), read_bit(), rewind(), read(16)});
    add(inv, "seek", "seek within last byte (non multiple of 8)", {0xA5, 0x5A, 0xC3},
        {seek(250), read(3), seek(0), read(2)});

    add(inv, "read_bytes", "aligned, exact fit", pattern10(), {read_bytes(8), read_bytes(2)});
    add(inv, "read_bytes", "aligned, partial block does not fit (zero filled, overrun)",
        pattern10(), {read_bytes(8), read_bytes(8)});
    add(inv, "read_bytes", "empty block at start and at end", {0xA5, 0x5A},
        {read_bytes(0), read_bytes(2), read_bytes(0), read_bytes(1), read_bytes(0)});
    add(inv, "read_bytes", "unaligned is refused and changes nothing", pattern10(),
        {read(3), read_bytes(4), read(5), read_bytes(4)});
    add(inv, "read_bytes", "after align", pattern10(),
        {read(3), align(), read_bytes(5), read_bit()});
    add(inv, "read_bytes", "read_bytes after overrun", {0xFF},
        {read(8), read_bit(), align(), read_bytes(0), read_bytes(3)});
    add(inv, "read_bytes", "blocks interleaved with fields on a long stream",
        repeat(pattern10(), 3),
        {read_bytes(3), read(8), read_bytes(8), read(4), align(), read_bytes(8), unary()});
    add(inv, "read_bytes", "empty stream, empty block", {}, {read_bytes(0)});
}

inline void add_cases_5(Inventory &inv) {
    Bytes marked = pattern8();
    marked.push_back(0x7E);
    marked.push_back(0x08);

    add(inv, "backward_peek", "backward peek then skip with mark in last byte", marked,
        {peek_skip(12), peek_skip(12), peek(56), skip(40), peek(30), skip(30), peek_skip(7)});
    add(inv, "backward_peek", "backward signed", {0x80, 0x7F, 0xFF, 0x00, 0x81, 0x7E, 0x10},
        {sread(8), sread(8), sread(3), sread(1), sread(0), sread(30), sread(56)});
    add(inv, "backward_peek", "backward peek exactly at start", {0xFF, 0x40},
        {peek(9), skip(9), peek(1), peek(56), skip(1)});
    add(inv, "backward_peek", "backward skip past start", {0x11, 0x20},
        {skip(56), peek(4), skip(3)});
    add(inv, "backward_peek", "backward peek on invalid stream", {0xFF, 0x00},
        {peek(8), skip(1), sread(4)});
}

inline void add_cases(Inventory &inv) {
    add_cases_1(inv);
    add_cases_2(inv);
    add_cases_3(inv);
    add_cases_4(inv);
    add_cases_5(inv);
}

/// Cases whose input is built by hand because their lengths are not coherent (or the input is
/// shorter than its header): the serializer cannot produce them.
inline void add_incoherent(Inventory &inv) {
    namespace f = inputfmt;
    namespace fmt = inputfmt::bitio_reader;
    const char *name = "fuzz_bitio_reader";
    inv.add(name, "incoherent", "empty input (no header)", {});
    Bytes longer;
    f::put(longer, 0, fmt::kLength, 255);
    longer.insert(longer.end(), {0xA5, 0x5A, 0xC3, 0x3C});
    inv.add(name, "incoherent", "length 255 but only 4 bytes follow (no script)", longer);
    Bytes clipped;
    f::put(clipped, 0, fmt::kLength, 6);
    clipped.insert(clipped.end(), {0xA5, 0x5A, 0xC3});
    clipped.push_back(static_cast<std::uint8_t>(fmt::Kind::Read56));
    clipped.push_back(0);
    inv.add(name, "incoherent", "length 6 but only 5 bytes follow: the script is swallowed",
            clipped);
    Bytes half;
    f::put(half, 0, fmt::kLength, 1);
    half.push_back(0xA5);
    f::put(half, half.size(), fmt::kOpcode, static_cast<unsigned>(fmt::Kind::ReadBits));
    inv.add(name, "incoherent", "last step has an opcode and no argument byte", half);
}

} // namespace reader

} // namespace gen

#endif // COMMON_MAIN_GEN_READER_HPP
