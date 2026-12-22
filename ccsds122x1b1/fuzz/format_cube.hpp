// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_core_vs_reference and fuzz_header_vs_reference, described once for the
// harnesses (parse) and for the case generator (serialize). Both harnesses run the production core
// and the independent reference model (reference/) on the same small cube and the same
// parameters. Little endian; parsing never fails (bytes past the end read as zero, out-of-range
// values are reduced by modulo).
//
// Fixed part, 40 bytes:
//
//   0      mode        bit 0: literal (the samples and the elements of Q and V are in the tail);
//                      bit 1: Full32 (the model writes 32 for both bit depths of the AAT; the core
//                      must read them); bit 2: layout only (no cube: the sizes of
//                      bytes 28 to 39 are used, the headers are compared without samples);
//                      bit 3: tamper (fuzz_header_vs_reference inverts one bit of the header of
//                      the collection that byte 38 selects, modulo their number; bytes 30 to 33,
//                      modulo the length in bits, select the bit; it compares how the core and the
//                      model read the result); bit 4: cut (instead, the header is cut after the
//                      number of bytes that bytes 30 to 33 select, modulo its length)
//   1      transform   value % 4: 0 identity, 1 IWT, 2 POT, 3 AAT
//   2      depth       n, 1 + value % 16
//   3      flags       bit 0: signed samples; bit 1: stable flip mode; bit 2: independent bands
//                      (noise); bit 3: extreme samples (smallest or largest value); bit 4: extreme
//                      elements of Q and V; bit 5: R is 1 + value % 12 as it is (else the smallest
//                      R that equation 92 allows, times 1 + value % 3); bit 6: every band is a
//                      constant; bit 7: many bands (see bytes 12-13)
//   4      upshift     U, value % 16 (U - D above 5 is a pair that the standard refuses)
//   5      downshift   D, value % 16
//   6      omega       9 + value % 8
//   7      height      F = 2^(value % 6)
//   8-9    width       NX, 17 + value % 24
//   10-11  lines       NY, 17 + value % 160
//   12-13  bands       NZ, 1 + value % 40 (reduced so that the cube has at most 20000 samples);
//   with
//                      bit 7 of the flags, 1 + value % 700 (at most 300000 samples, at most 60
//                      bands for the AAT)
//   14     blocks      S', 16 + value % 48
//   15     segments    R factor (see bit 5 of the flags)
//   16     word        W, 1 + value % 8
//   17     user        User-Defined Data
//   18     setup       value % 3: 0 no Setup Metadata, 1 in the first collection only, 2 in all
//   19     psi         Psi, value % 33 (32 is the value that the 5-bit field cannot hold)
//   20-21  outputs     NTZ of the AAT, 1 + value % NZ
//   22     share       value % 9: regions 2^value in a row use the same Q and V (AAT)
//   23     reserved    0
//   24-27  seed        seeds the pseudo-random stream
//   28-29  big width   NX of the layout-only mode, 17 + value % 65520 (17 to 65536)
//   30-33  big lines   NY of the layout-only mode, 17 + value % 1000000
//   34-37  big blocks  S' of the layout-only mode, 16 + value % 1048561 (16 to 2^20)
//   38-39  big factor  R factor of the layout-only mode
//
// Tail, generated mode: one byte per (region, band), counted around, the gain of the band in that
// region: (value % 5) - 2 halves of a signal that every band of the region shares (no bytes: gain
// 0). The elements of Q and V are drawn from the stream seeded by the seed, with at most 2^32
// (extreme elements: also -2^31, 2^31 - 1, 0, 1, -1), and made smaller when the largest output
// would not fit the downshift (the dynamic range of the AAT is the user's to bound, G120.3 5.2.4).
// Tail, literal mode: the samples, 4 bytes each, signed, band after band, line after line; then,
// for each group of regions that share Q and V, the NZ elements of V and the NTZ x NZ elements of Q
// (row by row), 4 bytes each, signed. Nothing is changed, so a literal case can break the range
// of the AAT and then the harness only compares what it can.
#ifndef CCSDS122X1B1_FUZZ_FORMAT_CUBE_HPP
#define CCSDS122X1B1_FUZZ_FORMAT_CUBE_HPP

