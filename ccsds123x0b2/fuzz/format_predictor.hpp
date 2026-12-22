// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of the predictor harnesses (fuzz_predictor_roundtrip, fuzz_predictor_reference,
// fuzz_predictor_decode and, after its prefix, fuzz_predictor_extreme), described once for the
// harnesses (parse) and the case generator (serialize). Every byte string stands for a VALID set
// of parameters: raw values are reduced into their ranges (predictor_case.hpp gives the
// meaning). Invalid parameters are the business of fuzz_predictor_params.
//
//   header   36 bytes, little endian
//     0      nx             NX = 1 + value % 16
//     1      ny             NY: value < 200: 1 + value % 24; else 25 + 10 * (value - 200)
//     2      nz             NZ = 1 + value % 20
//     3      dynamic_range  D = 2 + value % 31
//     4      flags          bit 0 signed samples; bit 1 BSQ order; bit 2 full prediction mode
//                           (reduced when NX = 1); bits 3-4 local sum type (column when NX = 1);
//                           bit 5 custom weight initialization; bit 6 periodic error limit
//                           updating (off with BSQ order or lossless fidelity)
//     5      bands          P = value % 16
//     6      omega          Omega = 4 + value % 16
//     7      register_size  R = Rmin + value % (65 - Rmin), Rmin = max(32, D + Omega + 2)
//     8      interval       log2(tinc) = 4 + value % 8
//     9      vmin           vmin = -6 + value % 16
//     10     vmax           vmax = vmin + value % (10 - vmin)
//     11     q              Q = 3 + value % (Omega + 1)
//     12     theta          Theta = value % 5
//     13     fidelity       bits 0-1 method; bit 2 absolute limits band dependent; bit 3
//                           relative limits band dependent
//     14     da             DA = 1 + value % min(D - 1, 16)
//     15     dr             DR = 1 + value % min(D - 1, 16)
//     16-17  absolute       A* (and az of uniform bands) = value % 2^DA
//     18-19  relative       R* (and rz of uniform bands) = value % 2^DR
//     20     period         u = value % 10
//     21     depth          M = 1 + value % NZ
//     22     band_pattern   value % 3: 0 uniform (the next three fields), 1 random per band,
//                           2 each value at one of the ends of its range
//     23     damping        phi = value % 2^Theta (uniform bands)
//     24     offset         psi = value % 2^Theta, 0 with lossless fidelity (uniform bands)
//     25     weight_offset  every weight exponent offset = -6 + value % 12 (uniform bands)
//     26-29  weight_init    every component of Lambda = value % 2^Q - 2^(Q-1) (uniform bands)
//     30     data_pattern   value % 6, how the tail and the seed become samples (or, in
//                           fuzz_predictor_decode, mapped indices): 0 the tail, cycled, as
//                           ceil(D / 8) bytes per value; 1 smooth (mapped indices: small); 2
//                           uniformly random; 3 only the two ends of the range; 4 constant (the
//                           first value of the tail); 5 mostly constant with random spikes
//     31     limit_pattern  value % 3, the periodic error limit values: 0 always A* and R*; 1
//                           random; 2 each 0 or its largest value
//     32-35  seed           seed of everything random
//   tail     rest           data bytes
#ifndef CCSDS123X0B2_FUZZ_FORMAT_PREDICTOR_HPP
#define CCSDS123X0B2_FUZZ_FORMAT_PREDICTOR_HPP

#include "../../common/fuzz/format_field.hpp"

#include <algorithm>

