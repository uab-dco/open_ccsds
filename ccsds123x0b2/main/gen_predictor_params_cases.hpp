// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The hand-made cases of fuzz_predictor_params: from a baseline in which every parameter is
// valid, one or a few settings are moved to a boundary of a range, or past it. Tool code: the
// STL is used freely.
#ifndef CCSDS123X0B2_MAIN_GEN_PREDICTOR_PARAMS_CASES_HPP
#define CCSDS123X0B2_MAIN_GEN_PREDICTOR_PARAMS_CASES_HPP

#include "../fuzz/format_predictor_params.hpp"
#include "gen_support.hpp"

#include <algorithm>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace gen123::params {

namespace fmt = inputfmt::predictor_params;

/// A setting and its byte. For a setting that counts from the smallest valid value, the byte 2
/// is that value, 1 is one below it, and 2 + (largest - smallest) is the largest.
using Set = std::pair<fmt::Setting, std::uint8_t>;
/// A 32-bit value code: 4k stands for low + k (inside the range), 5 for low - 1, 2 for the
/// largest valid value, 6 for one past it.
using Value = std::pair<fmt::Wide, std::uint32_t>;

inline constexpr std::uint32_t kCodeBelow = 5;
inline constexpr std::uint32_t kCodeTop = 2;
inline constexpr std::uint32_t kCodePast = 6;

/// A baseline in which everything is valid: NX = NY = NZ = 4, D = 16, P = 3, full mode, wide
/// neighbor sums, Omega 13, the smallest register, lossless, BI with M = 1, sample-adaptive
/// coder, no tables.
[[nodiscard]] inline fmt::Input baseline() {
    fmt::Input in;
    const std::initializer_list<Set> settings = {{fmt::kNx, 3},
                                                 {fmt::kNy, 3},
                                                 {fmt::kNz, 3},
                                                 {fmt::kDynamicRange, 16},
                                                 {fmt::kBands, 5},
                                                 {fmt::kOmega, 11},
                                                 {fmt::kRegister, 2},
                                                 {fmt::kInterval, 4},
                                                 {fmt::kVmin, 7},
                                                 {fmt::kVmax, 11},
                                                 {fmt::kQ, 2},
                                                 {fmt::kTheta, 2},
                                                 {fmt::kDa, 5},
                                                 {fmt::kDr, 5},
                                                 {fmt::kPeriodExponent, 2},
                                                 {fmt::kSpecialBand, 2},
                                                 {fmt::kIntraOffset, 8},
                                                 {fmt::kInterOffset, 8},
                                                 {fmt::kDepth, 2},
                                                 {fmt::kWordSize, 2},
                                                 {fmt::kUmax, 12},
                                                 {fmt::kGamma0, 2},
                                                 {fmt::kGammaStar, 4},
                                                 {fmt::kUseConstant, 1},
                                                 {fmt::kConstantK, 2},
                                                 {fmt::kTableValue, 2},
                                                 {fmt::kBlockSize, 1},
                                                 {fmt::kTableStructure, 1},
                                                 {fmt::kTableDepth, 9},
                                                 {fmt::kTableSignificand, 11},
                                                 {fmt::kTableExponent, 5},
                                                 {fmt::kTableBias, 15}};
    for (const auto &[setting, value] : settings) {
        in.setting[setting] = value;
    }
    return in;
}

/// @return the values as bytes.
[[nodiscard]] inline std::vector<std::uint8_t> bytes_list(std::initializer_list<int> values) {
    std::vector<std::uint8_t> result;
    for (const int value : values) {
        inputfmt::require(value >= 0 && value <= 255);
        result.push_back(static_cast<std::uint8_t>(value));
    }
    return result;
}