#include "../../common/fuzz/format_field.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <span>
#include <vector>

namespace inputfmt::cube {

__extension__ typedef __int128 Int128; ///< exact bounds of the AAT

inline constexpr std::size_t kHeaderBytes = 40;
inline constexpr std::size_t kMaxSamples = 20000;
inline constexpr std::size_t kMaxSamplesMany = 300000;

inline constexpr Field kByte{.offset = 0, .size = 1};
inline constexpr Field kHalf{.offset = 0, .size = 2};
inline constexpr Field kWord{.offset = 0, .size = 4};

/// The flags of byte 3.
inline constexpr unsigned kSigned = 1U;
inline constexpr unsigned kStable = 2U;
inline constexpr unsigned kIndependent = 4U;
inline constexpr unsigned kExtremeSamples = 8U;
inline constexpr unsigned kExtremeElements = 16U;
inline constexpr unsigned kRawFactor = 32U;
inline constexpr unsigned kConstantBands = 64U;
inline constexpr unsigned kManyBands = 128U;

/// The Q and V of a group of regions.
struct Elements {
    std::vector<std::int64_t> v; ///< NZ elements
    std::vector<std::int64_t> q; ///< NTZ x NZ elements, row by row
};

/// What an input stands for.
struct CubeInput {
    bool literal = false;
    bool full32 = false;
    bool layout_only = false;
    bool tamper = false;
    bool cut = false;
    std::uint64_t tamper_position = 0;
    std::uint64_t tamper_collection = 0;
    unsigned transform = 0;
    unsigned depth = 8;
    unsigned flags = 0;
    unsigned upshift = 0;
    unsigned downshift = 0;
    unsigned omega = 9;
    unsigned region_height = 1;
    std::uint64_t width = 17;
    std::uint64_t lines = 17;
    std::uint64_t bands = 1;
    std::uint64_t outputs = 1;
    std::uint64_t blocks = 16;  ///< S'
    std::uint64_t segments = 1; ///< R
    unsigned word = 1;
    unsigned user = 0;
    unsigned setup = 2;
    unsigned psi = 0;
    unsigned share = 0;
    std::uint32_t seed = 0;
    std::uint64_t factor = 0;          ///< the byte that gives R (the factor, or R - 1)
    std::vector<std::int64_t> samples; ///< (z * lines + y) * width + x
    std::vector<Elements> groups;      ///< one per group of 2^share regions (AAT)
    std::vector<std::uint8_t> tail;    ///< the tail of a generated input, for the serializer only

    [[nodiscard]] bool is_signed() const { return (flags & kSigned) != 0U; }
    [[nodiscard]] bool stable() const { return (flags & kStable) != 0U; }
};

/// @param[in] width NX.
/// @param[in] blocks S'.
/// @param[in] factor the multiple of the smallest R.
/// @return the smallest R with (S' R) mod ceil(NX / 8) = 0, times the factor.
[[nodiscard]] inline std::uint64_t equation_92_segments(std::uint64_t width, std::uint64_t blocks,
                                                        std::uint64_t factor) {
    const std::uint64_t columns = (width + 7U) / 8U;
    return columns / std::gcd(blocks, columns) * factor;
}

/// A small pseudo-random generator (the stream of the input).
class Random {
  public:
    /// @param[in] seed the seed.
    explicit Random(std::uint64_t seed) : state_((seed * 2862933555777941757ULL) + 3037000493ULL) {}

    /// @return the next 40 bits.
    std::uint64_t next() {
        state_ = (state_ * 6364136223846793005ULL) + 1442695040888963407ULL;
        return state_ >> 24U;
    }

