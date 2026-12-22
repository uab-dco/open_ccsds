// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_recovery: what happens to each output vector on the way to a decoder that
// also decodes backwards, how many it can keep, and a run of the compressor in the format of
// fuzz_encoder.
//
//   0      flags     bit 0: the decoder is not given F
//                    bit 1: each unit is filled with zeros to whole octets, except those that
//                    arrive without their last bit (fate 3)
//                    bit 2: a table of long gaps follows the changes
//   1      records   the number of output vectors that the decoder can keep, 0 to 255
//   2      n         bytes of the fate table, clamped to what is left
//   3...   fates     two bits per output vector, the first one in bits 0-1 of the first byte:
//                    0 received; 1 lost; 2 received, with the number of lost ones told as
//                    unknown; 3 received without its last bit. Output vectors past the table
//                    are received.
//   ...    m         the number of changes to units that follow, at most 16 (clamped)
//   ...    m changes of 3 bytes each:
//     0      index   the output vector, from 0
//     1      op      bit 0 = 0: bit (amount + 256 * (op / 4)) modulo the length of the unit is
//                      inverted: the unit is CORRUPTED, which no error detection saw
//                    bit 0 = 1: 1 + (amount modulo 16) bits are added at the end, all '0';
//                      with bit 1 of op set the first of them is '1'
//                    On a unit that arrives without its last bit (fate 3) the added bits stand
//                    where that bit was: such a unit counts as CORRUPTED too
//     2      amount
//   ...    only with bit 2 of the flags:
//     0      g        the number of long gaps that follow, at most 4 (clamped)
//     1...   g long gaps of 5 bytes each:
//       0      index   the output vector, from 0
//       1-4    count   little endian: this many more output vectors of the stream lie just
//                      before output vector `index`, all lost, and no index counts them. They
//                      are those of cycles with the input vector of the cycle before and
//                      p_t = 0. Such cycles leave the compressor as it was, so that every
//                      other output vector stays the same, when in the 16 output vectors before
//                      them the mask did not change and p_t was 0; a gap where that does not
//                      hold, index below 17 included, is ignored. Gaps with one index add up.
//                      A loss count above 2^32 - 1 cannot be told: it is told as unknown.
//   ...    an input of fuzz_encoder (format_encoder.hpp), up to the end
//
// Fates, changes and long gaps count the output vectors, so refused cycles have none. Parsing never
// fails.
#ifndef CCSDS124X0B1_FUZZ_FORMAT_RECOVERY_HPP
#define CCSDS124X0B1_FUZZ_FORMAT_RECOVERY_HPP

#include "format_encoder.hpp"
#include "format_loss.hpp"
#include "format_vector.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace inputfmt::recovery {

using inputfmt::loss::Fate;

inline constexpr std::size_t kMaxChanges = 16;
inline constexpr std::size_t kChangeBytes = 3;
inline constexpr std::size_t kMaxGaps = 4;
inline constexpr std::size_t kGapBytes = 5;

/// Lost output vectors that no index counts; see the top of this file.
struct Gap {
    unsigned index = 0;      ///< the output vector that they lie just before
    std::uint32_t count = 0; ///< how many they are
};

struct Change {
    unsigned index = 0;  ///< the output vector
    unsigned op = 0;     ///< see the top of this file
    unsigned amount = 0; ///< see the top of this file

    /// @return whether it inverts a bit.
    [[nodiscard]] bool inverts() const { return (op & 1U) == 0U; }

    /// @param[in,out] unit the bits of the unit as '0' and '1', in transmission order.
    void apply(std::string &unit) const {
        if (inverts()) {
            if (!unit.empty()) {
                const std::size_t at = (amount + 256U * (op / 4U)) % unit.size();
                unit[at] = unit[at] == '0' ? '1' : '0';
            }
            return;
        }
        std::string more(1U + amount % 16U, '0');
        if ((op & 2U) != 0U) {
            more.front() = '1';
        }
        unit += more;
    }
};

struct Input {
    bool learn_length = false; ///< the decoder is not given F
    bool octets = false;       ///< units are filled to whole octets
    std::uint32_t records = 0; ///< output vectors that can be kept
    std::span<const std::uint8_t> fates;
    std::vector<Change> changes;
    std::vector<Gap> gaps;
    std::span<const std::uint8_t> run; ///< an input of fuzz_encoder

