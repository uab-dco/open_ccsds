// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Verification tool: compares the library with the external vectors of CCSDS 122.0-B-1 (folders
// OutputByte and Output2Byte, not in the repository). For each image it compresses with the
// parameters of its configuration file and compares byte by byte with the expected compressed file,
// then checks what else the folder holds: the DWT coefficient files, the decoded coefficient files
// of lossy streams, the DC and AC bit files, and that our decoder reproduces a lossless image from
// the expected stream. Counts per set, failures with the first differing octet and a
// classification.
//
//   ccsds122x0b2_verify_samples <folder of the sets> <OutputByte|Output2Byte> [--list]
//                               [--filter text]
//
// Exit status: 0 all compared vectors agree, 1 a vector failed, 2 command line, 77 nothing to do
// (the set is absent or every vector is skipped). Tool code: the STL is used freely.
//
// cppcheck stops following all branches of the included headers and says so in a note.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <common/analyzer.hpp>

// GCC 14 -fanalyzer reports a use of an uninitialized value inside the concatenation of
// std::string (libstdc++), with no location in this code: a false positive.
COMMON_ANALYZER_IGNORE_BEGIN("-Wanalyzer-use-of-uninitialized-value")

#include "frame_options.hpp"
#include "verify_cases.hpp"
#include "verify_report.hpp"

#include <ccsds122x0b2/ccsds122.hpp>
#include <ccsds122x0b2/dwt_float.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using verify122::Case;
using verify122::PartsLayout;
using Bytes = std::vector<std::uint8_t>;

/// The policy of a case for every segment (what the files say about parts, limits and fill).
struct CasePolicy {
    ccsds122::SegmentPolicy base;
    PartsLayout layout = PartsLayout::FirstOnly;

    /// @param[in] index the segment, 0 to count - 1.
    /// @param[in] count the number of segments.
    /// @return what is chosen for it.
    [[nodiscard]] ccsds122::SegmentPolicy operator()(std::uint64_t index,
                                                     std::uint64_t count) const noexcept {
        static_cast<void>(index);
        static_cast<void>(count);
        ccsds122::SegmentPolicy p = base;
        // FirstOnly and Every are the frame's repeat_header_parts, off (the default) and on.
        if (layout == PartsLayout::None) {
            p.write_part2 = false;
            p.write_part3 = false;
            p.write_part4 = false;
        }
        return p;
    }
};

/// @param[in] c a case.
/// @param[in] layout the parts layout to use.
/// @return the policy of the case with that layout.
[[nodiscard]] CasePolicy policy_of(const Case &c, PartsLayout layout) {
    CasePolicy p;
    p.base = c.policy;
    p.layout = layout;
    return p;
}

/// What a compression gave.
struct Compressed {
    Bytes bytes;
    std::vector<ccsds122::SegmentInfo> table;
};

/// @param[in] frame the parameters.
/// @param[in] policy the policy.
/// @param[in] pixels the image.
/// @return the segments, or what the library refused.
[[nodiscard]] std::expected<Compressed, std::string>
compress(const ccsds122::FrameParams &frame, const CasePolicy &policy,
         std::span<const std::int32_t> pixels) {
    const ccsds122::ImageGeometry g = ccsds122::image_geometry(frame.image);
    tool122::ToolMemory memory(ccsds122::workspace_sizes(frame.image, frame.segment_blocks));
    const std::uint64_t count = ccsds122::segment_count(g.block_count, frame.segment_blocks);
    Compressed result;
    result.table.resize(static_cast<std::size_t>(count));
    result.bytes.resize(std::size_t{4} * pixels.size() + std::size_t{64} * 1024U +
                        static_cast<std::size_t>(count) * 64U);
    const auto coded = ccsds122::compress_frame(frame, pixels, policy, memory.workspace(),
                                                result.bytes, result.table);
    if (!coded) {
        return std::unexpected(tool122::describe(coded.error()));
    }
    result.bytes.resize(coded->bytes);
    return result;
}

/// @param[in] bytes octets.
/// @param[in] from the first.
/// @param[in] count how many at most.
/// @return them in hexadecimal.
[[nodiscard]] std::string hex(std::span<const std::uint8_t> bytes, std::size_t from,
                              std::size_t count) {
    std::string text;
    for (std::size_t i = from; i < std::min(bytes.size(), from + count); ++i) {
        std::array<char, 4> digits{};
        static_cast<void>(std::snprintf(digits.data(), digits.size(), "%02x", bytes[i]));
        text.append(digits.data());
    }
    return text.empty() ? "(end)" : text;
}

/// The result of comparing two byte strings.
struct Difference {
    bool equal = true;
    std::size_t at = 0; ///< the first octet that differs, or the shorter length
    std::string text;   ///< the message
};