/// Adds a case unless its folder already holds the same bytes: several boundary cases coincide
/// with the baseline of their context, and then the first description stands for all of them.
inline void add_once(gen::Inventory &inventory, const std::string &folder,
                     const std::string &description, std::vector<std::uint8_t> bytes) {
    const auto same = [&folder, &bytes](const gen::Case &other) {
        return other.harness == "fuzz_predictor_params" && other.folder == folder &&
               other.bytes == bytes;
    };
    if (std::any_of(inventory.cases().begin(), inventory.cases().end(), same)) {
        return;
    }
    inventory.add("fuzz_predictor_params", folder, description, std::move(bytes));
}

inline void add(gen::Inventory &inventory, const std::string &folder,
                const std::string &description, std::initializer_list<Set> settings,
                std::initializer_list<Value> values = {}) {
    fmt::Input in = baseline();
    for (const auto &[setting, value] : settings) {
        in.setting[setting] = value;
    }
    for (const auto &[which, value] : values) {
        in.wide[which] = value;
    }
    std::vector<std::uint8_t> bytes = fmt::serialize(in);
    inputfmt::require(fmt::parse(bytes) == in);
    add_once(inventory, folder, description, std::move(bytes));
}

/// The four boundary cases of a setting whose valid values are `count` consecutive ones.
inline void add_range(gen::Inventory &inventory, const std::string &folder, const std::string &name,
                      fmt::Setting setting, unsigned count,
                      std::initializer_list<Set> context = {}) {
    const std::array<std::pair<unsigned, const char *>, 4> points = {
        {{1U, "below the range"},
         {2U, "smallest"},
         {1U + count, "largest"},
         {2U + count, "above the range"}}};
    for (const auto &[byte, label] : points) {
        fmt::Input in = baseline();
        for (const auto &[other, value] : context) {
            in.setting[other] = value;
        }
        in.setting[setting] = static_cast<std::uint8_t>(byte);
        add_once(inventory, folder, name + ": " + label, fmt::serialize(in));
    }
}

inline void add_image_cases(gen::Inventory &inventory) {
    add(inventory, "image", "baseline: every parameter valid", {});
    for (const auto &[code, label] :
         {std::pair{200, "0"}, std::pair{203, "65536"}, std::pair{204, "65537"}}) {
        for (const fmt::Setting dimension : {fmt::kNx, fmt::kNy, fmt::kNz}) {
            add(inventory, "image", "dimension " + gen::num(dimension) + " = " + std::string(label),
                {{dimension, static_cast<std::uint8_t>(code)}});
        }
    }
    add(inventory, "image", "D = 1", {{fmt::kDynamicRange, 1}});
    add(inventory, "image", "D = 2", {{fmt::kDynamicRange, 2}, {fmt::kDa, 2}, {fmt::kDr, 2}});
    add(inventory, "image", "D = 32", {{fmt::kDynamicRange, 32}});
    add(inventory, "image", "D = 33", {{fmt::kDynamicRange, 33}});
}

inline void add_structure_cases(gen::Inventory &inventory) {
    add_range(inventory, "predictor", "P", fmt::kBands, 16);
    add(inventory, "predictor", "NX = 1, reduced, wide column",
        {{fmt::kNx, 0}, {fmt::kMode, 1}, {fmt::kSumType, 2}});
    add(inventory, "predictor", "NX = 1, full mode", {{fmt::kNx, 0}, {fmt::kSumType, 2}});
    add(inventory, "predictor", "NX = 1, neighbor sums", {{fmt::kNx, 0}, {fmt::kMode, 1}});
    add(inventory, "predictor", "NX = 1, narrow column",
        {{fmt::kNx, 0}, {fmt::kMode, 1}, {fmt::kSumType, 3}});
    add(inventory, "predictor", "narrow neighbor sums", {{fmt::kSumType, 1}});
    add(inventory, "predictor", "narrow column sums", {{fmt::kSumType, 3}});
    add(inventory, "predictor", "mode code 2", {{fmt::kMode, 2}});
    add(inventory, "predictor", "local sum code 4", {{fmt::kSumType, 4}});
    add_range(inventory, "predictor", "Omega", fmt::kOmega, 16);
    add_range(inventory, "predictor", "R with Rmin 32", fmt::kRegister, 33);
    add(inventory, "predictor", "R = Rmin - 1 with D 32 and Omega 19",
        {{fmt::kDynamicRange, 32}, {fmt::kOmega, 17}, {fmt::kRegister, 1}});
    add(inventory, "predictor", "R = Rmin with D 32 and Omega 19",
        {{fmt::kDynamicRange, 32}, {fmt::kOmega, 17}});
    add_range(inventory, "predictor", "log2 tinc", fmt::kInterval, 8);
    add_range(inventory, "predictor", "vmin", fmt::kVmin, 10); // up to vmax = 3
    add_range(inventory, "predictor", "vmax", fmt::kVmax, 16);
    add(inventory, "predictor", "vmax below vmin", {{fmt::kVmax, 6}});
    add(inventory, "predictor", "initialization code 2", {{fmt::kInitMethod, 2}});
    add_range(inventory, "predictor", "Q", fmt::kQ, 14, {{fmt::kInitMethod, 1}});
    add(inventory, "predictor", "Q ignored with default initialization", {{fmt::kQ, 1}});
    add_range(inventory, "predictor", "Theta", fmt::kTheta, 5);
    add(inventory, "predictor", "band table one entry short", {{fmt::kBandCount, 7}});
}

