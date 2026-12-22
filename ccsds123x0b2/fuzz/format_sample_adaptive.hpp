// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of the sample-adaptive coder harnesses (fuzz_sample_adaptive_roundtrip,
// fuzz_sample_adaptive_reference, fuzz_sample_adaptive_decode and, after its prefix,
// fuzz_sample_adaptive_extreme), described once for the harnesses (parse) and the case generator
// (serialize). Every byte string stands for a VALID set of parameters: raw values are reduced
// into their ranges (sample_adaptive_case.hpp gives the meaning). Invalid parameters are the
// business of fuzz_sample_adaptive_params.
//
//   header   21 bytes, little endian
//     0      nx             NX = 1 + value % 16
//     1      ny             NY: value < 200: 1 + value % 24; else 25 + 10 * (value - 200)
//     2      nz             NZ = 1 + value % 8, then reduced until NX * NY * NZ <= 24000 (or 1)
//     3      dynamic_range  D = 2 + value % 31
//     4      flags          bit 0 BSQ order; bit 1 periodic error limit updating (off with BSQ
//                           order or lossless fidelity); bits 2-3 fidelity method; bit 4
//                           absolute limits band dependent; bit 5 relative limits band
//                           dependent; bit 6 accumulator initialization table instead of the
//                           constant K
//     5      depth          M = 1 + value % NZ
//     6      period         u = value % 10
//     7      da             DA = 1 + value % min(D - 1, 16)
//     8      dr             DR = 1 + value % min(D - 1, 16)
//     9      unary_limit    Umax = 8 + value % 25
//     10     count_exponent gamma0 = 1 + value % 8
//     11     counter_size   gamma* = low + value % (12 - low), low = max(4, gamma0 + 1)
//     12     constant       K = value % (min(D - 2, 14) + 1)
//     13     table_pattern  value % 3, the table: 0 every k''z = K, 1 random, 2 each 0 or its
//                           largest value
//     14     data_pattern   value % 8, the mapped indices: 0 the tail, cycled, ceil(D / 8)
//                           bytes per value, first byte most significant; 1 small; 2 uniformly
//                           random; 3 only 0 and 2^D - 1; 4 constant (the first value of the
//                           tail); 5 mostly 0 with random spikes of 2^D - 1; 6 random magnitude
//                           (a random number of random bits); 7 around the code parameter in
//                           force: 0, 2^D - 1 and both sides of 2^k and of the escape threshold
//                           Umax 2^k
//     15     limit_pattern  value % 3, the periodic error limit values: 0 all zero, 1 random,
//                           2 each 0 or its largest value
//     16     word_size      B = 1 + value % 8
//     17-20  seed           seed of everything random
//   tail     rest           data bytes; in fuzz_sample_adaptive_decode, the compressed body
#ifndef CCSDS123X0B2_FUZZ_FORMAT_SAMPLE_ADAPTIVE_HPP
#define CCSDS123X0B2_FUZZ_FORMAT_SAMPLE_ADAPTIVE_HPP

#include "../../common/fuzz/format_field.hpp"

#include <algorithm>

namespace inputfmt::sample_adaptive {

inline constexpr Field kNx{.offset = 0, .size = 1};
inline constexpr Field kNy{.offset = 1, .size = 1};
inline constexpr Field kNz{.offset = 2, .size = 1};
inline constexpr Field kDynamicRange{.offset = 3, .size = 1};
inline constexpr Field kFlags{.offset = 4, .size = 1};
inline constexpr Field kDepth{.offset = 5, .size = 1};
inline constexpr Field kPeriod{.offset = 6, .size = 1};
inline constexpr Field kDa{.offset = 7, .size = 1};
inline constexpr Field kDr{.offset = 8, .size = 1};
inline constexpr Field kUnaryLimit{.offset = 9, .size = 1};
inline constexpr Field kCountExponent{.offset = 10, .size = 1};
inline constexpr Field kCounterSize{.offset = 11, .size = 1};
inline constexpr Field kConstant{.offset = 12, .size = 1};
inline constexpr Field kTablePattern{.offset = 13, .size = 1};
inline constexpr Field kDataPattern{.offset = 14, .size = 1};
inline constexpr Field kLimitPattern{.offset = 15, .size = 1};
inline constexpr Field kWordSize{.offset = 16, .size = 1};
inline constexpr Field kSeed{.offset = 17, .size = 4};
inline constexpr std::size_t kHeaderSize = 21;
static_assert(tiles(std::array{kNx, kNy, kNz, kDynamicRange, kFlags, kDepth, kPeriod, kDa, kDr,
                               kUnaryLimit, kCountExponent, kCounterSize, kConstant, kTablePattern,
                               kDataPattern, kLimitPattern, kWordSize, kSeed},
                    kHeaderSize));

// Bits of the flags field.
inline constexpr std::uint8_t kSequential = 1;
inline constexpr std::uint8_t kPeriodic = 2;
inline constexpr unsigned kMethodShift = 2;
inline constexpr std::uint8_t kAbsolutePerBand = 16;
inline constexpr std::uint8_t kRelativePerBand = 32;
inline constexpr std::uint8_t kTable = 64;

inline constexpr std::size_t kMaxData = 1U << 16U;

/// The raw values of the header fields, in file order.
struct Header {
    std::uint8_t nx = 0;
    std::uint8_t ny = 0;
    std::uint8_t nz = 0;
    std::uint8_t dynamic_range = 0;
    std::uint8_t flags = 0;
    std::uint8_t depth = 0;
    std::uint8_t period = 0;
    std::uint8_t da = 0;
    std::uint8_t dr = 0;
    std::uint8_t unary_limit = 0;
    std::uint8_t count_exponent = 0;
    std::uint8_t counter_size = 0;
    std::uint8_t constant = 0;
    std::uint8_t table_pattern = 0;
    std::uint8_t data_pattern = 0;
    std::uint8_t limit_pattern = 0;
    std::uint8_t word_size = 0;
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
    visit(kDepth, header.depth);
    visit(kPeriod, header.period);
    visit(kDa, header.da);
    visit(kDr, header.dr);
    visit(kUnaryLimit, header.unary_limit);
    visit(kCountExponent, header.count_exponent);
    visit(kCounterSize, header.counter_size);
    visit(kConstant, header.constant);
    visit(kTablePattern, header.table_pattern);
    visit(kDataPattern, header.data_pattern);
    visit(kLimitPattern, header.limit_pattern);
    visit(kWordSize, header.word_size);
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

} // namespace inputfmt::sample_adaptive

#endif // CCSDS123X0B2_FUZZ_FORMAT_SAMPLE_ADAPTIVE_HPP