/// @param[in] ours what the library gave.
/// @param[in] expected what the vector says.
/// @return whether they are equal and, when not, where they first differ.
[[nodiscard]] Difference compare_bytes(const Bytes &ours, const Bytes &expected) {
    Difference d;
    const std::size_t shorter = std::min(ours.size(), expected.size());
    while (d.at < shorter && ours[d.at] == expected[d.at]) {
        ++d.at;
    }
    d.equal = d.at == shorter && ours.size() == expected.size();
    if (!d.equal) {
        d.text = tool122::join({"ours ", std::to_string(ours.size()), " octets, expected ",
                                std::to_string(expected.size()), "; first difference at octet ",
                                std::to_string(d.at), " (ours ", hex(ours, d.at, 6), ", expected ",
                                hex(expected, d.at, 6), ")"});
    }
    return d;
}

/// @param[in] table the segments of our stream.
/// @param[in] at an octet of the stream.
/// @return "segment j, octet o of it", or "after our last segment".
[[nodiscard]] std::string place_of(const std::vector<ccsds122::SegmentInfo> &table,
                                   std::size_t at) {
    for (std::size_t j = 0; j < table.size(); ++j) {
        if (at >= table[j].offset && at < table[j].offset + table[j].bytes) {
            return tool122::join({"segment ", std::to_string(j), " of ",
                                  std::to_string(table.size()), ", octet ",
                                  std::to_string(at - table[j].offset), " of it"});
        }
    }
    return "past our last segment";
}

/// @param[in] path a file.
/// @param[out] bytes its content.
/// @return whether it was read.
[[nodiscard]] bool load(const std::filesystem::path &path, Bytes &bytes) {
    return tool122::read_file(path.string(), bytes);
}

/// @param[in] bytes a file of 32-bit or 64-bit values, most significant octet first (the
/// convention of the vectors) unless `little` says otherwise.
/// @param[in] floats whether they are float32 (else int32).
/// @param[in] wide whether they are float64.
/// @param[in] little whether the least significant octet comes first (the files of 2021,
/// `.block.coef.new` and `.block.coef.shifted`).
/// @return the values.
[[nodiscard]] std::vector<double> read_values(const Bytes &bytes, bool floats, bool wide,
                                              bool little = false) {
    const std::size_t size = wide ? 8U : 4U;
    std::vector<double> values(bytes.size() / size);
    for (std::size_t i = 0; i < values.size(); ++i) {
        std::uint64_t word = 0;
        for (std::size_t b = 0; b < size; ++b) {
            const std::size_t place = little ? size - 1U - b : b;
            word = (word << 8U) | bytes[i * size + place];
        }
        if (wide) {
            values[i] = std::bit_cast<double>(word);
        } else if (floats) {
            values[i] = static_cast<double>(std::bit_cast<float>(static_cast<std::uint32_t>(word)));
        } else {
            values[i] =
                static_cast<double>(static_cast<std::int32_t>(static_cast<std::uint32_t>(word)));
        }
    }
    return values;
}

/// @param[in] values_by_frame a padded image in the layout of figure 3-2 (subbands).
/// @param[in] g its geometry.
/// @param[in] blocks whether to give the layout of the .block.coef files: the 8 x 8 localized
/// blocks of coefficients, each a copy of the arrangement of the subbands inside 8 x 8, in raster
/// order of blocks; else the layout is unchanged.
/// @return the values in the layout of the file.
[[nodiscard]] std::vector<double> file_layout(const std::vector<double> &values_by_frame,
                                              const ccsds122::ImageGeometry &g, bool blocks) {
    if (!blocks) {
        return values_by_frame;
    }
    const std::size_t width = g.padded_width;
    const std::size_t height = g.padded_height;
    std::vector<double> out(values_by_frame.size());
    for (std::size_t row = 0; row < height; ++row) {
        for (std::size_t column = 0; column < width; ++column) {
            std::size_t target = 0;
            for (unsigned level = 1; level <= 3; ++level) {
                const std::size_t h = height >> level;
                const std::size_t w = width >> level;
                if (row < h && column < w) {
                    if (level < 3) {
                        continue;
                    }
                    target = (row * 8U) * width + column * 8U;
                    break;
                }
                const bool below = row >= h;
                const bool right = column >= w;
                const std::size_t local_row = row - (below ? h : 0U);
                const std::size_t local_column = column - (right ? w : 0U);
                const std::size_t s = std::size_t{8} >> level;
                target = ((local_row / s) * 8U + local_row % s + (below ? s : 0U)) * width +
                         (local_column / s) * 8U + local_column % s + (right ? s : 0U);
                break;
            }
            out[target] = values_by_frame[row * width + column];
        }
    }
    return out;
}

