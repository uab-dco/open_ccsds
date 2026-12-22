// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shows that the hardware-ready core compiles as strict C++17: this program includes every core
// header, instantiates the templates, and is compiled with -std=c++17 -Wpedantic and warnings as
// errors (see ../CMakeLists.txt). The static assertions are a few facts that the standard states
// outright.
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x0b2/core/ac_depth_coder.hpp>
#include <ccsds122x0b2/core/array_view.hpp>
#include <ccsds122x0b2/core/bit_depths.hpp>
#include <ccsds122x0b2/core/bit_reader.hpp>
#include <ccsds122x0b2/core/bit_sink.hpp>
#include <ccsds122x0b2/core/bpe_encoder.hpp>
#include <ccsds122x0b2/core/bpe_tables.hpp>
#include <ccsds122x0b2/core/bpe_words.hpp>
#include <ccsds122x0b2/core/code_word.hpp>
#include <ccsds122x0b2/core/contracts.hpp>
#include <ccsds122x0b2/core/dc_coder.hpp>
#include <ccsds122x0b2/core/dc_tables.hpp>
#include <ccsds122x0b2/core/dwt_2d.hpp>
#include <ccsds122x0b2/core/dwt_int_1d.hpp>
#include <ccsds122x0b2/core/frame_transform.hpp>
#include <ccsds122x0b2/core/gaggle_coder.hpp>
#include <ccsds122x0b2/core/header.hpp>
#include <ccsds122x0b2/core/image_params.hpp>
#include <ccsds122x0b2/core/integer_math.hpp>
#include <ccsds122x0b2/core/limits.hpp>
#include <ccsds122x0b2/core/padding.hpp>
#include <ccsds122x0b2/core/segment_buffer.hpp>
#include <ccsds122x0b2/core/segment_decoder.hpp>
#include <ccsds122x0b2/core/segment_encoder.hpp>
#include <ccsds122x0b2/core/status.hpp>
#include <ccsds122x0b2/core/strided_view.hpp>
#include <ccsds122x0b2/core/subbands.hpp>
#include <ccsds122x0b2/core/weights.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

static_assert(__cplusplus == 201703L, "the core check is compiled as strict C++17");

