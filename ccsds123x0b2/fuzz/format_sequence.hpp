// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_sequence, described once for the harness (parse) and for the case
// generator (serialize).
//
//   header   10 bytes
//     0      nx        NX = 1 + value % 12
//     1      ny        NY: value < 240: 1 + value % 24; else 100 + 40 * (value - 240)
//     2      nz        NZ = 1 + value % 20
//     3      flags     bit 0 BSQ order (else BI); bit 1 periodic updating (ignored in BSQ);
//                      bit 2 absolute limits; bit 3 relative limits; bit 4 absolute limits band
//                      dependent; bit 5 relative limits band dependent. Periodic updating with
//                      neither kind of limit cannot come from valid parameters; the sequence then
//                      holds mapped indices only.
//     4-5    depth     M = 1 + value % NZ
//     6      period    u = value % 10
//     7-9    unused    zero in generated cases
//   tail     rest      one step of a walk per byte, see fuzz_sequence.cpp
#ifndef CCSDS123X0B2_FUZZ_FORMAT_SEQUENCE_HPP
#define CCSDS123X0B2_FUZZ_FORMAT_SEQUENCE_HPP

#include "../../common/fuzz/format_field.hpp"

#include <algorithm>
#include <ccsds123x0b2/core/sequence.hpp>

namespace inputfmt::sequence {

inline constexpr Field kNx{.offset = 0, .size = 1};
inline constexpr Field kNy{.offset = 1, .size = 1};
inline constexpr Field kNz{.offset = 2, .size = 1};
inline constexpr Field kFlags{.offset = 3, .size = 1};
inline constexpr Field kDepth{.offset = 4, .size = 2};
inline constexpr Field kPeriod{.offset = 6, .size = 1};
inline constexpr Field kUnused{.offset = 7, .size = 3};
inline constexpr std::size_t kHeaderSize = 10;
static_assert(tiles(std::array{kNx, kNy, kNz, kFlags, kDepth, kPeriod, kUnused}, kHeaderSize));

inline constexpr std::uint64_t kSmallNyCodes = 240;
inline constexpr std::size_t kMaxSteps = 4096;

/// The raw field values; parameters() gives them their meaning.
struct Header {
    std::uint8_t nx = 0;
    std::uint8_t ny = 0;
    std::uint8_t nz = 0;
    std::uint8_t flags = 0;
    std::uint16_t depth = 0;
    std::uint8_t period = 0;
    bool operator==(const Header &) const = default;
};

struct Input {
    Header header;
    std::vector<std::uint8_t> walk;
    bool operator==(const Input &) const = default;
};

/// @param[in] header raw field values.
/// @return the sequence parameters they stand for.
[[nodiscard]] inline ccsds123::SequenceParams parameters(const Header &header) {
    ccsds123::SequenceParams p;
    p.nx = 1U + header.nx % 12U;
    p.ny = header.ny < kSmallNyCodes ? 1U + header.ny % 24U
                                     : 100U + 40U * (header.ny - unsigned{kSmallNyCodes});
    p.nz = 1U + header.nz % 20U;
    p.order = (header.flags & 1U) != 0U ? ccsds123::SampleOrder::BandSequential
                                        : ccsds123::SampleOrder::BandInterleaved;
    p.periodic_update =
        (header.flags & 2U) != 0U && p.order == ccsds123::SampleOrder::BandInterleaved;
    p.absolute_limits = (header.flags & 4U) != 0U;
    p.relative_limits = (header.flags & 8U) != 0U;
    p.absolute_band_dependent = (header.flags & 16U) != 0U;
    p.relative_band_dependent = (header.flags & 32U) != 0U;
    p.interleaving_depth = 1U + header.depth % p.nz;
    p.update_period_exponent = static_cast<std::uint8_t>(header.period % 10U);
    return p;
}

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return the header and the walk.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.header.nx = static_cast<std::uint8_t>(get(data, 0, kNx));
    in.header.ny = static_cast<std::uint8_t>(get(data, 0, kNy));
    in.header.nz = static_cast<std::uint8_t>(get(data, 0, kNz));
    in.header.flags = static_cast<std::uint8_t>(get(data, 0, kFlags));
    in.header.depth = static_cast<std::uint16_t>(get(data, 0, kDepth));
    in.header.period = static_cast<std::uint8_t>(get(data, 0, kPeriod));
    const Region tail = tail_region(data.size(), kHeaderSize);
    const std::size_t steps = std::min(tail.size, kMaxSteps);
    in.walk.assign(data.begin() + static_cast<std::ptrdiff_t>(tail.start),
                   data.begin() + static_cast<std::ptrdiff_t>(tail.start + steps));
    return in;
}

/// @param[in] in an input with at most kMaxSteps steps.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    require(in.walk.size() <= kMaxSteps);
    std::vector<std::uint8_t> out;
    put(out, 0, kNx, in.header.nx);
    put(out, 0, kNy, in.header.ny);
    put(out, 0, kNz, in.header.nz);
    put(out, 0, kFlags, in.header.flags);
    put(out, 0, kDepth, in.header.depth);
    put(out, 0, kPeriod, in.header.period);
    put(out, 0, kUnused, 0);
    out.insert(out.end(), in.walk.begin(), in.walk.end());
    return out;
}

} // namespace inputfmt::sequence

#endif // CCSDS123X0B2_FUZZ_FORMAT_SEQUENCE_HPP