/// @param[in] block_layout a padded image in the layout of the `.block.coef` files.
/// @param[in] g its geometry.
/// @return the layout of the files of 2021: the blocks in raster order, each one as its
/// 64 coefficients in a row, in the order in which the bits of the index take turns, the column
/// taking the even ones (0 0, 0 1, 1 0, 1 1, then the 2 x 2 square to the right, and so on).
[[nodiscard]] std::vector<double> zorder_blocks(const std::vector<double> &block_layout,
                                                const ccsds122::ImageGeometry &g) {
    const std::size_t width = g.padded_width;
    std::vector<double> out(block_layout.size());
    std::size_t next = 0;
    for (std::size_t block_row = 0; block_row < g.padded_height / 8U; ++block_row) {
        for (std::size_t block_column = 0; block_column < width / 8U; ++block_column) {
            for (std::size_t i = 0; i < 64U; ++i) {
                std::size_t row = 0;
                std::size_t column = 0;
                for (unsigned bit = 0; bit < 3U; ++bit) {
                    column |= ((i >> (2U * bit)) & 1U) << bit;
                    row |= ((i >> (2U * bit + 1U)) & 1U) << bit;
                }
                out[next++] =
                    block_layout[(block_row * 8U + row) * width + block_column * 8U + column];
            }
        }
    }
    return out;
}

/// The coefficients of an image after the DWT, as the library makes them.
struct Coefficients {
    std::vector<std::int32_t> ints; ///< what the coder takes (weighted, or rounded)
    std::vector<double> reals;      ///< the float DWT before rounding (empty for the integer one)
    ccsds122::ImageGeometry g;
};

/// @param[in] c a case.
/// @param[in] pixels the image.
/// @return the coefficients, or the reason why they cannot be made.
[[nodiscard]] std::expected<Coefficients, std::string>
coefficients_of(const Case &c, std::span<const std::int32_t> pixels) {
    const ccsds122::ImageParams &image = c.frame.image;
    Coefficients out;
    out.g = ccsds122::image_geometry(image);
    const auto count = static_cast<std::size_t>(ccsds122::padded_pixel_count(out.g));
    out.ints.assign(count, 0);
    std::vector<std::int32_t> scratch(ccsds122::dwt_scratch_size(out.g));
    if (image.integer_dwt) {
        const ccsds122::SubbandWeights weights =
            c.frame.custom_weights ? c.frame.weights : ccsds122::standard_weights();
        const ccsds122::Status status = ccsds122::analyze_frame(
            image, weights, ccsds122::ArrayView<const std::int32_t>(pixels.data(), pixels.size()),
            ccsds122::ArrayView<std::int32_t>(out.ints.data(), out.ints.size()),
            ccsds122::ArrayView<std::int32_t>(scratch.data(), scratch.size()));
        if (status != ccsds122::Status::Ok) {
            return std::unexpected("the integer DWT refused the image");
        }
        return out;
    }
    out.reals.assign(count, 0.0);
    std::vector<double> work(ccsds122::dwt_float_work_size(out.g));
    if (ccsds122::pad_image_float(image, pixels, out.reals) != ccsds122::Status::Ok ||
        ccsds122::dwt_float_forward(out.g, out.reals, work) != ccsds122::Status::Ok ||
        ccsds122::round_coefficients(out.reals, out.ints) != ccsds122::Status::Ok) {
        return std::unexpected("the float DWT refused the image");
    }
    return out;
}

/// What the files of one case say, kept to classify a failure.
struct Evidence {
    std::optional<bool> dwt_agrees;     ///< the integer DWT files, when there are any
    std::optional<bool> stream_decodes; ///< the expected stream gives back the image, if lossless
};

