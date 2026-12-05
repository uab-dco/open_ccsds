// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The segment header of CCSDS 122.0-B-2 (4.2) written and read literally, as strings of '0' and
// '1' characters, bit 0 first, field by field as in tables 4-4 to 4-7 and the clauses 4.2.2 to
// 4.2.5, for the harness fuzz_header to compare with the core. It shares no code with the core and
// is typed from the same text as the core, so it protects the core against slips of the
// bit-level code, not against a misreading of the standard. Test code, not library code.
#ifndef CCSDS122X0B2_FUZZ_LITERAL_HEADER_HPP
#define CCSDS122X0B2_FUZZ_LITERAL_HEADER_HPP

#include "format_header.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace literal122 {

using inputfmt::header::Fields;

/// The three outcomes of reading.
enum class ReadStatus { Ok, Truncated, Invalid };

/// @param[in] f a header.
/// @return the header with the fields of the absent parts (and PadRows when it is not the last
/// segment) set to zero, which is what a reader reports for them.
inline Fields canonical(Fields f) {
    if (!f.end) {
        f.pad_rows = 0;
    }
    if (!f.part2) {
        f.limit = 0;
        f.dc_stop = false;
        f.plane = 0;
        f.stage = 0;
        f.use_fill = false;
    }
    if (!f.part3) {
        f.blocks = 0;
        f.opt_dc = false;
        f.opt_ac = false;
    }
    if (!f.part4) {
        f.integer = false;
        f.is_signed = false;
        f.pixel_depth = 0;
        f.width = 0;
        f.transpose = false;
        f.word_bytes = 0;
        f.custom = false;
        f.weights = {};
    }
    return f;
}

/// The ranges of 4.2 and 3.2.1, and the rules that tie the parts together, as printed.
///
/// @param[in] f a header.
/// @return whether it is a header that a compressor can produce.
inline bool valid(const Fields &f) {
    if (f.bit_depth_dc < 1 || f.bit_depth_dc > 32 || f.bit_depth_ac > 31 || f.pad_rows > 7 ||
        (!f.end && f.pad_rows != 0)) {
        return false;
    }
    if (f.part2) {
        // The limit leaves room for a byte after the header that is written.
        const std::uint32_t header_size =
            3 + (f.end ? 1U : 0U) + 5 + (f.part3 ? 3U : 0U) + (f.part4 ? 8U : 0U);
        if (f.limit <= header_size || f.limit > (1U << 27) || f.plane > 31 || f.stage > 3) {
            return false;
        }
    }
    if (f.part3) {
        if (f.blocks < 1 || f.blocks > (1U << 20) || (!f.end && f.blocks < 16)) {
            return false;
        }
    }
    if (f.part4) {
        const unsigned limit = f.integer ? 25 : (f.is_signed ? 28 : 27);
        if (f.pixel_depth < 1 || f.pixel_depth > limit || f.width < 17 || f.width > (1U << 20) ||
            f.word_bytes < 1 || f.word_bytes > 8) {
            return false;
        }
        // cppcheck-suppress useStlAlgorithm
        for (const unsigned w : f.weights) {
            if (w > 3 || (!f.custom && w != 0)) {
                return false;
            }
        }
        if (f.part2 && f.limit % f.word_bytes != 0) {
            return false;
        }
    }
    return true;
}

/// Appends a number of `width` bits, most significant first.
///
/// @param[in,out] bits the string being built.
/// @param[in] value the number.
/// @param[in] width the number of bits.
inline void append(std::string &bits, std::uint64_t value, unsigned width) {
    for (unsigned i = 0; i < width; ++i) {
        bits.push_back(((value >> (width - 1 - i)) & 1U) != 0U ? '1' : '0');
    }
}

/// The CodeWordLength field of 4.2.5.2.8.
///
/// @param[in] bytes 1 to 8.
/// @return the three bits.
inline const char *code_word_bits(unsigned bytes) {
    static constexpr const char *kBits[9] = {"",    "000", "010", "100", "110",
                                             "001", "011", "101", "111"};
    return kBits[bytes];
}

