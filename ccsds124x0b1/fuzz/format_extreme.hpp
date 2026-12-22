// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_extreme: a run of the compressor with F at or just below its maximum. The
// vectors are made from a few bytes, so that the files stay tiny. The harness turns the input into
// the format of fuzz_encoder (format_encoder.hpp).
//
//   0      below     F = 65535 - below, so 65280 to 65535
//   1-4    mask      a word: M0 is that word repeated
//   5-8    seed      for the pseudo-random changes
//   9...   cycles, up to the end of the input (and at most kMaxCycles), two bytes each:
//     0    control   R_t = bits 0-2, p_t = bit 4, f_t = bit 5, r_t = bit 6; f_t and r_t become 1
//                    when t <= R_t (3.3.2)
//     1    change    bits 0-2: how I_t comes from I_(t-1) (F zeros before the first):
//                    0 as it was; 1 to 4 XOR a repeated word: 0xFFFFFFFF, 0x55555555,
//                    0x33333333, 0xAAAAAAAA; 5 XOR a repeated pseudo-random word; 6 XOR
//                    pseudo-random bits, one pseudo-random word for each 32 bits; 7 bits 0 and
//                    F-1 inverted
//
// Numbers are little endian. Parsing never fails: bytes past the end read as zero.
#ifndef CCSDS124X0B1_FUZZ_FORMAT_EXTREME_HPP
#define CCSDS124X0B1_FUZZ_FORMAT_EXTREME_HPP

#include "format_encoder.hpp"
#include "format_vector.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::extreme {

inline constexpr Field kBelow{.offset = 0, .size = 1};
inline constexpr Field kMask{.offset = 1, .size = 4};
inline constexpr Field kSeed{.offset = 5, .size = 4};
inline constexpr std::size_t kHeaderSize = 9;
static_assert(tiles(std::array{kBelow, kMask, kSeed}, kHeaderSize));

inline constexpr std::size_t kCycleSize = 2;
inline constexpr std::size_t kMaxCycles = 24;
static_assert(kMaxCycles <= encoder::max_cycles(encoder::kMaxLength));

/// One cycle as the input states it.
struct Cycle {
    std::uint8_t control = 0;
    std::uint8_t change = 0; ///< 0 to 7
};

/// @return the control byte of a cycle.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of 3.3.2
[[nodiscard]] constexpr std::uint8_t control(unsigned robustness, unsigned p, unsigned f,
                                             unsigned r) {
    return static_cast<std::uint8_t>(robustness | (p << 4U) | (f << 5U) | (r << 6U));
}

/// A linear congruential generator, so that a seed gives the same bits everywhere.
class Generator {
  public:
    /// @param[in] seed any number.
    explicit Generator(std::uint32_t seed) : state_(seed) {}

    /// @return the next 32 pseudo-random bits.
    std::uint32_t next() {
        const std::uint32_t high = step();
        const std::uint32_t low = step();
        return (high << 16U) | low;
    }

  private:
    std::uint32_t step() {
        state_ = state_ * 1664525U + 1013904223U;
        return state_ >> 16U;
    }

    std::uint32_t state_;
};

/// @param[in] length F.
/// @param[in,out] previous I_(t-1), replaced by I_t.
/// @param[in] change how I_t comes from I_(t-1), 0 to 7.
/// @param[in,out] random the generator.
/// @return the vector record of format_vector.hpp that makes I_t from I_(t-1).
[[nodiscard]] inline std::vector<std::uint8_t> change_record(std::uint32_t length,
                                                             vector_spec::Bits &previous,
                                                             unsigned change, Generator &random) {
    constexpr std::array<std::uint32_t, 5> kWords{0U, 0xFFFFFFFFU, 0x55555555U, 0x33333333U,
                                                  0xAAAAAAAAU};
    std::vector<std::uint8_t> record;
    if (change < 5U) {
        vector_spec::append_xor(record, kWords[change]);
    } else if (change == 5U) {
        vector_spec::append_xor(record, random.next());
    } else if (change == 6U) {
        vector_spec::Bits input = previous;
        std::uint32_t word = 0;
        for (std::size_t i = 0; i < input.size(); ++i) {
            if (i % 32 == 0) {
                word = random.next();
            }
            input[i] = input[i] != (((word >> (i % 32)) & 1U) != 0);
        }
        vector_spec::append_raw(record, input);
    } else {
        vector_spec::append_flips(record, {0U, static_cast<std::uint16_t>(length - 1U)});
    }
    // The new vector, found with the reader of the format itself.
    vector_spec::Cursor cursor(record);
    previous = vector_spec::read_vector(cursor, previous);
    return record;
}

/// Turns any byte string into an input of fuzz_encoder.
///
/// @param[in] data the input, possibly empty.
/// @return the bytes of the input of fuzz_encoder that it stands for.
[[nodiscard]] inline std::vector<std::uint8_t>
to_encoder_input(std::span<const std::uint8_t> data) {
    const auto length = encoder::kMaxLength - static_cast<std::uint32_t>(get(data, 0, kBelow));
    std::vector<std::uint8_t> mask;
    vector_spec::append_fill(mask, static_cast<std::uint32_t>(get(data, 0, kMask)));
    encoder::Builder builder(length, mask);
    Generator random(static_cast<std::uint32_t>(get(data, 0, kSeed)));
    vector_spec::Bits previous(length, false);
    const Region cycles = tail_region(data.size(), kHeaderSize);
    for (std::size_t t = 0; t < kMaxCycles && t * kCycleSize < cycles.size; ++t) {
        const std::size_t at = cycles.start + t * kCycleSize;
        const auto bits = static_cast<unsigned>(get(data, at, vector_spec::kByte));
        const auto change = static_cast<unsigned>(get(data, at + 1, vector_spec::kByte)) % 8U;
        encoder::Params params;
        params.robustness = bits & 7U;
        params.new_mask = (bits & 0x10U) != 0;
        const bool start = t <= params.robustness;
        params.send_mask = start || (bits & 0x20U) != 0;
        params.uncompressed = start || (bits & 0x40U) != 0;
        builder.cycle(params, change_record(length, previous, change, random));
    }
    return builder.bytes();
}

/// Builds the bytes of an input, for the case generator.
///
/// @param[in] length F, 65280 to 65535.
/// @param[in] mask the word that makes M0.
/// @param[in] seed the seed.
/// @param[in] cycles at most kMaxCycles.
/// @return the bytes of the input file.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of the format
[[nodiscard]] inline std::vector<std::uint8_t> build(std::uint32_t length, std::uint32_t mask,
                                                     std::uint32_t seed,
                                                     const std::vector<Cycle> &cycles) {
    require(length <= encoder::kMaxLength && encoder::kMaxLength - length <= 255U);
    require(cycles.size() <= kMaxCycles);
    std::vector<std::uint8_t> bytes;
    put(bytes, 0, kBelow, encoder::kMaxLength - length);
    put(bytes, 0, kMask, mask);
    put(bytes, 0, kSeed, seed);
    for (const Cycle &cycle : cycles) {
        bytes.push_back(cycle.control);
        bytes.push_back(cycle.change);
    }
    return bytes;
}

} // namespace inputfmt::extreme

#endif // CCSDS124X0B1_FUZZ_FORMAT_EXTREME_HPP