/// Compares the DWT files of a case with our coefficients.
///
/// @param[in] c the case.
/// @param[in] pixels the image.
/// @param[in,out] report the counts.
/// @param[in,out] evidence what the comparisons showed.
void check_dwt(const Case &c, std::span<const std::int32_t> pixels, verify122::Report &report,
               Evidence &evidence) {
    if (c.dwt.empty()) {
        return;
    }
    const auto ours = coefficients_of(c, pixels);
    if (!ours) {
        report.skip("dwt coefficients", ours.error());
        return;
    }
    for (const verify122::DwtFile &file : c.dwt) {
        Bytes bytes;
        if (!load(file.path, bytes)) {
            report.skip("dwt coefficients", "a file cannot be read");
            continue;
        }
        const bool is_float_file = (file.suffix.find("f0") != std::string::npos &&
                                    file.suffix.find("f0i4") == std::string::npos) ||
                                   file.suffix.find(".new") != std::string::npos ||
                                   (!c.frame.image.integer_dwt &&
                                    (file.suffix == ".block.coef" || file.suffix == ".sub.coef"));
        const std::size_t count = ours->ints.size();
        const bool wide = bytes.size() == count * 8U && is_float_file;
        if (bytes.size() != count * (wide ? 8U : 4U)) {
            report.skip("dwt coefficients",
                        tool122::join({file.suffix, ": size ", std::to_string(bytes.size()),
                                       " is not that of the padded image"}));
            continue;
        }
        const bool blocks = file.suffix.find(".block.") != std::string::npos;
        std::vector<double> mine(count);
        for (std::size_t i = 0; i < count; ++i) {
            mine[i] = (is_float_file && !ours->reals.empty()) ? ours->reals[i]
                                                              : static_cast<double>(ours->ints[i]);
        }
        mine = file_layout(mine, ours->g, blocks);
        const bool of_2021 =
            file.suffix == ".block.coef.new" || file.suffix == ".block.coef.shifted";
        if (of_2021) {
            mine = zorder_blocks(mine, ours->g);
        }
        const std::vector<double> theirs = read_values(bytes, is_float_file, wide, of_2021);
        std::size_t different = 0;
        std::size_t first = 0;
        double largest = 0.0;
        for (std::size_t i = 0; i < count; ++i) {
            const double error = std::abs(mine[i] - theirs[i]);
            const double allowed = is_float_file ? 1e-3 * std::max(1.0, std::abs(theirs[i])) : 0.0;
            if (error > allowed) {
                if (different == 0U) {
                    first = i;
                }
                ++different;
                largest = std::max(largest, error);
            }
        }
        const std::string what = tool122::join({"dwt coefficients ", file.suffix});
        const bool strict = !is_float_file && c.frame.image.integer_dwt;
        if (different == 0U) {
            report.check(what, "");
            if (strict) {
                evidence.dwt_agrees = true;
            }
            continue;
        }
        const std::string why = tool122::join(
            {std::to_string(different), " of ", std::to_string(count),
             " coefficients differ; first at file row ",
             std::to_string(first / ours->g.padded_width), " column ",
             std::to_string(first % ours->g.padded_width), " (ours ", std::to_string(mine[first]),
             ", expected ", std::to_string(theirs[first]), "), largest difference ",
             std::to_string(largest)});
        if (strict) {
            evidence.dwt_agrees = false;
            report.check(what, why);
        } else {
            report.info(what, why);
        }
    }
}

/// @param[in] c a case.
/// @return whether its stream is the lossless coding of an image with the integer DWT.
[[nodiscard]] bool is_lossless(const Case &c) {
    return c.frame.image.integer_dwt && !c.policy.use_fill && !c.policy.dc_stop &&
           c.policy.bit_plane_stop == 0U && c.policy.stage_stop == 3U &&
           c.policy.seg_byte_limit >= ccsds122::largest_byte_limit(c.frame.code_word_bytes);
}

/// Decodes the expected stream with our decoder and compares with the image.
///
/// @param[in] c the case.
/// @param[in] pixels the image.
/// @param[in] stream the expected compressed file.
/// @param[in,out] report the counts.
/// @param[in,out] evidence what the comparisons showed.
void check_decoding(const Case &c, std::span<const std::int32_t> pixels, const Bytes &stream,
                    verify122::Report &report, Evidence &evidence) {
    const ccsds122::ImageParams &image = c.frame.image;
    tool122::ToolMemory memory(ccsds122::workspace_sizes(image, c.frame.segment_blocks));
    std::vector<std::int32_t> decoded(pixels.size());
    const CasePolicy policy = policy_of(c, c.layout);
    const auto summary = ccsds122::decompress_frame(c.frame, policy(0, 2), stream,
                                                    ccsds122::Reconstruction::Informative,
                                                    memory.workspace(), decoded);
    if (!summary) {
        if (is_lossless(c)) {
            evidence.stream_decodes = false;
            report.check(
                "decoding the expected stream",
                tool122::join({"our decoder refuses it: ", tool122::describe(summary.error())}));
        } else {
            report.info(
                "decoding the expected stream",
                tool122::join({"our decoder refuses it: ", tool122::describe(summary.error())}));
        }
        return;
    }
    double squared = 0.0;
    std::int64_t largest = 0;
    std::size_t first = pixels.size();
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        const std::int64_t error = std::int64_t{decoded[i]} - pixels[i];
        squared += static_cast<double>(error * error);
        largest = std::max<std::int64_t>(largest, error < 0 ? -error : error);
        if (error != 0 && first == pixels.size()) {
            first = i;
        }
    }
    if (is_lossless(c)) {
        const bool same = first == pixels.size() && summary->complete && summary->exact;
        evidence.stream_decodes = same;
        report.check("decoding the expected stream",
                     same ? ""
                          : tool122::join({"the decoded image differs from the input (",
                                           summary->complete ? "complete" : "incomplete", ", ",
                                           summary->exact ? "exact" : "not exact",
                                           "); first differing pixel ", std::to_string(first),
                                           ", largest error ", std::to_string(largest)}));
        return;
    }
    std::array<char, 128> text{};
    static_cast<void>(std::snprintf(
        text.data(), text.size(), "mse %.3f, largest error %lld, %s, %s",
        squared / static_cast<double>(pixels.size()), static_cast<long long>(largest),
        summary->complete ? "complete" : "incomplete", summary->exact ? "exact" : "not exact"));
    report.info("decoding the expected stream", text.data());
}