/// The header of 4.2 as a string of bits.
///
/// @param[in] f a valid header.
/// @return Part 1A, Part 1B if f.end, then the parts that are present.
inline std::string write_bits(const Fields &f) {
    std::string bits;
    append(bits, f.start ? 1 : 0, 1);     // 4.2.2.2.1
    append(bits, f.end ? 1 : 0, 1);       // 4.2.2.2.2
    append(bits, f.count, 8);             // 4.2.2.2.3: bits 2-9
    append(bits, f.bit_depth_dc % 32, 5); // 4.2.2.2.4: bits 10-14, modulo 32
    append(bits, f.bit_depth_ac, 5);      // 4.2.2.2.5: bits 15-19
    append(bits, 0, 1);                   // 4.2.2.2.6: bit 20, reserved
    append(bits, f.part2 ? 1 : 0, 1);     // bit 21
    append(bits, f.part3 ? 1 : 0, 1);     // bit 22
    append(bits, f.part4 ? 1 : 0, 1);     // bit 23
    if (f.end) {                          // 4.2.2.3
        append(bits, f.pad_rows, 3);
        append(bits, 0, 5);
    }
    if (f.part2) { // 4.2.3.2
        append(bits, f.limit % (1U << 27), 27);
        append(bits, f.dc_stop ? 1 : 0, 1);
        append(bits, f.plane, 5);
        append(bits, f.stage, 2);
        append(bits, f.use_fill ? 1 : 0, 1);
        append(bits, 0, 4);
    }
    if (f.part3) { // 4.2.4.2
        append(bits, f.blocks % (1U << 20), 20);
        append(bits, f.opt_dc ? 1 : 0, 1);
        append(bits, f.opt_ac ? 1 : 0, 1);
        append(bits, 0, 2);
    }
    if (f.part4) { // 4.2.5.2
        append(bits, f.integer ? 1 : 0, 1);
        append(bits, 0, 1);
        append(bits, f.pixel_depth > 16 ? 1 : 0, 1);
        append(bits, f.is_signed ? 1 : 0, 1);
        append(bits, f.pixel_depth % 16, 4);
        append(bits, f.width % (1U << 20), 20);
        append(bits, f.transpose ? 1 : 0, 1);
        bits += code_word_bits(f.word_bytes);
        append(bits, f.custom ? 1 : 0, 1);
        for (const unsigned w : f.weights) {
            append(bits, w, 2);
        }
        append(bits, 0, 11);
    }
    return bits;
}

/// @param[in] bits a string whose length is a multiple of 8.
/// @return the bytes.
inline std::vector<std::uint8_t> to_bytes(const std::string &bits) {
    std::vector<std::uint8_t> bytes;
    for (std::size_t i = 0; i < bits.size(); i += 8) {
        unsigned value = 0;
        for (std::size_t j = 0; j < 8; ++j) {
            value = value * 2 + (bits[i + j] == '1' ? 1U : 0U);
        }
        bytes.push_back(static_cast<std::uint8_t>(value));
    }
    return bytes;
}

/// @param[in] bytes any bytes.
/// @return their bits, as characters.
inline std::string to_bits(std::span<const std::uint8_t> bytes) {
    std::string bits;
    for (const std::uint8_t b : bytes) {
        append(bits, b, 8);
    }
    return bits;
}

/// What a reader finds.
struct ReadResult {
    ReadStatus status = ReadStatus::Truncated;
    Fields fields;
    std::size_t consumed = 0;
};

