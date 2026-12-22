// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_sample_adaptive_params, described once for the harness and the case
// generator. The values are used as they are, so that many sets are invalid, most of them just
// outside a range.
//
//   header   32 bytes, little endian
//     0-3    nx             NX
//     4-7    ny             NY
//     8-11   nz             NZ
//     12     dynamic_range  D
//     13     method         fidelity method code, value % 6
//     14     periodic       bit 0 periodic error limit updating
//     15     period         u
//     16     da             DA
//     17     dr             DR
//     18     absolute_kind  assignment code of the absolute limits, value % 3
//     19     relative_kind  assignment code of the relative limits, value % 3
//     20-21  constant_a     A*
//     22-23  constant_r     R*
//     24     order          sample order code, value % 3
//     25     unary_limit    Umax
//     26     count_exponent gamma0
//     27     counter_size   gamma*
//     28     init_kind      bit 0: the table instead of the constant; bits 1-2, value % 3: the
//                           table has NZ, NZ - 1 or NZ + 1 elements; bits 3-4, value % 3: the
//                           state memory has the required number of elements, one less, or one
//                           more
//     29     constant       K
//     30     table_value    every element of the table, but one
//     31     odd_value      the last of the first NZ elements of the table
#ifndef CCSDS123X0B2_FUZZ_FORMAT_SAMPLE_ADAPTIVE_PARAMS_HPP
#define CCSDS123X0B2_FUZZ_FORMAT_SAMPLE_ADAPTIVE_PARAMS_HPP

#include "../../common/fuzz/format_field.hpp"

namespace inputfmt::sample_adaptive_params {

inline constexpr Field kNx{.offset = 0, .size = 4};
inline constexpr Field kNy{.offset = 4, .size = 4};
inline constexpr Field kNz{.offset = 8, .size = 4};
inline constexpr Field kDynamicRange{.offset = 12, .size = 1};
inline constexpr Field kMethod{.offset = 13, .size = 1};
inline constexpr Field kPeriodic{.offset = 14, .size = 1};
inline constexpr Field kPeriod{.offset = 15, .size = 1};
inline constexpr Field kDa{.offset = 16, .size = 1};
inline constexpr Field kDr{.offset = 17, .size = 1};
inline constexpr Field kAbsoluteKind{.offset = 18, .size = 1};
inline constexpr Field kRelativeKind{.offset = 19, .size = 1};
inline constexpr Field kConstantA{.offset = 20, .size = 2};
inline constexpr Field kConstantR{.offset = 22, .size = 2};
inline constexpr Field kOrder{.offset = 24, .size = 1};
inline constexpr Field kUnaryLimit{.offset = 25, .size = 1};
inline constexpr Field kCountExponent{.offset = 26, .size = 1};
inline constexpr Field kCounterSize{.offset = 27, .size = 1};
inline constexpr Field kInitKind{.offset = 28, .size = 1};
inline constexpr Field kConstant{.offset = 29, .size = 1};
inline constexpr Field kTableValue{.offset = 30, .size = 1};
inline constexpr Field kOddValue{.offset = 31, .size = 1};
inline constexpr std::size_t kHeaderSize = 32;
static_assert(tiles(std::array{kNx,          kNy,           kNz,           kDynamicRange,
                               kMethod,      kPeriodic,     kPeriod,       kDa,
                               kDr,          kAbsoluteKind, kRelativeKind, kConstantA,
                               kConstantR,   kOrder,        kUnaryLimit,   kCountExponent,
                               kCounterSize, kInitKind,     kConstant,     kTableValue,
                               kOddValue},
                    kHeaderSize));

/// The values of the header fields, in file order.
struct Input {
    std::uint32_t nx = 1;
    std::uint32_t ny = 1;
    std::uint32_t nz = 1;
    std::uint8_t dynamic_range = 16;
    std::uint8_t method = 0;
    std::uint8_t periodic = 0;
    std::uint8_t period = 0;
    std::uint8_t da = 8;
    std::uint8_t dr = 8;
    std::uint8_t absolute_kind = 0;
    std::uint8_t relative_kind = 0;
    std::uint16_t constant_a = 0;
    std::uint16_t constant_r = 0;
    std::uint8_t order = 0;
    std::uint8_t unary_limit = 18;
    std::uint8_t count_exponent = 1;
    std::uint8_t counter_size = 6;
    std::uint8_t init_kind = 0;
    std::uint8_t constant = 0;
    std::uint8_t table_value = 0;
    std::uint8_t odd_value = 0;
    bool operator==(const Input &) const = default;
};

/// Calls visit(field, member) for every field, so that parse and serialize cannot disagree.
///
/// @param[in,out] in the values.
/// @param[in] visit the function to call.
template <typename InputType, typename Visit> void for_each_field(InputType &in, Visit visit) {
    visit(kNx, in.nx);
    visit(kNy, in.ny);
    visit(kNz, in.nz);
    visit(kDynamicRange, in.dynamic_range);
    visit(kMethod, in.method);
    visit(kPeriodic, in.periodic);
    visit(kPeriod, in.period);
    visit(kDa, in.da);
    visit(kDr, in.dr);
    visit(kAbsoluteKind, in.absolute_kind);
    visit(kRelativeKind, in.relative_kind);
    visit(kConstantA, in.constant_a);
    visit(kConstantR, in.constant_r);
    visit(kOrder, in.order);
    visit(kUnaryLimit, in.unary_limit);
    visit(kCountExponent, in.count_exponent);
    visit(kCounterSize, in.counter_size);
    visit(kInitKind, in.init_kind);
    visit(kConstant, in.constant);
    visit(kTableValue, in.table_value);
    visit(kOddValue, in.odd_value);
}

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return the values.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    for_each_field(in, [data](const Field &field, auto &member) {
        member = static_cast<std::remove_reference_t<decltype(member)>>(get(data, 0, field));
    });
    return in;
}

/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out(kHeaderSize, 0);
    for_each_field(in,
                   [&out](const Field &field, const auto &member) { put(out, 0, field, member); });
    return out;
}

} // namespace inputfmt::sample_adaptive_params

#endif // CCSDS123X0B2_FUZZ_FORMAT_SAMPLE_ADAPTIVE_PARAMS_HPP