/// A variant of the interpretation of a configuration, tried when the first one does not match.
struct Variant {
    PartsLayout layout;
    bool zero_opt;
    const char *label;
};

/// Compresses a case under a variant.
///
/// @param[in] c the case.
/// @param[in] variant the variant.
/// @param[in] pixels the image.
/// @return the segments or the refusal.
[[nodiscard]] std::expected<Compressed, std::string>
compress_variant(const Case &c, const Variant &variant, std::span<const std::int32_t> pixels) {
    ccsds122::FrameParams frame = c.frame;
    frame.repeat_header_parts = variant.layout == PartsLayout::Every;
    if (variant.zero_opt) {
        frame.opt_dc_select = false;
        frame.opt_ac_select = false;
    }
    return compress(frame, policy_of(c, variant.layout), pixels);
}

/// The compressed file: ours against the expected one, with the variants and the classification.
///
/// @param[in] c the case.
/// @param[in] pixels the image.
/// @param[in] expected the expected file.
/// @param[in,out] report the counts.
/// @param[in] evidence what the other comparisons showed.
void check_stream(const Case &c, std::span<const std::int32_t> pixels, const Bytes &expected,
                  verify122::Report &report, const Evidence &evidence) {
    const Variant primary{.layout = c.layout, .zero_opt = false, .label = "as configured"};
    const auto ours = compress_variant(c, primary, pixels);
    if (!ours) {
        report.check("compressed stream",
                     tool122::join({"our library refuses the parameters: ", ours.error()}));
        std::printf("   classification: the case is legal for the standard as read by the library "
                    "only if it accepts it; a refusal is a limit of ours or of B-2 against the "
                    "B-1 vector\n");
        return;
    }
    const Difference d = compare_bytes(ours->bytes, expected);
    if (d.equal) {
        report.check("compressed stream", "");
        return;
    }
    report.check("compressed stream", tool122::join({d.text, "; ", place_of(ours->table, d.at)}));
    std::vector<std::string> hints;
    // Part 1A (3 octets) and 1B (1, in the last segment), then Parts 2, 3 and 4 (5, 3, 8).
    const std::size_t header =
        (ours->table.size() == 1U ? 4U : 3U) + (c.layout == PartsLayout::None ? 0U : 16U);
    if (d.at < header) {
        hints.emplace_back("the difference is inside the header of segment 0 (Part 1A/1B, 2, 3 or "
                           "4): a value of the configuration file, or B-1 against B-2 layout");
    }
    if (evidence.dwt_agrees.has_value()) {
        hints.emplace_back(*evidence.dwt_agrees
                               ? "our DWT coefficients equal the vector's: the difference is in "
                                 "the coder, the header layout or the limits"
                               : "our DWT coefficients differ from the vector's: suspect the "
                                 "transform, the weights, the padding or the file layout");
    }
    if (evidence.stream_decodes.has_value()) {
        hints.emplace_back(*evidence.stream_decodes
                               ? "our decoder reproduces the image from the expected stream: it "
                                 "is a valid stream for the library, so what we write differs "
                                 "by a choice (layout of parts, limits, fill)"
                               : "our decoder does not reproduce the image from the expected "
                                 "stream: a format difference (B-1 against B-2), a corrupt "
                                 "vector or a decoder defect");
    }
    for (const Variant &variant :
         {Variant{.layout = PartsLayout::FirstOnly,
                  .zero_opt = false,
                  .label = "Parts 2 to 4 in the first segment only"},
          Variant{.layout = PartsLayout::Every,
                  .zero_opt = false,
                  .label = "every part in every segment"},
          Variant{.layout = PartsLayout::None, .zero_opt = false, .label = "Part 1 only"},
          Variant{.layout = PartsLayout::FirstOnly,
                  .zero_opt = true,
                  .label = "OptDCSelect = OptACSelect = 0"}}) {
        if (variant.layout == c.layout && !variant.zero_opt) {
            continue;
        }
        const auto other = compress_variant(c, variant, pixels);
        if (other && compare_bytes(other->bytes, expected).equal) {
            hints.push_back(
                tool122::join({"the vector equals our stream under the variant '", variant.label,
                               "': the configuration file disagrees "
                               "with the vector"}));
        }
    }
    for (const std::filesystem::path &alternative : c.alternatives) {
        Bytes other;
        if (load(alternative, other) && compare_bytes(ours->bytes, other).equal) {
            hints.push_back(tool122::join({"our stream equals ", alternative.filename().string(),
                                           " (the older version of the vector), not the rebuilt "
                                           "one: suspect the 2021 rebuild"}));
        }
    }
    if (d.at >= header && ours->bytes.size() == expected.size()) {
        hints.emplace_back("same size, different content after the header: coded data");
    }
    hints.emplace_back("provenance: the archives were rebuilt in 2021 after RAM corruption of an "
                       "earlier copy, and the issue is B-1: a corrupt vector or a B-1/B-2 "
                       "difference are as possible as a defect of ours");
    for (const std::string &hint : hints) {
        std::printf("   classification: %s\n", hint.c_str());
    }
}

