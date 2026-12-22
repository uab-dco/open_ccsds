// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_predictor_params: one byte string describes a complete set of parameters,
// valid or not, described once for the harness (parse) and the case generator (serialize).
//
// The input is a list of one-byte settings followed by 32-bit values, in the order of the
// enumeration Setting and then of Wide below. Missing bytes read as zero. Most numeric settings
// are OFFSETS from the smallest valid value of their parameter, plus 2: the byte b stands for
// "smallest + b - 2", so 2 is the smallest valid value, 1 and 0 are just below it, and larger
// bytes go up to and past the largest valid value. fuzz_predictor_params.cpp says which
// "smallest" each setting counts from. A few parameters affect one chosen band (kSpecialBand)
// and one chosen index (kSpecialIndex), while every other band holds zeros.
#ifndef CCSDS123X0B2_FUZZ_FORMAT_PREDICTOR_PARAMS_HPP
#define CCSDS123X0B2_FUZZ_FORMAT_PREDICTOR_PARAMS_HPP

#include "../../common/fuzz/format_field.hpp"

namespace inputfmt::predictor_params {

enum Setting : std::size_t {
    kNx, // dimension code, see dimension_of() in the harness
    kNy, // dimension code
    kNz, // dimension code
    kDynamicRange,
    kSigned,
    kBands,
    kMode,
    kSumType,
    kOmega,
    kRegister,
    kInterval,
    kVmin,
    kVmax,
    kInitMethod,
    kQ,
    kTheta,
    kMethod,
    kDa,
    kAbsoluteAssignment,
    kDr,
    kRelativeAssignment,
    kPeriodic,
    kPeriodExponent,
    kSpecialBand,
    kSpecialIndex,
    kBandCount,
    kDamping,
    kOffset,
    kIntraOffset,
    kInterOffset,
    kDirectionalIndex,
    kOrder,
    kDepth,
    kWordSize,
    kCoder,
    kUmax,
    kGamma0,
    kGammaStar,
    kUseConstant,
    kConstantK,
    kTableValue,
    kTableSize,
    kBlockSize,
    kRestricted,
    kHeaderFlagsLow,
    kHeaderFlagsHigh,
    kTableCount,
    kTableType,
    kTablePurpose,
    kTableStructure,
    kTableUserData,
    kTableDepth,
    kTableSignificand,
    kTableExponent,
    kTableBias,
    kElementCount,
    kSpecialElement,
    kSettingCount,
};

enum Wide : std::size_t {
    kAbsoluteConstant, // value_near() code, see the harness
    kRelativeConstant,
    kBandAbsolute,
    kBandRelative,
    kDirectionalInit,
    kCentralInit,
    kAccumulator,
    kReferenceInterval,
    kElementValue,
    kWideCount,
};

inline constexpr std::size_t kWideSize = 4;
inline constexpr std::size_t kSize = kSettingCount + kWideSize * kWideCount;

struct Input {
    std::array<std::uint8_t, kSettingCount> setting = {};
    std::array<std::uint32_t, kWideCount> wide = {};
    bool operator==(const Input &) const = default;
};

/// Parses any byte string.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    for (std::size_t i = 0; i < kSettingCount; ++i) {
        in.setting[i] = static_cast<std::uint8_t>(get(data, 0, Field{i, 1}));
    }
    for (std::size_t i = 0; i < kWideCount; ++i) {
        in.wide[i] = static_cast<std::uint32_t>(
            get(data, 0, Field{kSettingCount + kWideSize * i, kWideSize}));
    }
    return in;
}

/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out(kSize, 0);
    for (std::size_t i = 0; i < kSettingCount; ++i) {
        put(out, 0, Field{i, 1}, in.setting[i]);
    }
    for (std::size_t i = 0; i < kWideCount; ++i) {
        put(out, 0, Field{kSettingCount + kWideSize * i, kWideSize}, in.wide[i]);
    }
    return out;
}

} // namespace inputfmt::predictor_params

#endif // CCSDS123X0B2_FUZZ_FORMAT_PREDICTOR_PARAMS_HPP