inline void add_fidelity_cases(gen::Inventory &inventory) {
    add(inventory, "fidelity", "method code 4", {{fmt::kMethod, 4}});
    for (const std::uint8_t method : bytes_list({1, 2, 3})) {
        const std::string label = "method " + gen::num(method);
        add_range(inventory, "fidelity", label + ", DA", fmt::kDa, 15, {{fmt::kMethod, method}});
        add_range(inventory, "fidelity", label + ", DR", fmt::kDr, 15, {{fmt::kMethod, method}});
        add(inventory, "fidelity", label + ", A* largest and R* too large",
            {{fmt::kMethod, method}},
            {{fmt::kAbsoluteConstant, kCodeTop}, {fmt::kRelativeConstant, kCodePast}});
        add(inventory, "fidelity", label + ", A* too large and R* largest",
            {{fmt::kMethod, method}},
            {{fmt::kAbsoluteConstant, kCodePast}, {fmt::kRelativeConstant, kCodeTop}});
        add(inventory, "fidelity", label + ", absolute assignment code 2",
            {{fmt::kMethod, method}, {fmt::kAbsoluteAssignment, 2}});
        add(inventory, "fidelity", label + ", relative assignment code 2",
            {{fmt::kMethod, method}, {fmt::kRelativeAssignment, 2}});
        add(inventory, "fidelity", label + ", band dependent, constants ignored",
            {{fmt::kMethod, method}, {fmt::kAbsoluteAssignment, 1}, {fmt::kRelativeAssignment, 1}},
            {{fmt::kAbsoluteConstant, kCodePast}, {fmt::kRelativeConstant, kCodePast}});
        for (const std::uint32_t code : {kCodeTop, kCodePast}) {
            add(inventory, "fidelity", label + ", band a_z code " + gen::num(code),
                {{fmt::kMethod, method},
                 {fmt::kAbsoluteAssignment, 1},
                 {fmt::kRelativeAssignment, 1}},
                {{fmt::kBandAbsolute, code}});
            add(inventory, "fidelity", label + ", band r_z code " + gen::num(code),
                {{fmt::kMethod, method},
                 {fmt::kAbsoluteAssignment, 1},
                 {fmt::kRelativeAssignment, 1}},
                {{fmt::kBandRelative, code}});
        }
        add(inventory, "fidelity", label + ", periodic, constants and band values ignored",
            {{fmt::kMethod, method}, {fmt::kPeriodic, 1}, {fmt::kAbsoluteAssignment, 1}},
            {{fmt::kBandAbsolute, kCodePast}, {fmt::kRelativeConstant, kCodePast}});
        add_range(inventory, "fidelity", label + ", u", fmt::kPeriodExponent, 10,
                  {{fmt::kMethod, method}, {fmt::kPeriodic, 1}});
    }
    add(inventory, "fidelity", "periodic updating with lossless fidelity", {{fmt::kPeriodic, 1}});
}