    /// @param[in] index an output vector, from 0.
    /// @return what happens to it.
    [[nodiscard]] Fate fate(std::size_t index) const {
        if (index / 4 >= fates.size()) {
            return Fate::Received;
        }
        return static_cast<Fate>((fates[index / 4] >> (2 * (index % 4))) & 3U);
    }
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty; it must outlive the result.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    const auto flags = static_cast<unsigned>(get(data, 0, vector_spec::kByte));
    in.learn_length = (flags & 1U) != 0U;
    in.octets = (flags & 2U) != 0U;
    in.records = static_cast<std::uint32_t>(get(data, 1, vector_spec::kByte));
    const Region table = prefixed_region(data, 2, vector_spec::kByte);
    in.fates = data.subspan(table.start, table.size);
    std::size_t at = table.start + table.size;
    const auto stated = static_cast<std::size_t>(get(data, at, vector_spec::kByte));
    ++at;
    const std::size_t held = at < data.size() ? (data.size() - at) / kChangeBytes : 0U;
    const std::size_t count = std::min({stated, held, kMaxChanges});
    for (std::size_t i = 0; i < count; ++i) {
        in.changes.push_back(
            Change{.index = static_cast<unsigned>(get(data, at, vector_spec::kByte)),
                   .op = static_cast<unsigned>(get(data, at + 1, vector_spec::kByte)),
                   .amount = static_cast<unsigned>(get(data, at + 2, vector_spec::kByte))});
        at += kChangeBytes;
    }
    if ((flags & 4U) != 0U) {
        const auto gaps_stated = static_cast<std::size_t>(get(data, at, vector_spec::kByte));
        ++at;
        const std::size_t gaps_held = at < data.size() ? (data.size() - at) / kGapBytes : 0U;
        const std::size_t gaps = std::min({gaps_stated, gaps_held, kMaxGaps});
        for (std::size_t i = 0; i < gaps; ++i) {
            in.gaps.push_back(
                Gap{.index = static_cast<unsigned>(get(data, at, vector_spec::kByte)),
                    .count = static_cast<std::uint32_t>(get(data, at + 1, vector_spec::kWord))});
            at += kGapBytes;
        }
    }
    const Region rest = tail_region(data.size(), std::min(at, data.size()));
    in.run = data.subspan(rest.start, rest.size);
    return in;
}

/// What the case generator says about a case.
struct Setup {
    bool learn_length = false;
    bool octets = false;
    std::uint32_t records = 255;
    std::vector<Fate> fates{};
    std::vector<Change> changes{};
    std::vector<Gap> gaps{};
};

/// Builds the bytes of an input, for the case generator.
///
/// @param[in] setup everything but the run; at most 1020 fates, 16 changes and 4 long gaps.
/// @param[in] run an input of fuzz_encoder.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> build(const Setup &setup,
                                                     const std::vector<std::uint8_t> &run) {
    require(setup.fates.size() <= 1020 && setup.changes.size() <= kMaxChanges);
    require(setup.records <= 255 && setup.gaps.size() <= kMaxGaps);
    std::vector<std::uint8_t> table((setup.fates.size() + 3) / 4, 0);
    for (std::size_t i = 0; i < setup.fates.size(); ++i) {
        table[i / 4] = static_cast<std::uint8_t>(
            table[i / 4] | (static_cast<unsigned>(setup.fates[i]) << (2 * (i % 4))));
    }
    const unsigned flags =
        (setup.learn_length ? 1U : 0U) | (setup.octets ? 2U : 0U) | (setup.gaps.empty() ? 0U : 4U);
    std::vector<std::uint8_t> bytes{static_cast<std::uint8_t>(flags),
                                    static_cast<std::uint8_t>(setup.records),
                                    static_cast<std::uint8_t>(table.size())};
    bytes.insert(bytes.end(), table.begin(), table.end());
    bytes.push_back(static_cast<std::uint8_t>(setup.changes.size()));
    for (const Change &change : setup.changes) {
        bytes.push_back(static_cast<std::uint8_t>(change.index));
        bytes.push_back(static_cast<std::uint8_t>(change.op));
        bytes.push_back(static_cast<std::uint8_t>(change.amount));
    }
    if (!setup.gaps.empty()) {
        bytes.push_back(static_cast<std::uint8_t>(setup.gaps.size()));
        for (const Gap &gap : setup.gaps) {
            bytes.push_back(static_cast<std::uint8_t>(gap.index));
            put(bytes, bytes.size(), vector_spec::kWord, gap.count);
        }
    }
    bytes.insert(bytes.end(), run.begin(), run.end());
    return bytes;
}

} // namespace inputfmt::recovery

#endif // CCSDS124X0B1_FUZZ_FORMAT_RECOVERY_HPP