/// The reconstruction of a coefficient in the weighted domain, which is where the decoded files of
/// the vectors hold it (their DC values are multiples of the weight): the value plus half of the
/// unknown part (the formula is read from the numbers of README_BPEdecoded, not from a
/// document).
///
/// @param[in] value the decoded weighted value.
/// @param[in] unknown the unknown least significant bits as the decoder counts them (those below
/// the shift are known zeros).
/// @param[in] shift BitShift of the subband.
/// @param[in] dc whether it is the DC coefficient.
/// @param[in] refined whether to add the midpoint (else the value is kept).
/// @return the reconstructed weighted value.
[[nodiscard]] std::int64_t weighted_reconstruction(std::int32_t value, unsigned unknown,
                                                   unsigned shift, bool dc, bool refined) {
    if (!refined || unknown <= shift || (!dc && value == 0)) {
        return value;
    }
    const auto half = static_cast<std::int64_t>(std::uint64_t{1} << (unknown - 1U));
    if (dc) {
        return std::int64_t{value} + half;
    }
    return value < 0 ? std::int64_t{value} - (half - 1) : std::int64_t{value} + (half - 1);
}

/// Decodes every segment of a fixed rate stream from its first octets and puts the coefficients
/// in the layout of the decoded files.
///
/// @param[in] c the case (integer DWT, fixed segment size).
/// @param[in] stream the expected compressed file.
/// @param[in] cut the octets given to the decoder from the start of each segment.
/// @param[in] refined whether the unknown part is reconstructed (else the value is kept).
/// @return the coefficients of the padded image, or what the decoder refused.
[[nodiscard]] std::expected<std::vector<double>, std::string>
decode_cut(const Case &c, const Bytes &stream, std::size_t cut, bool refined) {
    const ccsds122::ImageParams &image = c.frame.image;
    const ccsds122::ImageGeometry g = ccsds122::image_geometry(image);
    const ccsds122::SubbandWeights weights =
        c.frame.custom_weights ? c.frame.weights : ccsds122::standard_weights();
    const auto shifts = ccsds122::block_bit_shifts(weights);
    const std::uint64_t count = ccsds122::segment_count(g.block_count, c.frame.segment_blocks);
    const ccsds122::KnownParts known =
        ccsds122::known_parts_of(c.frame, policy_of(c, c.layout)(0, count));
    tool122::ToolMemory memory(ccsds122::workspace_sizes(image, c.frame.segment_blocks));
    std::vector<double> frame(std::size_t{g.padded_width} * g.padded_height, 0.0);
    for (std::uint64_t s = 0; s < count; ++s) {
        const std::size_t start = static_cast<std::size_t>(s) * c.policy.seg_byte_limit;
        if (start >= stream.size()) {
            break;
        }
        const std::size_t length = std::min(cut, stream.size() - start);
        const auto segment = ccsds122::decode_band_segment(
            std::span<const std::uint8_t>(stream).subspan(start, length), known,
            memory.workspace());
        if (!segment) {
            return std::unexpected(tool122::join({"our decoder refuses segment ", std::to_string(s),
                                                  ": ", tool122::describe(segment.error())}));
        }
        const std::uint64_t first_block = s * c.frame.segment_blocks;
        for (std::uint32_t m = 0; m < segment->info.setup.part3.segment_blocks; ++m) {
            const auto row = static_cast<std::uint32_t>((first_block + m) / g.blocks_per_row);
            const auto column = static_cast<std::uint32_t>((first_block + m) % g.blocks_per_row);
            for (unsigned i = 0; i < ccsds122::kBlockCoefficients; ++i) {
                const std::size_t at = ccsds122::block_coefficient_index(g, i, row, column);
                frame[at] = static_cast<double>(weighted_reconstruction(
                    segment->coefficients[std::size_t{m} * 64U + i],
                    segment->unknown[std::size_t{m} * 64U + i], shifts[i], i == 0U, refined));
            }
        }
    }
    return file_layout(frame, g, true);
}