inline void add_band_cases(gen::Inventory &inventory) {
    for (const std::uint32_t theta : {2U, 6U}) {
        const auto byte = static_cast<std::uint8_t>(theta);
        add(inventory, "bands", "damping code 2, Theta byte " + gen::num(theta),
            {{fmt::kTheta, byte}, {fmt::kDamping, 2}});
        add(inventory, "bands", "damping one past the range, Theta byte " + gen::num(theta),
            {{fmt::kTheta, byte}, {fmt::kDamping, 6}});
        add(inventory, "bands", "offset largest, absolute limits, Theta byte " + gen::num(theta),
            {{fmt::kTheta, byte}, {fmt::kOffset, 2}, {fmt::kMethod, 1}});
        add(inventory, "bands", "offset one past the range, Theta byte " + gen::num(theta),
            {{fmt::kTheta, byte}, {fmt::kOffset, 6}, {fmt::kMethod, 1}});
        add(inventory, "bands", "offset with lossless fidelity, Theta byte " + gen::num(theta),
            {{fmt::kTheta, byte}, {fmt::kOffset, 2}});
    }
    add_range(inventory, "bands", "intra-band offset, full mode", fmt::kIntraOffset, 12);
    add(inventory, "bands", "intra-band offset ignored in reduced mode",
        {{fmt::kMode, 1}, {fmt::kIntraOffset, 1}});
    add_range(inventory, "bands", "inter-band offset in use", fmt::kInterOffset, 12);
    add(inventory, "bands", "inter-band offset beyond P* ignored",
        {{fmt::kSpecialIndex, 14}, {fmt::kInterOffset, 1}});
    for (const std::uint32_t code : {1U, kCodeBelow, 9U, kCodeTop, kCodePast}) {
        add(inventory, "bands", "directional component code " + gen::num(code),
            {{fmt::kInitMethod, 1}, {fmt::kQ, 7}}, {{fmt::kDirectionalInit, code}});
        add(inventory, "bands", "central component code " + gen::num(code),
            {{fmt::kInitMethod, 1}, {fmt::kQ, 7}}, {{fmt::kCentralInit, code}});
        add(inventory, "bands", "central component beyond P* code " + gen::num(code),
            {{fmt::kInitMethod, 1}, {fmt::kQ, 7}, {fmt::kSpecialIndex, 9}},
            {{fmt::kCentralInit, code}});
        add(inventory, "bands", "directional component in reduced mode code " + gen::num(code),
            {{fmt::kInitMethod, 1}, {fmt::kMode, 1}}, {{fmt::kDirectionalInit, code}});
    }
}