namespace {

using ccsds122::Status;

static_assert(ccsds122::floor_div_pow2(-5, 1U) == -3 && ccsds122::floor_div_pow2(5, 1U) == 2 &&
              ccsds122::floor_div_pow2(-4, 2U) == -1 && ccsds122::floor_div_pow2(-1, 3U) == -1);
static_assert(ccsds122::pad_to_multiple_of_eight(17U) == 24U &&
              ccsds122::pad_to_multiple_of_eight(24U) == 24U);
static_assert(ccsds122::max_pixel_bit_depth(true, false) == 25U &&
              ccsds122::max_pixel_bit_depth(false, true) == 28U);
/// @param[in] width the width.
/// @return an unsigned 8-bit image of that width and 17 rows, for the integer DWT.
constexpr ccsds122::ImageParams image_of_width(std::uint32_t width) noexcept {
    ccsds122::ImageParams params;
    params.width = width;
    params.height = 17U;
    params.bit_depth = 8U;
    return params;
}

static_assert(ccsds122::validate_image_params(image_of_width(17U)) == Status::Ok &&
              ccsds122::validate_image_params(image_of_width(16U)) == Status::InvalidParameter);
// Table 3-4.
static_assert(ccsds122::bit_shift(ccsds122::standard_weights(), ccsds122::Subband::HH1) == 0U &&
              ccsds122::bit_shift(ccsds122::standard_weights(), ccsds122::Subband::LL3) == 3U);
// Table 4-8: BitDepthDC 12 and BitDepthAC 10 give q' = 6 (the first segment of Example 1 of
// 120.1-G-3).
static_assert(ccsds122::dc_quantization_prime(12U, 10U) == 6U);
static_assert(ccsds122::code_option_id(10U, 8U).length == 4U &&
              ccsds122::code_option_id(10U, 8U).bits == 8U);
static_assert(ccsds122::heuristic_code_option(16U, 4U, 0U) == 0U);
static_assert(ccsds122::symbol_of_word(ccsds122::WordKind::TypesC, 4U, 0U) == 10U &&
              ccsds122::symbol_code(2U, 0U, 3U).length == 3U &&
              ccsds122::symbol_code(2U, 0U, 3U).bits == 0U);
static_assert(ccsds122::block_position(1U).subband == ccsds122::Subband::HL3 &&
              ccsds122::block_position(63U).subband == ccsds122::Subband::HH1 &&
              ccsds122::block_position(63U).row_offset == 3U);
static_assert(ccsds122::code_word_bytes_of_field(0U) == 1U &&
              ccsds122::field_of_code_word_bytes(4U) == 6U);

constexpr std::size_t kSourceSize = 289U; // 17 x 17
constexpr std::size_t kPaddedSize = 576U; // 24 x 24
constexpr std::size_t kBlocksSize = 576U; // 9 blocks of 64 coefficients

/// Runs one image through every function of the core once.
///
/// @return whether everything worked.
bool check_image() {
    const ccsds122::ImageParams params = image_of_width(17U);
    const ccsds122::ImageGeometry g = ccsds122::image_geometry(params);
    std::array<std::int32_t, kSourceSize> source{};
    for (std::size_t i = 0U; i < source.size(); ++i) {
        source[i] = static_cast<std::int32_t>(i * 7U % 251U);
    }
    std::array<std::int32_t, kPaddedSize> padded{};
    std::array<std::int32_t, kPaddedSize> original{};
    std::array<std::int32_t, 24U> scratch{};
    bool ok = ccsds122::pad_image(params, {source.data(), source.size()},
                                  {padded.data(), padded.size()}) == Status::Ok;
    original = padded;
    ok = ok && ccsds122::dwt2d_forward(g, {padded.data(), padded.size()},
                                       {scratch.data(), scratch.size()}) == Status::Ok;
    const ccsds122::SubbandWeights weights = ccsds122::standard_weights();
    ccsds122::scale_subbands(g, weights, {padded.data(), padded.size()});
    std::array<std::int32_t, kBlocksSize> storage{};
    const ccsds122::SegmentBuffer segment({storage.data(), storage.size()}, 9U);
    ok = ok &&
         ccsds122::gather_segment(g, {padded.data(), padded.size()}, 0U, segment) == Status::Ok;
    ok = ok &&
         ccsds122::scatter_segment(g, segment, 0U, {padded.data(), padded.size()}) == Status::Ok;
    ccsds122::unscale_subbands(g, weights, {padded.data(), padded.size()});
    ok = ok && ccsds122::dwt2d_inverse(g, {padded.data(), padded.size()},
                                       {scratch.data(), scratch.size()}) == Status::Ok;
    std::array<std::int32_t, kSourceSize> image{};
    ok = ok && ccsds122::unpad_image(params, {padded.data(), padded.size()},
                                     {image.data(), image.size()}) == Status::Ok;
    return ok && padded == original && image == source && segment.block_count() == 9U;
}

/// Writes and reads one header with every part present.
///
/// @return whether it came back.
bool check_header() {
    ccsds122::SegmentHeader header;
    header.part1.start_image = true;
    header.part1.end_image = true;
    header.part1.bit_depth_dc = 12U;
    header.part1.bit_depth_ac = 10U;
    header.has_part2 = true;
    header.has_part3 = true;
    header.has_part4 = true;
    header.part3.segment_blocks = 16U;
    header.part4.image_width = 32U;
    std::array<std::uint8_t, ccsds122::kMaxHeaderBytes> bytes{};
    std::size_t written = 0U;
    ccsds122::SegmentHeader back;
    std::size_t consumed = 0U;
    const bool ok =
        ccsds122::write_segment_header(header, {bytes.data(), bytes.size()}, written) ==
            Status::Ok &&
        ccsds122::read_segment_header({bytes.data(), written}, back, consumed) == Status::Ok;
    return ok && written == ccsds122::kMaxHeaderBytes && consumed == written && bytes[0] == 0xC0U &&
           bytes[1] == 0x18U && bytes[2] == 0xA7U;
}

/// A sink that only counts the bits, to instantiate the coders.
struct CountingSink {
    std::uint64_t bits = 0U;
    void write_bits(std::uint32_t /*value*/, unsigned count) noexcept { bits += count; }
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return bits; }
    [[nodiscard]] static bool full() noexcept { return false; }
};

