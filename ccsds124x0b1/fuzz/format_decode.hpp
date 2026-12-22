// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_decode: output vectors of any bits, as a decoder may receive them.
//
//   0-1    length    F that the decoder is given, 1 to 65535; 0: it has to learn F
//   2      memory    only with length 0: the vector length that the memory is sized for,
//                    0: 40 (holds up to 64), 1: 1000, 2: 4096, 3: 65535 (taken modulo 4)
//   3...   records, up to the end of the input (and at most max_records()), each one:
//     0      control   bits 0-4: output vectors lost before this one; bit 7: their number is
//                      unknown to the decoder
//     1-2    bits      n, the number of bits of the output vector, clamped to what is left
//     3...   ceil(n / 8) bytes, the first bit in the most significant bit of the first byte
//
// Parsing never fails: bytes past the end read as zero.
#ifndef CCSDS124X0B1_FUZZ_FORMAT_DECODE_HPP
#define CCSDS124X0B1_FUZZ_FORMAT_DECODE_HPP

#include "format_vector.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace inputfmt::decode {

inline constexpr std::size_t kMaxRecords = 256;
/// Bound on the memory vector length times the number of records.
inline constexpr std::size_t kMaxWork = std::size_t{1} << 22U;

struct Record {
    unsigned lost = 0;          ///< 0 to 31
    bool count_unknown = false; ///< the decoder is not told the number
    std::string bits;           ///< the output vector, '0' and '1' in transmission order
};

struct Input {
    std::uint32_t length = 0;  ///< F given to the decoder, or 0
    std::uint32_t largest = 0; ///< the vector length that the memory is sized for
    std::vector<Record> records;
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    constexpr std::uint32_t kMemory[] = {40, 1000, 4096, 65535};
    vector_spec::Cursor cursor(data);
    Input in;
    in.length = static_cast<std::uint32_t>(cursor.next(vector_spec::kHalf));
    const std::uint64_t memory = cursor.next(vector_spec::kByte);
    in.largest = in.length != 0 ? in.length : kMemory[memory % 4];
    const std::size_t most = std::min<std::size_t>(kMaxRecords, kMaxWork / in.largest);
    while (!cursor.at_end() && in.records.size() < most) {
        const auto control = static_cast<unsigned>(cursor.next(vector_spec::kByte));
        Record record;
        record.lost = control & 0x1FU;
        record.count_unknown = (control & 0x80U) != 0;
        const auto stated = static_cast<std::size_t>(cursor.next(vector_spec::kHalf));
        const std::size_t count = std::min(stated, 8 * cursor.rest().size());
        record.bits.reserve(count);
        std::uint64_t octet = 0;
        for (std::size_t i = 0; i < count; ++i) {
            if (i % 8 == 0) {
                octet = cursor.next(vector_spec::kByte);
            }
            record.bits.push_back(((octet >> (7 - i % 8)) & 1U) != 0 ? '1' : '0');
        }
        in.records.push_back(std::move(record));
    }
    return in;
}

/// Builds the bytes of an input, for the case generator.
class Builder {
  public:
    /// @param[in] length F given to the decoder, or 0.
    /// @param[in] memory 0 to 3, see above; used only with length 0.
    explicit Builder(std::uint32_t length, unsigned memory = 0) {
        vector_spec::append(bytes_, vector_spec::kHalf, length);
        bytes_.push_back(static_cast<std::uint8_t>(memory));
    }

    /// Adds an output vector.
    ///
    /// @param[in] bits its bits as '0' and '1' in transmission order; blanks are skipped.
    /// @param[in] lost output vectors lost before it, at most 31.
    /// @param[in] count_unknown the decoder is not told that number.
    /// @return this builder.
    Builder &record(std::string_view bits, unsigned lost = 0, bool count_unknown = false) {
        require(lost <= 31);
        std::string text;
        for (const char c : bits) {
            if (c != ' ') {
                require(c == '0' || c == '1');
                text.push_back(c);
            }
        }
        bytes_.push_back(static_cast<std::uint8_t>(lost | (count_unknown ? 0x80U : 0U)));
        vector_spec::append(bytes_, vector_spec::kHalf, text.size());
        std::uint8_t octet = 0;
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '1') {
                octet = static_cast<std::uint8_t>(octet | (0x80U >> (i % 8)));
            }
            if (i % 8 == 7 || i + 1 == text.size()) {
                bytes_.push_back(octet);
                octet = 0;
            }
        }
        return *this;
    }

    /// @return the bytes of the input file.
    [[nodiscard]] const std::vector<std::uint8_t> &bytes() const { return bytes_; }

  private:
    std::vector<std::uint8_t> bytes_;
};

} // namespace inputfmt::decode

#endif // CCSDS124X0B1_FUZZ_FORMAT_DECODE_HPP