inline void add_encoding_cases(gen::Inventory &inventory) {
    add_range(inventory, "encoding", "B", fmt::kWordSize, 8);
    add_range(inventory, "encoding", "M", fmt::kDepth, 4);
    add(inventory, "encoding", "BSQ, M ignored", {{fmt::kOrder, 1}, {fmt::kDepth, 1}});
    add(inventory, "encoding", "order code 2", {{fmt::kOrder, 2}});
    add(inventory, "encoding", "BSQ with periodic updating",
        {{fmt::kOrder, 1}, {fmt::kPeriodic, 1}, {fmt::kMethod, 1}});
    add(inventory, "encoding", "coder code 3", {{fmt::kCoder, 3}});
    for (const std::uint8_t coder : bytes_list({0, 1})) {
        const std::string label = coder == 0 ? "sample-adaptive" : "hybrid";
        add_range(inventory, "encoding", label + " Umax", fmt::kUmax, 25, {{fmt::kCoder, coder}});
        add_range(inventory, "encoding", label + " gamma0", fmt::kGamma0, 8,
                  {{fmt::kCoder, coder}, {fmt::kGammaStar, 9}});
        add_range(inventory, "encoding", label + " gamma*", fmt::kGammaStar, 8,
                  {{fmt::kCoder, coder}});
        add(inventory, "encoding", label + " gamma* below gamma0 + 1",
            {{fmt::kCoder, coder}, {fmt::kGamma0, 7}, {fmt::kGammaStar, 3}});
    }
    add_range(inventory, "encoding", "accumulator constant K", fmt::kConstantK, 15);
    add_range(inventory, "encoding", "accumulator table value", fmt::kTableValue, 15,
              {{fmt::kUseConstant, 0}});
    add(inventory, "encoding", "accumulator table one entry short",
        {{fmt::kUseConstant, 0}, {fmt::kTableSize, 7}});
    add(inventory, "encoding", "D 2: K must be 0", {{fmt::kDynamicRange, 2}, {fmt::kConstantK, 3}});
    for (const std::uint32_t code : {0U, kCodeTop, kCodePast}) {
        add(inventory, "encoding", "hybrid initial accumulator code " + gen::num(code),
            {{fmt::kCoder, 1}}, {{fmt::kAccumulator, code}});
    }
    add(inventory, "encoding", "hybrid accumulators one entry short",
        {{fmt::kCoder, 1}, {fmt::kTableSize, 15}});
    for (std::uint8_t block = 0; block < 8U; ++block) {
        add(inventory, "encoding", "block size code " + gen::num(block),
            {{fmt::kCoder, 2}, {fmt::kBlockSize, block}});
    }
    for (const std::uint32_t code : {0U, kCodeTop, kCodeBelow, kCodePast}) {
        add(inventory, "encoding", "reference sample interval code " + gen::num(code),
            {{fmt::kCoder, 2}}, {{fmt::kReferenceInterval, code}});
    }
    add(inventory, "encoding", "restricted codes with D 4",
        {{fmt::kCoder, 2}, {fmt::kDynamicRange, 4}, {fmt::kRestricted, 1}});
    add(inventory, "encoding", "restricted codes with D 5",
        {{fmt::kCoder, 2}, {fmt::kDynamicRange, 5}, {fmt::kRestricted, 1}});
}

inline void add_header_flag_cases(gen::Inventory &inventory) {
    for (unsigned bit = 0; bit < 9U; ++bit) {
        const auto low = static_cast<std::uint8_t>((1U << bit) & 0xFFU);
        const auto high = static_cast<std::uint8_t>((1U << bit) >> 8U);
        add(inventory, "header", "only header flag " + gen::num(bit) + " set, baseline",
            {{fmt::kHeaderFlagsLow, low}, {fmt::kHeaderFlagsHigh, high}});
        add(inventory, "header",
            "header flag " + gen::num(bit) +
                " with custom weights, Theta 2, and an accumulator table",
            {{fmt::kHeaderFlagsLow, low},
             {fmt::kHeaderFlagsHigh, high},
             {fmt::kInitMethod, 1},
             {fmt::kTheta, 4},
             {fmt::kUseConstant, 0}});
    }
    for (const std::uint8_t flags : bytes_list({0x03, 0x18, 0x38, 0x48, 0xC8, 0xF8, 0xFF})) {
        add(inventory, "header", "header flags " + gen::num(flags) + " with Theta 2",
            {{fmt::kHeaderFlagsLow, flags}, {fmt::kTheta, 4}, {fmt::kInitMethod, 1}});
    }
    add(inventory, "header", "accumulator table flag with the hybrid coder",
        {{fmt::kHeaderFlagsHigh, 1}, {fmt::kCoder, 1}, {fmt::kUseConstant, 0}});
    for (const std::uint8_t flags : bytes_list({0x00, 0x08, 0x18, 0x48, 0x58})) {
        for (const std::uint8_t special : bytes_list({0, 2})) {
            add(inventory, "header",
                "band " + gen::num(special) + " with its own damping, flags " + gen::num(flags),
                {{fmt::kHeaderFlagsLow, flags},
                 {fmt::kTheta, 4},
                 {fmt::kDamping, 2},
                 {fmt::kSpecialBand, special}});
            add(inventory, "header",
                "band " + gen::num(special) + " with its own offset, flags " + gen::num(flags),
                {{fmt::kHeaderFlagsLow, flags},
                 {fmt::kTheta, 4},
                 {fmt::kOffset, 2},
                 {fmt::kMethod, 1},
                 {fmt::kSpecialBand, special}});
        }
    }
    add(inventory, "header", "intra offset without the offset flag", {{fmt::kIntraOffset, 9}});
    add(inventory, "header", "intra offset in reduced mode without the offset flag",
        {{fmt::kIntraOffset, 9}, {fmt::kMode, 1}});
    add(inventory, "header", "inter offset without the offset flag", {{fmt::kInterOffset, 9}});
    add(inventory, "header", "inter offset with the offset flag",
        {{fmt::kInterOffset, 9}, {fmt::kHeaderFlagsLow, 1}});
}