namespace inputfmt::predictor {

inline constexpr Field kNx{.offset = 0, .size = 1};
inline constexpr Field kNy{.offset = 1, .size = 1};
inline constexpr Field kNz{.offset = 2, .size = 1};
inline constexpr Field kDynamicRange{.offset = 3, .size = 1};
inline constexpr Field kFlags{.offset = 4, .size = 1};
inline constexpr Field kBands{.offset = 5, .size = 1};
inline constexpr Field kOmega{.offset = 6, .size = 1};
inline constexpr Field kRegister{.offset = 7, .size = 1};
inline constexpr Field kInterval{.offset = 8, .size = 1};
inline constexpr Field kVmin{.offset = 9, .size = 1};
inline constexpr Field kVmax{.offset = 10, .size = 1};
inline constexpr Field kQ{.offset = 11, .size = 1};
inline constexpr Field kTheta{.offset = 12, .size = 1};
inline constexpr Field kFidelity{.offset = 13, .size = 1};
inline constexpr Field kDa{.offset = 14, .size = 1};
inline constexpr Field kDr{.offset = 15, .size = 1};
inline constexpr Field kAbsolute{.offset = 16, .size = 2};
inline constexpr Field kRelative{.offset = 18, .size = 2};
inline constexpr Field kPeriod{.offset = 20, .size = 1};
inline constexpr Field kDepth{.offset = 21, .size = 1};
inline constexpr Field kBandPattern{.offset = 22, .size = 1};
inline constexpr Field kDamping{.offset = 23, .size = 1};
inline constexpr Field kOffset{.offset = 24, .size = 1};
inline constexpr Field kWeightOffset{.offset = 25, .size = 1};
inline constexpr Field kWeightInit{.offset = 26, .size = 4};
inline constexpr Field kDataPattern{.offset = 30, .size = 1};
inline constexpr Field kLimitPattern{.offset = 31, .size = 1};
inline constexpr Field kSeed{.offset = 32, .size = 4};
inline constexpr std::size_t kHeaderSize = 36;
static_assert(tiles(std::array{kNx,          kNy,          kNz,           kDynamicRange,
                               kFlags,       kBands,       kOmega,        kRegister,
                               kInterval,    kVmin,        kVmax,         kQ,
                               kTheta,       kFidelity,    kDa,           kDr,
                               kAbsolute,    kRelative,    kPeriod,       kDepth,
                               kBandPattern, kDamping,     kOffset,       kWeightOffset,
                               kWeightInit,  kDataPattern, kLimitPattern, kSeed},
                    kHeaderSize));

// Bits of the flags field.
inline constexpr std::uint8_t kSigned = 1;
inline constexpr std::uint8_t kSequential = 2;
inline constexpr std::uint8_t kFullMode = 4;
inline constexpr unsigned kSumShift = 3;
inline constexpr std::uint8_t kCustomInit = 32;
inline constexpr std::uint8_t kPeriodic = 64;

inline constexpr std::size_t kMaxData = 1U << 16U;

/// The raw values of the header fields, in file order.
struct Header {
    std::uint8_t nx = 0;
    std::uint8_t ny = 0;
    std::uint8_t nz = 0;
    std::uint8_t dynamic_range = 0;
    std::uint8_t flags = 0;
    std::uint8_t bands = 0;
    std::uint8_t omega = 0;
    std::uint8_t register_size = 0;
    std::uint8_t interval = 0;
    std::uint8_t vmin = 0;
    std::uint8_t vmax = 0;
    std::uint8_t q = 0;
    std::uint8_t theta = 0;
    std::uint8_t fidelity = 0;
    std::uint8_t da = 0;
    std::uint8_t dr = 0;
    std::uint16_t absolute = 0;
    std::uint16_t relative = 0;
    std::uint8_t period = 0;
    std::uint8_t depth = 0;
    std::uint8_t band_pattern = 0;
    std::uint8_t damping = 0;
    std::uint8_t offset = 0;
    std::uint8_t weight_offset = 0;
    std::uint32_t weight_init = 0;
    std::uint8_t data_pattern = 0;
    std::uint8_t limit_pattern = 0;
    std::uint32_t seed = 0;
    bool operator==(const Header &) const = default;
};

struct Input {
    Header header;
    std::vector<std::uint8_t> data;
    bool operator==(const Input &) const = default;
};

/// Calls visit(field, member) for every header field, so that parse and serialize cannot
/// disagree.
///
/// @param[in,out] header a header.
/// @param[in] visit the function to call.
template <typename HeaderType, typename Visit>
void for_each_field(HeaderType &header, Visit visit) {
    visit(kNx, header.nx);
    visit(kNy, header.ny);
    visit(kNz, header.nz);
    visit(kDynamicRange, header.dynamic_range);
    visit(kFlags, header.flags);
    visit(kBands, header.bands);
    visit(kOmega, header.omega);
    visit(kRegister, header.register_size);
    visit(kInterval, header.interval);
    visit(kVmin, header.vmin);
    visit(kVmax, header.vmax);
    visit(kQ, header.q);
    visit(kTheta, header.theta);
    visit(kFidelity, header.fidelity);
    visit(kDa, header.da);
    visit(kDr, header.dr);
    visit(kAbsolute, header.absolute);
    visit(kRelative, header.relative);
    visit(kPeriod, header.period);
    visit(kDepth, header.depth);
    visit(kBandPattern, header.band_pattern);
    visit(kDamping, header.damping);
    visit(kOffset, header.offset);
    visit(kWeightOffset, header.weight_offset);
    visit(kWeightInit, header.weight_init);
    visit(kDataPattern, header.data_pattern);
    visit(kLimitPattern, header.limit_pattern);
    visit(kSeed, header.seed);
}

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return the header and the data bytes.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    for_each_field(in.header, [data](const Field &field, auto &member) {
        member = static_cast<std::remove_reference_t<decltype(member)>>(get(data, 0, field));
    });
    const Region tail = tail_region(data.size(), kHeaderSize);
    const std::size_t size = std::min(tail.size, kMaxData);
    in.data.assign(data.begin() + static_cast<std::ptrdiff_t>(tail.start),
                   data.begin() + static_cast<std::ptrdiff_t>(tail.start + size));
    return in;
}

/// @param[in] in an input with at most kMaxData data bytes.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    require(in.data.size() <= kMaxData);
    std::vector<std::uint8_t> out(kHeaderSize, 0);
    for_each_field(in.header,
                   [&out](const Field &field, const auto &member) { put(out, 0, field, member); });
    out.insert(out.end(), in.data.begin(), in.data.end());
    return out;
}

} // namespace inputfmt::predictor

#endif // CCSDS123X0B2_FUZZ_FORMAT_PREDICTOR_HPP