static_assert(ccsds122::is_bit_sink<CountingSink>::value);
static_assert(!ccsds122::is_bit_sink<int>::value);
static_assert(ccsds122::dc_bit_depth_of(-1) == 1U && ccsds122::dc_bit_depth_of(0) == 1U &&
              ccsds122::dc_bit_depth_of(127) == 8U && ccsds122::dc_bit_depth_of(-129) == 9U);
static_assert(ccsds122::map_difference(0, 1, 0, 3) == 1U &&
              ccsds122::map_difference(3, 2, 0, 3) == 1U);
static_assert(ccsds122::coefficient_type(5, 2U, 0U) == 1 &&
              ccsds122::coefficient_type(5, 1U, 0U) == 2 &&
              ccsds122::coefficient_type(5, 1U, 3U) == -1 &&
              ccsds122::coefficient_type(3, 2U, 0U) == 0);

/// Codes a small segment of 17 blocks through the whole chain.
///
/// @return whether it was accepted and wrote the header and some data.
bool check_segment() {
    constexpr std::uint32_t kBlocks = 17U;
    std::array<std::int32_t, std::size_t{kBlocks} * ccsds122::kBlockCoefficients> storage{};
    const ccsds122::SegmentBuffer segment({storage.data(), storage.size()}, kBlocks);
    for (std::uint32_t m = 0U; m < kBlocks; ++m) {
        segment.coefficient(m, 0U) = static_cast<std::int32_t>(m * 3U) - 20;
        segment.coefficient(m, 1U + m % 3U) = static_cast<std::int32_t>(m) - 8;
        segment.coefficient(m, 16U + m) = 1;
    }
    std::array<ccsds122::BlockHistory, kBlocks> history{};
    ccsds122::SegmentParams params;
    params.write_part2 = true;
    params.part2.seg_byte_limit = 300U;
    params.part2.use_fill = true;
    params.part4.custom_weights = true; // all exponents 0: no weights
    CountingSink sink;
    ccsds122::SegmentResult result;
    const Status status =
        ccsds122::encode_segment(params, segment, {history.data(), history.size()}, sink, result);
    return status == Status::Ok && result.coded_bits > 64U && result.total_bytes == 300U &&
           sink.bits == std::uint64_t{300U} * 8U && ccsds122::segment_bit_depth_ac(segment) == 4U;
}

/// A sink that keeps the bits, to decode what the encoder wrote.
struct BufferSink {
    std::array<std::uint8_t, 4096U> bytes{};
    std::uint64_t bits = 0U;
    void write_bits(std::uint32_t value, unsigned count) noexcept {
        for (unsigned i = 0U; i < count; ++i) {
            if (((value >> (count - 1U - i)) & 1U) != 0U) {
                bytes[static_cast<std::size_t>(bits / 8U)] = static_cast<std::uint8_t>(
                    bytes[static_cast<std::size_t>(bits / 8U)] | (0x80U >> (bits % 8U)));
            }
            ++bits;
        }
    }
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return bits; }
    [[nodiscard]] static bool full() noexcept { return false; }
};