inline void add_table_cases(gen::Inventory &inventory) {
    add(inventory, "tables", "16 tables", {{fmt::kTableCount, 255}});
    add(inventory, "tables", "two tables", {{fmt::kTableCount, 2}});
    for (const std::uint8_t purpose : bytes_list({0, 4, 5, 9, 10, 15, 16})) {
        add(inventory, "tables", "purpose " + gen::num(purpose),
            {{fmt::kTableCount, 1}, {fmt::kTablePurpose, purpose}});
    }
    for (const std::uint8_t data : bytes_list({15, 16})) {
        add(inventory, "tables", "user-defined data " + gen::num(data),
            {{fmt::kTableCount, 1}, {fmt::kTableUserData, data}});
    }
    for (std::uint8_t structure = 0; structure < 5U; ++structure) {
        for (const std::uint8_t count : bytes_list({0, 1, 2})) {
            add(inventory, "tables",
                "structure " + gen::num(structure) + ", element count code " + gen::num(count),
                {{fmt::kTableCount, 1},
                 {fmt::kTableStructure, structure},
                 {fmt::kElementCount, count}});
        }
    }
    add(inventory, "tables", "type code 3", {{fmt::kTableCount, 1}, {fmt::kTableType, 3}});
    for (const std::uint8_t type : bytes_list({0, 1})) {
        add_range(inventory, "tables", "integer type " + gen::num(type) + " DI", fmt::kTableDepth,
                  32, {{fmt::kTableCount, 1}, {fmt::kTableType, type}});
    }
    add_range(inventory, "tables", "float DF", fmt::kTableSignificand, 23,
              {{fmt::kTableCount, 1}, {fmt::kTableType, 2}});
    add_range(inventory, "tables", "float DE", fmt::kTableExponent, 7,
              {{fmt::kTableCount, 1}, {fmt::kTableType, 2}, {fmt::kTableBias, 0}});
    for (const std::uint8_t bias : bytes_list({31, 32})) {
        add(inventory, "tables", "float bias " + gen::num(bias) + " with DE 5",
            {{fmt::kTableCount, 1}, {fmt::kTableType, 2}, {fmt::kTableBias, bias}});
    }
    for (const std::uint8_t type : bytes_list({0, 2})) {
        for (const std::uint32_t code : {kCodeTop, kCodePast}) {
            add(inventory, "tables",
                "type " + gen::num(type) + ", one element of code " + gen::num(code),
                {{fmt::kTableCount, 1}, {fmt::kTableType, type}, {fmt::kSpecialElement, 2}},
                {{fmt::kElementValue, code}});
        }
    }
}

inline void add_params_cases(gen::Inventory &inventory) {
    add_image_cases(inventory);
    add_structure_cases(inventory);
    add_fidelity_cases(inventory);
    add_band_cases(inventory);
    add_encoding_cases(inventory);
    add_header_flag_cases(inventory);
    add_table_cases(inventory);
}

} // namespace gen123::params

#endif // CCSDS123X0B2_MAIN_GEN_PREDICTOR_PARAMS_CASES_HPP