    /// @param[in] count the number of values, at least 1.
    /// @return a value from 0 to count - 1.
    std::uint64_t below(std::uint64_t count) { return next() % count; }

  private:
    std::uint64_t state_;
};

/// @param[in] in the input with its sizes.
/// @return the number of regions of the image, ceil(NY / F).
[[nodiscard]] inline std::uint64_t region_total(const CubeInput &in) {
    return (in.lines + in.region_height - 1U) / in.region_height;
}

/// @param[in] in the input with its sizes.
/// @return the number of groups of regions that share Q and V.
[[nodiscard]] inline std::uint64_t group_total(const CubeInput &in) {
    const std::uint64_t size = std::uint64_t{1} << in.share;
    return (region_total(in) + size - 1U) / size;
}

namespace detail {

/// @param[in] raw a word.
/// @param[in] extreme whether the elements are extreme values.
/// @return an element of Q or V.
[[nodiscard]] inline std::int64_t element(std::uint64_t raw, bool extreme) {
    if (extreme) {
        const std::int64_t table[7] = {
            -testing122x1::pow2_i64(31), testing122x1::pow2_i64(31) - 1, 0, 1, -1,
            testing122x1::pow2_i64(30),  -testing122x1::pow2_i64(30)};
        const std::uint64_t choice = raw & 7U;
        return choice < 7U ? table[choice] : static_cast<std::int8_t>((raw >> 8U) & 0xFFU);
    }
    const unsigned bits = 1U + static_cast<unsigned>((raw >> 27U) % 32U);
    const std::uint64_t mask = bits >= 32U ? 0xFFFFFFFFULL : ((std::uint64_t{1} << bits) - 1U);
    const std::uint64_t low = raw & mask;
    const std::uint64_t sign = std::uint64_t{1} << (bits - 1U);
    return static_cast<std::int64_t>(low) -
           ((low & sign) != 0U ? static_cast<std::int64_t>(mask) + 1 : 0);
}

/// @param[in,out] in the input with its sizes, filled with the samples.
/// @param[in] data the whole input.
inline void generate_samples(CubeInput &in, std::span<const std::uint8_t> data) {
    Random random(in.seed);
    const std::int64_t half = testing122x1::pow2_i64(in.depth - 1U);
    const std::int64_t low = in.is_signed() ? -half : 0;
    const std::int64_t high = in.is_signed() ? half - 1 : (2 * half) - 1;
    const Region tail = tail_region(data.size(), kHeaderBytes);
    const std::size_t plane = static_cast<std::size_t>(in.width * in.lines);
    std::vector<std::int64_t> common(plane);
    std::generate(common.begin(), common.end(), [&random, half]() {
        return static_cast<std::int64_t>(random.below(static_cast<std::uint64_t>(2 * half))) - half;
    });
    in.samples.assign(plane * in.bands, 0);
    for (std::uint64_t z = 0; z < in.bands; ++z) {
        const std::int64_t constant =
            low +
            static_cast<std::int64_t>(random.below(static_cast<std::uint64_t>(high - low + 1)));
        for (std::uint64_t y = 0; y < in.lines; ++y) {
            const std::uint64_t r = y / in.region_height;
            const std::size_t at = static_cast<std::size_t>((r * in.bands) + z);
            const int gain =
                ((in.flags & kIndependent) != 0U || tail.size == 0U)
                    ? 0
                    : static_cast<int>(get(data, kHeaderBytes + (at % tail.size), kByte) % 5U) - 2;
            for (std::uint64_t x = 0; x < in.width; ++x) {
                std::int64_t value = 0;
                const std::int64_t signal = common[static_cast<std::size_t>((y * in.width) + x)];
                const std::uint64_t raw = random.next();
                if ((in.flags & kConstantBands) != 0U) {
                    value = constant;
                } else if ((in.flags & kExtremeSamples) != 0U) {
                    value = (raw & 1U) != 0U ? high : low;
                } else if (gain == 0) {
                    value = low + static_cast<std::int64_t>(
                                      raw % static_cast<std::uint64_t>(high - low + 1));
                } else {
                    const std::int64_t noise =
                        static_cast<std::int64_t>(
                            raw % static_cast<std::uint64_t>(std::max<std::int64_t>(half / 4, 1))) -
                        (half / 8);
                    value = std::clamp(((signal * gain) / 2) + noise, -half, half - 1);
                    value = in.is_signed() ? value : value + half;
                }
                in.samples[static_cast<std::size_t>((((z * in.lines) + y) * in.width) + x)] = value;
            }
        }
    }
}

/// @param[in] in the input.
/// @param[in] elements Q and V of a group.
/// @return the largest absolute value that an output of the AAT can take, an upper bound:
/// the sum over the NZ inputs of ceil(|q| (|x| + |v|) / 2^Psi) + 1, for the worst row.
[[nodiscard]] inline Int128 aat_bound(const CubeInput &in, const Elements &elements) {
    const std::int64_t half = testing122x1::pow2_i64(in.depth - 1U);
    const Int128 largest = static_cast<Int128>(in.is_signed() ? half : (2 * half) - 1) *
                           (std::int64_t{1} << in.upshift);
    Int128 worst = 0;
    const std::size_t nz = static_cast<std::size_t>(in.bands);
    for (std::size_t j = 0; j < in.outputs; ++j) {
        Int128 sum = 0;
        for (std::size_t i = 0; i < nz; ++i) {
            const Int128 q = elements.q[(j * nz) + i];
            const Int128 v = elements.v[i];
            const Int128 magnitude = (q < 0 ? -q : q) * (largest + (v < 0 ? -v : v));
            sum += (magnitude >> in.psi) + 2;
        }
        worst = std::max(worst, sum);
    }
    return worst;
}

/// Halves the elements of Q and V until every output fits the downshift (and 62 bits).
///
/// @param[in] in the input.
/// @param[in,out] elements Q and V of a group.
inline void bound_elements(const CubeInput &in, Elements &elements) {
    const Int128 limit = (static_cast<Int128>(testing122x1::pow2_i64(31) - 1) << in.downshift);
    while (aat_bound(in, elements) > limit) {
        const auto halve = [](std::int64_t value) { return value / 2; };
        std::transform(elements.q.begin(), elements.q.end(), elements.q.begin(), halve);
        std::transform(elements.v.begin(), elements.v.end(), elements.v.begin(), halve);
    }
}

} // namespace detail

/// @param[in] in an input.
/// @return whether every output of the AAT of the input fits the downshift: false only for
/// literal elements that do not respect the bound (the generated ones always do).
[[nodiscard]] inline bool aat_within_range(const CubeInput &in) {
    const Int128 limit = static_cast<Int128>(testing122x1::pow2_i64(31) - 1) << in.downshift;
    return std::all_of(in.groups.begin(), in.groups.end(), [&](const Elements &elements) {
        return detail::aat_bound(in, elements) <= limit;
    });
}

/// @param[in] data any input.
/// @return what it stands for.
[[nodiscard]] inline CubeInput parse(std::span<const std::uint8_t> data) {
    CubeInput in;
    const std::uint64_t mode = get(data, 0, kByte);
    in.literal = (mode & 1U) != 0U;
    in.full32 = (mode & 2U) != 0U;
    in.layout_only = (mode & 4U) != 0U;
    in.tamper = (mode & 8U) != 0U;
    in.cut = (mode & 16U) != 0U;
    in.tamper_position = get(data, 30, kWord);
    in.tamper_collection = get(data, 38, kByte);
    in.transform = static_cast<unsigned>(get(data, 1, kByte) % 4U);
    in.depth = 1U + static_cast<unsigned>(get(data, 2, kByte) % 16U);
    in.flags = static_cast<unsigned>(get(data, 3, kByte));
    in.upshift = static_cast<unsigned>(get(data, 4, kByte) % 16U);
    in.downshift = static_cast<unsigned>(get(data, 5, kByte) % 16U);
    in.omega = 9U + static_cast<unsigned>(get(data, 6, kByte) % 8U);
    in.region_height = 1U << static_cast<unsigned>(get(data, 7, kByte) % 6U);
    in.width = 17U + (get(data, 8, kHalf) % 24U);
    in.lines = 17U + (get(data, 10, kHalf) % 160U);
    in.bands = 1U + (get(data, 12, kHalf) % 40U);
    in.blocks = 16U + (get(data, 14, kByte) % 48U);
    in.factor = get(data, 15, kByte);
    in.word = 1U + static_cast<unsigned>(get(data, 16, kByte) % 8U);
    in.user = static_cast<unsigned>(get(data, 17, kByte));
    in.setup = static_cast<unsigned>(get(data, 18, kByte) % 3U);
    in.psi = static_cast<unsigned>(get(data, 19, kByte) % 33U);
    in.share = static_cast<unsigned>(get(data, 22, kByte) % 9U);
    in.seed = static_cast<std::uint32_t>(get(data, 24, kWord));
    if (in.layout_only) {
        in.width = 17U + (get(data, 28, kHalf) % 65520U);
        in.lines = 17U + (get(data, 30, kWord) % 1000000U);
        in.blocks = 16U + (get(data, 34, kWord) % 1048561U);
        in.factor = get(data, 38, kHalf);
    } else {
        const bool many = (in.flags & kManyBands) != 0U;
        if (many) {
            in.bands = 1U + (get(data, 12, kHalf) % 700U);
            in.bands = in.transform == 3U ? std::min<std::uint64_t>(in.bands, 60U) : in.bands;
        }
        const std::uint64_t cap = std::max<std::uint64_t>(
            1U, (many ? kMaxSamplesMany : kMaxSamples) / (in.width * in.lines));
        in.bands = std::min(in.bands, cap);
    }
    in.outputs = 1U + (get(data, 20, kHalf) % in.bands);
    if ((in.flags & kRawFactor) != 0U) {
        in.segments = 1U + (in.factor % 12U);
    } else if (in.layout_only) {
        const std::uint64_t smallest = equation_92_segments(in.width, in.blocks, 1);
        // NOLINTNEXTLINE(clang-analyzer-core.DivideZero): smallest is at least 3
        in.segments = smallest * (1U + (in.factor % (65536U / smallest)));
    } else {
        in.segments = equation_92_segments(in.width, in.blocks, 1U + (in.factor % 3U));
    }
    if (in.layout_only) {
        return in;
    }
    const std::size_t nz = static_cast<std::size_t>(in.bands);
    const std::size_t plane = static_cast<std::size_t>(in.width * in.lines);
    const std::size_t matrix = static_cast<std::size_t>(in.outputs) * nz;
    const std::uint64_t groups = group_total(in);
    if (in.literal) {
        std::size_t at = kHeaderBytes;
        in.samples.reserve(plane * nz);
        for (std::size_t i = 0; i < plane * nz; ++i, at += 4) {
            in.samples.push_back(static_cast<std::int32_t>(get(data, at, kWord)));
        }
        for (std::uint64_t g = 0; g < groups && in.transform == 3U; ++g) {
            Elements elements;
            for (std::size_t i = 0; i < nz + matrix; ++i, at += 4) {
                (i < nz ? elements.v : elements.q)
                    .push_back(static_cast<std::int32_t>(get(data, at, kWord)));
            }
            in.groups.push_back(elements);
        }
        return in;
    }
    detail::generate_samples(in, data);
    if (in.transform == 3U) {
        Random random(static_cast<std::uint64_t>(in.seed) + 1U);
        for (std::uint64_t g = 0; g < groups; ++g) {
            Elements elements;
            for (std::size_t i = 0; i < nz + matrix; ++i) {
                (i < nz ? elements.v : elements.q)
                    .push_back(detail::element(random.next(), (in.flags & kExtremeElements) != 0U));
            }
            detail::bound_elements(in, elements);
            in.groups.push_back(elements);
        }
    }
    return in;
}

/// @param[in] in an input to write. A literal input has its samples (and the groups of the AAT)
/// written as the tail; any other has `in.tail` (the gain bytes) as the tail. In the layout-only
/// mode the sizes are those of bytes 28 to 39; with tamper or cut, bytes 30 to 33 and 38 select
/// the bit or the length and the collection.
/// @return the bytes of the file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const CubeInput &in) {
    require(in.transform < 4 && in.depth >= 1 && in.depth <= 16 && in.upshift < 16 &&
            in.downshift < 16 && in.omega >= 9 && in.omega <= 16 && in.word >= 1 && in.word <= 8 &&
            in.setup < 3 && in.psi < 33 && in.share < 9 && in.bands >= 1 && in.outputs >= 1 &&
            in.outputs <= in.bands);
    unsigned code = 0;
    while ((1U << code) < in.region_height) {
        ++code;
    }
    require(code < 6 && (1U << code) == in.region_height);
    std::vector<std::uint8_t> out;
    put(out, 0, kByte,
        (in.literal ? 1U : 0U) | (in.full32 ? 2U : 0U) | (in.layout_only ? 4U : 0U) |
            (in.tamper ? 8U : 0U) | (in.cut ? 16U : 0U));
    put(out, 1, kByte, in.transform);
    put(out, 2, kByte, in.depth - 1U);
    put(out, 3, kByte, in.flags);
    put(out, 4, kByte, in.upshift);
    put(out, 5, kByte, in.downshift);
    put(out, 6, kByte, in.omega - 9U);
    put(out, 7, kByte, code);
    put(out, 16, kByte, in.word - 1U);
    put(out, 17, kByte, in.user);
    put(out, 18, kByte, in.setup);
    put(out, 19, kByte, in.psi);
    put(out, 20, kHalf, in.outputs - 1U);
    put(out, 22, kByte, in.share);
    put(out, 24, kWord, in.seed);
    put(out, kHeaderBytes - 1U, kByte, 0);
    if (in.layout_only) {
        require(in.width >= 17 && in.width <= 65536 && in.lines >= 17 && in.blocks >= 16);
        put(out, 28, kHalf, in.width - 17U);
        put(out, 30, kWord, in.lines - 17U);
        put(out, 34, kWord, in.blocks - 16U);
        put(out, 38, kHalf, in.factor);
        return out;
    }
    require(in.width >= 17 && in.width < 41 && in.lines >= 17 && in.lines < 177 &&
            in.blocks >= 16 && in.blocks < 64 && in.factor < 256);
    put(out, 8, kHalf, in.width - 17U);
    put(out, 10, kHalf, in.lines - 17U);
    put(out, 12, kHalf, in.bands - 1U);
    put(out, 14, kByte, in.blocks - 16U);
    put(out, 15, kByte, in.factor);
    if (in.tamper || in.cut) {
        put(out, 30, kWord, in.tamper_position);
        put(out, 38, kByte, in.tamper_collection);
    }
    if (!in.literal) {
        out.insert(out.end(), in.tail.begin(), in.tail.end());
        return out;
    }
    std::size_t at = kHeaderBytes;
    const auto word = [&](std::int64_t value) {
        put(out, at, kWord,
            static_cast<std::uint64_t>(
                static_cast<std::uint32_t>(static_cast<std::int32_t>(value))));
        at += 4;
    };
    for (const std::int64_t value : in.samples) {
        word(value);
    }
    for (const Elements &elements : in.groups) {
        for (const std::int64_t value : elements.v) {
            word(value);
        }
        for (const std::int64_t value : elements.q) {
            word(value);
        }
    }
    return out;
}

} // namespace inputfmt::cube

#endif // CCSDS122X1B1_FUZZ_FORMAT_CUBE_HPP