static_assert(ccsds122::is_bit_sink<BufferSink>::value);
static_assert(ccsds122::internal::unmap_difference(0, 1U, 0, 3) == 1 &&
              ccsds122::internal::unmap_difference(3, 1U, 0, 3) == 2);

/// Codes a segment, decodes it with every part of the header present, and compares.
///
/// @return whether the coefficients came back with every bit known.
bool check_decoder() {
    constexpr std::uint32_t kBlocks = 17U;
    std::array<std::int32_t, std::size_t{kBlocks} * ccsds122::kBlockCoefficients> storage{};
    std::array<std::int32_t, storage.size()> decoded{};
    std::array<std::uint8_t, storage.size()> unknown{};
    const ccsds122::SegmentBuffer segment({storage.data(), storage.size()}, kBlocks);
    const ccsds122::SegmentBuffer back({decoded.data(), decoded.size()}, kBlocks);
    for (std::uint32_t m = 0U; m < kBlocks; ++m) {
        segment.coefficient(m, 0U) = (static_cast<std::int32_t>(m * 3U) - 20) * 8;
        segment.coefficient(m, 1U + m % 3U) = (static_cast<std::int32_t>(m) - 8) * 8;
        segment.coefficient(m, 16U + m) = 4;
    }
    std::array<ccsds122::BlockHistory, kBlocks> history{};
    ccsds122::SegmentParams params;
    params.write_part2 = true;
    params.write_part3 = true;
    params.write_part4 = true;
    params.part2.seg_byte_limit = 2048U;
    BufferSink sink;
    ccsds122::SegmentResult result;
    if (ccsds122::encode_segment(params, segment, {history.data(), history.size()}, sink, result) !=
        Status::Ok) {
        return false;
    }
    std::array<ccsds122::DecodeBlockState, kBlocks> work{};
    ccsds122::SegmentDecodeInfo info;
    const ccsds122::KnownParts known;
    const Status status = ccsds122::decode_segment(
        {sink.bytes.data(), static_cast<std::size_t>(result.total_bytes)}, UINT64_MAX, known, back,
        {unknown.data(), unknown.size()}, {work.data(), work.size()}, info);
    bool exact = status == Status::Ok && info.end == ccsds122::SegmentEnd::Complete &&
                 info.consumed_bytes == result.total_bytes && decoded == storage;
    for (const std::uint8_t bits : unknown) {
        exact = exact && bits == 0U;
    }
    ccsds122::BitReader reader({sink.bytes.data(), 2U}, 4U, 100U);
    return exact && reader.limit() == 16U && reader.read_bits(4U) == (sink.bytes[0] & 0xFU) &&
           !reader.overrun();
}

/// Runs a 17 x 17 image through the frame functions and back.
///
/// @return whether the image came back.
bool check_frame() {
    const ccsds122::ImageParams params = image_of_width(17U);
    std::array<std::int32_t, kSourceSize> source{};
    for (std::size_t i = 0U; i < source.size(); ++i) {
        source[i] = static_cast<std::int32_t>(i * 5U % 256U);
    }
    std::array<std::int32_t, kPaddedSize> coefficients{};
    std::array<std::int32_t, 24U> scratch{};
    std::array<std::int32_t, kSourceSize> image{};
    const ccsds122::SubbandWeights weights = ccsds122::standard_weights();
    return ccsds122::analyze_frame(params, weights, {source.data(), source.size()},
                                   {coefficients.data(), coefficients.size()},
                                   {scratch.data(), scratch.size()}) == Status::Ok &&
           ccsds122::synthesize_frame(params, weights, {coefficients.data(), coefficients.size()},
                                      {image.data(), image.size()},
                                      {scratch.data(), scratch.size()}) == Status::Ok &&
           image == source && !ccsds122::is_pixel_of_image(params, 256);
}

} // namespace

int main() {
    return check_image() && check_header() && check_segment() && check_decoder() && check_frame()
               ? 0
               : 1;
}