/// Reads a header from bytes, by the rules of 4.2: the flags of Part 1A say what follows; too few
/// bytes are "truncated"; reserved bits that are not zero, and values that no compressor can
/// produce, are "invalid".
///
/// @param[in] bytes the start of a segment.
/// @return the result.
inline ReadResult read_bits(std::span<const std::uint8_t> bytes) {
    const std::string bits = to_bits(bytes);
    const auto num = [&bits](std::size_t first, unsigned width) {
        unsigned long value = 0;
        for (unsigned i = 0; i < width; ++i) {
            value = value * 2 + (bits[first + i] == '1' ? 1UL : 0UL);
        }
        return value;
    };
    ReadResult result;
    if (bits.size() < 24) {
        return result;
    }
    Fields f;
    f.start = num(0, 1) != 0;
    f.end = num(1, 1) != 0;
    f.count = static_cast<unsigned>(num(2, 8));
    f.bit_depth_dc = static_cast<unsigned>(num(10, 5));
    if (f.bit_depth_dc == 0) {
        f.bit_depth_dc = 32;
    }
    f.bit_depth_ac = static_cast<unsigned>(num(15, 5));
    bool reserved = num(20, 1) != 0;
    f.part2 = num(21, 1) != 0;
    f.part3 = num(22, 1) != 0;
    f.part4 = num(23, 1) != 0;
    const std::size_t total =
        24 + (f.end ? 8U : 0U) + (f.part2 ? 40U : 0U) + (f.part3 ? 24U : 0U) + (f.part4 ? 64U : 0U);
    if (bits.size() < total) {
        return result;
    }
    std::size_t at = 24;
    if (f.end) {
        f.pad_rows = static_cast<unsigned>(num(at, 3));
        reserved = reserved || num(at + 3, 5) != 0;
        at += 8;
    }
    if (f.part2) {
        f.limit = static_cast<std::uint32_t>(num(at, 27));
        if (f.limit == 0) {
            f.limit = 1U << 27;
        }
        f.dc_stop = num(at + 27, 1) != 0;
        f.plane = static_cast<unsigned>(num(at + 28, 5));
        f.stage = static_cast<unsigned>(num(at + 33, 2));
        f.use_fill = num(at + 35, 1) != 0;
        reserved = reserved || num(at + 36, 4) != 0;
        at += 40;
    }
    if (f.part3) {
        f.blocks = static_cast<std::uint32_t>(num(at, 20));
        if (f.blocks == 0) {
            f.blocks = 1U << 20;
        }
        f.opt_dc = num(at + 20, 1) != 0;
        f.opt_ac = num(at + 21, 1) != 0;
        reserved = reserved || num(at + 22, 2) != 0;
        at += 24;
    }
    if (f.part4) {
        f.integer = num(at, 1) != 0;
        reserved = reserved || num(at + 1, 1) != 0;
        const bool extended = num(at + 2, 1) != 0;
        f.is_signed = num(at + 3, 1) != 0;
        const unsigned depth = static_cast<unsigned>(num(at + 4, 4));
        if (extended) {
            f.pixel_depth = depth == 0 ? 32 : 16 + depth;
        } else {
            f.pixel_depth = depth == 0 ? 16 : depth;
        }
        f.width = static_cast<std::uint32_t>(num(at + 8, 20));
        if (f.width == 0) {
            f.width = 1U << 20;
        }
        f.transpose = num(at + 28, 1) != 0;
        const std::string word = bits.substr(at + 29, 3);
        for (unsigned b = 1; b <= 8; ++b) {
            if (word == code_word_bits(b)) {
                f.word_bytes = b;
            }
        }
        f.custom = num(at + 32, 1) != 0;
        for (std::size_t i = 0; i < 10; ++i) {
            f.weights[i] = static_cast<unsigned>(num(at + 33 + 2 * i, 2));
        }
        reserved = reserved || num(at + 53, 11) != 0;
        at += 64;
    }
    result.fields = f;
    result.consumed = total / 8;
    result.status = (reserved || !valid(f)) ? ReadStatus::Invalid : ReadStatus::Ok;
    return result;
}

/// @param[in] f a header.
/// @return the positions of its reserved bits in the bit string of its bytes.
inline std::vector<std::size_t> reserved_positions(const Fields &f) {
    std::vector<std::size_t> positions = {20};
    std::size_t at = 24;
    if (f.end) {
        for (std::size_t i = 3; i < 8; ++i) {
            positions.push_back(at + i);
        }
        at += 8;
    }
    if (f.part2) {
        for (std::size_t i = 36; i < 40; ++i) {
            positions.push_back(at + i);
        }
        at += 40;
    }
    if (f.part3) {
        positions.push_back(at + 22);
        positions.push_back(at + 23);
        at += 24;
    }
    if (f.part4) {
        positions.push_back(at + 1);
        for (std::size_t i = 53; i < 64; ++i) {
            positions.push_back(at + i);
        }
    }
    return positions;
}

/// @param[in] f a header.
/// @return a line that lists its fields (the fields of an absent part are left out).
inline std::string text(const Fields &f) {
    const auto num = [](unsigned long long v) { return std::to_string(v); };
    std::string out = "start=" + num(f.start) + " end=" + num(f.end) + " count=" + num(f.count) +
                      " dc=" + num(f.bit_depth_dc) + " ac=" + num(f.bit_depth_ac);
    if (f.end) {
        out += " pad=" + num(f.pad_rows);
    }
    if (f.part2) {
        out += " p2(limit=" + num(f.limit) + " dcstop=" + num(f.dc_stop) + " bps=" + num(f.plane) +
               " ss=" + num(f.stage) + " fill=" + num(f.use_fill) + ")";
    }
    if (f.part3) {
        out +=
            " p3(s=" + num(f.blocks) + " optdc=" + num(f.opt_dc) + " optac=" + num(f.opt_ac) + ")";
    }
    if (f.part4) {
        out += std::string(" p4(dwt=") + (f.integer ? "int" : "float") +
               " signed=" + num(f.is_signed) + " depth=" + num(f.pixel_depth) +
               " width=" + num(f.width) + " transpose=" + num(f.transpose) +
               " cwl=" + num(f.word_bytes) + " custom=" + num(f.custom) + " w=";
        for (const unsigned w : f.weights) {
            out += num(w);
        }
        out += ")";
    }
    return out;
}

} // namespace literal122

#endif // CCSDS122X0B2_FUZZ_LITERAL_HEADER_HPP