/// Decodes a lossy stream cut at a rate and compares the coefficients with a decoded file.
///
/// @param[in] c the case.
/// @param[in] stream the expected compressed file.
/// @param[in,out] report the counts.
void check_decoded_files(const Case &c, const Bytes &stream, verify122::Report &report) {
    if (c.decoded.empty()) {
        return;
    }
    if (!c.frame.image.integer_dwt || !c.policy.use_fill ||
        c.policy.seg_byte_limit >= ccsds122::kMaxSegByteLimit || c.frame.adjust_last_byte_limit) {
        report.skip("decoded coefficients", "the stream is not of fixed segment size, integer DWT");
        return;
    }
    const ccsds122::ImageGeometry g = ccsds122::image_geometry(c.frame.image);
    for (const verify122::DecodedFile &file : c.decoded) {
        Bytes bytes;
        if (!load(file.path, bytes) ||
            bytes.size() != std::size_t{4} * g.padded_width * g.padded_height) {
            report.skip("decoded coefficients", "a file cannot be read or has another size");
            continue;
        }
        const std::vector<double> theirs = read_values(bytes, false, false);
        // The decoder is given the first 8 * S * (bits per pixel) octets of every segment: at the
        // rate of the file, a segment of S blocks of 64 pixels takes that many.
        const auto cut = static_cast<std::size_t>(
            std::llround(8.0 * c.frame.segment_blocks * file.bits_per_pixel));
        const std::string what = tool122::join(
            {"decoded coefficients at ", std::to_string(file.bits_per_pixel).substr(0, 4), " bpp"});
        std::string worst;
        bool matched = false;
        for (const bool refined : {true, false}) {
            const auto mine = decode_cut(c, stream, cut, refined);
            if (!mine) {
                worst = mine.error();
                break;
            }
            std::size_t different = 0;
            std::size_t first = 0;
            for (std::size_t i = 0; i < mine->size(); ++i) {
                if ((*mine)[i] != theirs[i]) {
                    first = different == 0U ? i : first;
                    ++different;
                }
            }
            matched = different == 0U;
            if (matched) {
                break;
            }
            if (refined) {
                const std::string differ =
                    " coefficients differ from our reconstruction at the midpoint of the unknown "
                    "part; first at file index ";
                worst = tool122::join({std::to_string(different), " of ",
                                       std::to_string(mine->size()), differ, std::to_string(first),
                                       " (ours ", std::to_string((*mine)[first]), ", expected ",
                                       std::to_string(theirs[first]), ")"});
            }
        }
        if (matched) {
            report.check(what, "");
        } else {
            report.info(what, worst);
        }
    }
}

/// @param[in] byte an octet.
/// @param[in] index 0 for the most significant bit, to 7.
/// @return the bit.
[[nodiscard]] bool bit_of(std::uint8_t byte, unsigned index) {
    return ((static_cast<unsigned>(byte) >> (7U - index)) & 1U) != 0U;
}

/// @param[in] bytes a file of coded bits.
/// @return its bits as characters, up to its last 1 bit (what follows is padding).
[[nodiscard]] std::string significant_bits(const Bytes &bytes) {
    std::string bits;
    for (const std::uint8_t byte : bytes) {
        for (unsigned b = 0; b < 8U; ++b) {
            bits.push_back(bit_of(byte, b) ? '1' : '0');
        }
    }
    bits.resize(bits.find_last_of('1') == std::string::npos ? 0U : bits.find_last_of('1') + 1U);
    return bits;
}

/// Compares the DC and AC bit files with the body of our first segment.
///
/// @param[in] c the case, whose parameters are those of Part 1 only (test_hdr1_*).
/// @param[in] pixels the image.
/// @param[in,out] report the counts.
void check_bits(const Case &c, std::span<const std::int32_t> pixels, verify122::Report &report) {
    if (c.bits.empty()) {
        return;
    }
    const auto ours = compress_variant(
        c, Variant{.layout = PartsLayout::None, .zero_opt = false, .label = ""}, pixels);
    if (!ours) {
        report.check("dc and ac bits", tool122::join({"our library refuses: ", ours.error()}));
        return;
    }
    const std::size_t header = ours->table.size() == 1U ? 4U : 3U;
    std::string body;
    for (std::size_t i = header; i < ours->table.front().bytes; ++i) {
        for (unsigned b = 0; b < 8U; ++b) {
            body.push_back(bit_of(ours->bytes[i], b) ? '1' : '0');
        }
    }
    std::size_t dc_octets = 0;
    for (const verify122::BitsFile &file : c.bits) {
        Bytes bytes;
        if (file.kind == "dc" && load(file.path, bytes)) {
            dc_octets = bytes.size();
        }
    }
    for (const verify122::BitsFile &file : c.bits) {
        Bytes bytes;
        if (!load(file.path, bytes)) {
            report.skip("dc and ac bits", "a file cannot be read");
            continue;
        }
        const std::string wanted = significant_bits(bytes);
        const std::string what = tool122::join({"bits of the ", file.kind, " stage"});
        if (file.kind == "ac" && dc_octets == 0U) {
            report.skip(what, "needs the dcBitsOnly file to know where the AC bits start");
            continue;
        }
        const std::size_t first = file.kind == "ac" ? dc_octets * 8U - 7U : 0U;
        const std::size_t last = file.kind == "ac" ? dc_octets * 8U : 0U;
        bool found = false;
        std::size_t agree = 0;
        for (std::size_t at = first; at <= last && !found; ++at) {
            std::size_t n = 0;
            while (n < wanted.size() && at + n < body.size() && body[at + n] == wanted[n]) {
                ++n;
            }
            agree = std::max(agree, n);
            found = n == wanted.size();
        }
        report.check(what, found ? ""
                                 : tool122::join({"our body agrees with the file for ",
                                                  std::to_string(agree), " of ",
                                                  std::to_string(wanted.size()), " bits"}));
    }
}

/// Runs one case.
///
/// @param[in] c the case.
/// @param[in,out] report the counts.
void run_case(const Case &c, verify122::Report &report) {
    report.begin(c.name);
    if (!c.skip_reason.empty()) {
        report.skip("vector", c.skip_reason);
        report.end();
        return;
    }
    for (const std::string &note : c.notes) {
        report.note(note);
    }
    Bytes input;
    const ccsds122::ImageParams &image = c.frame.image;
    const std::size_t count = std::size_t{image.width} * image.height;
    if (!load(c.input, input) || count == 0U || input.size() % count != 0U) {
        report.skip("vector", "the input cannot be read or its size is not a whole number of "
                              "samples per pixel");
        report.end();
        return;
    }
    ccsds122::RawFormat raw;
    raw.sample_bytes = static_cast<unsigned>(input.size() / count);
    raw.big_endian = true; // the vectors were made big endian (README.doc)
    std::vector<std::int32_t> pixels(count);
    const auto read = ccsds122::read_raw_samples(input, image, raw, pixels);
    if (!read) {
        report.skip("vector", tool122::join({"the input is not an image of these parameters: ",
                                             tool122::describe(read.error())}));
        report.end();
        return;
    }
    Evidence evidence;
    check_dwt(c, pixels, report, evidence);
    Bytes expected;
    if (!c.expected.empty()) {
        if (!load(c.expected, expected)) {
            report.skip("compressed stream", "the expected file cannot be read");
        } else {
            check_decoding(c, pixels, expected, report, evidence);
            check_stream(c, pixels, expected, report, evidence);
            check_decoded_files(c, expected, report);
        }
    }
    check_bits(c, pixels, report);
    report.end();
}

/// @param[in] c a case.
/// @return a line that says what the library is asked to do.
[[nodiscard]] std::string describe_case(const Case &c) {
    const ccsds122::ImageParams &image = c.frame.image;
    static constexpr std::array<const char *, 3> layouts = {"part1-only", "first-segment-parts",
                                                            "every-segment-parts"};
    return tool122::join({"CASE ",
                          c.name,
                          " ",
                          std::to_string(image.width),
                          "x",
                          std::to_string(image.height),
                          "x",
                          std::to_string(image.bit_depth),
                          image.integer_dwt ? " int" : " float",
                          " S=",
                          std::to_string(c.frame.segment_blocks),
                          " word=",
                          std::to_string(c.frame.code_word_bytes),
                          " limit=",
                          std::to_string(c.policy.seg_byte_limit),
                          c.policy.use_fill ? " fill" : " nofill",
                          c.policy.dc_stop ? " dcstop" : "",
                          " bps=",
                          std::to_string(c.policy.bit_plane_stop),
                          " stage=",
                          std::to_string(c.policy.stage_stop),
                          " ",
                          layouts[static_cast<std::size_t>(c.layout)],
                          c.frame.adjust_last_byte_limit ? " adjust-last" : "",
                          c.skip_reason.empty() ? "" : " SKIP: ",
                          c.skip_reason});
}

} // namespace

int main(int argc, char **argv) {
    bool list = false;
    std::string filter;
    std::vector<std::string> positional;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--list") {
            list = true;
        } else if (argument == "--filter" && i + 1 < argc) {
            filter = argv[++i];
        } else if (argument.starts_with("--")) {
            static_cast<void>(std::fprintf(stderr, "error: unknown option %s\n", argument.c_str()));
            return 2;
        } else {
            positional.push_back(argument);
        }
    }
    if (positional.size() != 2U ||
        (positional[1] != "OutputByte" && positional[1] != "Output2Byte")) {
        static_cast<void>(std::fprintf(stderr,
                                       "usage: ccsds122x0b2_verify_samples <folder> "
                                       "<OutputByte|Output2Byte> [--list] [--filter text]\n"));
        return 2;
    }
    const std::filesystem::path root = positional[0];
    const std::filesystem::path folder = root / positional[1];
    std::error_code error;
    if (!std::filesystem::is_directory(folder, error)) {
        std::printf("skipped: %s is not a folder (the vectors are not there)\n",
                    folder.string().c_str());
        return 77;
    }
    verify122::Report report;
    for (const Case &c : verify122::cases_of_set(folder, root / "imageLib")) {
        if (!filter.empty() && c.name.find(filter) == std::string::npos) {
            continue;
        }
        if (list) {
            std::printf("%s\n", describe_case(c).c_str());
        }
        run_case(c, report);
    }
    report.print(positional[1]);
    return report.exit_status();
}

COMMON_ANALYZER_IGNORE_END
