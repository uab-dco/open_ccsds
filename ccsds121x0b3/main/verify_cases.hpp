// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// What the verification run over external vectors (main/verify_samples.cpp) reads from the names
// and the text files of the sets, and how it reads sample files. The meaning of every name is
// stated in this file, with the assumptions. Tool code: the STL is used freely.
#ifndef CCSDS121X0B3_MAIN_VERIFY_CASES_HPP
#define CCSDS121X0B3_MAIN_VERIFY_CASES_HPP

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace verify121 {

namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;

/// @param[in] text decimal digits.
/// @return the number; 0 when the text is not a number (callers check with is_digits first).
[[nodiscard]] inline std::uint64_t number_of(std::string_view text) {
    std::uint64_t value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} ? value : 0U;
}

/// @param[in] directory a folder.
/// @return the regular files under it, at any depth, sorted.
[[nodiscard]] inline std::vector<fs::path> files_under(const fs::path &directory) {
    std::vector<fs::path> found;
    std::error_code error;
    for (const auto &entry : fs::recursive_directory_iterator(directory, error)) {
        if (entry.is_regular_file(error)) {
            found.push_back(entry.path());
        }
    }
    std::ranges::sort(found);
    return found;
}

/// @param[in] path a text file.
/// @return the lines of the file, without the line ends; empty when it cannot be read.
[[nodiscard]] inline std::vector<std::string> lines_of(const fs::path &path) {
    std::vector<std::string> lines;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(line);
    }
    return lines;
}

/// How the sample file of a set holds its samples.
struct SampleFormat {
    std::size_t width = 1; ///< octets per sample: 1, 2 or 4
    bool big_endian = false;
    bool is_signed = false; ///< two's complement in the width, else unsigned
};

/// @param[in] bytes the sample file.
/// @param[in] format its format.
/// @param[out] samples receives the values.
/// @return whether the file holds a whole number of samples.
[[nodiscard]] inline bool read_values(const Bytes &bytes, const SampleFormat &format,
                                      std::vector<std::int64_t> &samples) {
    if (bytes.size() % format.width != 0U) {
        return false;
    }
    samples.assign(bytes.size() / format.width, 0);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        std::uint64_t value = 0;
        for (std::size_t j = 0; j < format.width; ++j) {
            const std::size_t at =
                i * format.width + (format.big_endian ? j : format.width - 1U - j);
            value = (value << 8U) | bytes[at];
        }
        const std::uint64_t sign_bit = std::uint64_t{1} << (8U * format.width - 1U);
        samples[i] = format.is_signed ? static_cast<std::int64_t>(value ^ sign_bit) -
                                            static_cast<std::int64_t>(sign_bit)
                                      : static_cast<std::int64_t>(value);
    }
    return true;
}

/// @param[in] text any text.
/// @return whether it is one or more decimal digits and nothing else.
[[nodiscard]] inline bool is_digits(std::string_view text) {
    return !text.empty() && std::ranges::all_of(text, [](char c) { return c >= '0' && c <= '9'; });
}

/// @param[in] text any text.
/// @return the text without the spaces and tabs at both ends.
[[nodiscard]] inline std::string_view trimmed(std::string_view text) {
    const std::size_t first = text.find_first_not_of(" \t");
    if (first == std::string_view::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(" \t") - first + 1U);
}

/// A "key = value" text file, as the hdr.txt files of Test4 and Test5 are.
///
/// @param[in] path the file.
/// @return the integer values by key; the lines that do not have that form are ignored.
[[nodiscard]] inline std::map<std::string, std::uint64_t> key_values_of(const fs::path &path) {
    std::map<std::string, std::uint64_t> values;
    for (const std::string &line : lines_of(path)) {
        const std::size_t equals = line.find('=');
        if (equals == std::string::npos) {
            continue;
        }
        const std::string_view key = trimmed(std::string_view(line).substr(0, equals));
        const std::string_view value = trimmed(std::string_view(line).substr(equals + 1U));
        if (!key.empty() && is_digits(value)) {
            values[std::string(key)] = number_of(value);
        }
    }
    return values;
}

/// What the name of a file of Test4 or Test5 says: "sample-" and a number, then the rest.
struct SampleName {
    std::string id;   ///< the digits
    std::string rest; ///< what follows them: ".121", "-hdr.txt", "-info.txt", "-u32be-16.raw", ...
};

/// @param[in] name a file name.
/// @return its parts, or nothing when it does not start with "sample-" and digits.
[[nodiscard]] inline std::optional<SampleName> parse_sample_name(const std::string &name) {
    constexpr std::string_view kPrefix = "sample-";
    if (!name.starts_with(kPrefix)) {
        return std::nullopt;
    }
    const std::size_t end = name.find_first_not_of("0123456789", kPrefix.size());
    if (end == kPrefix.size()) {
        return std::nullopt;
    }
    return SampleName{
        .id = name.substr(kPrefix.size(), end == std::string::npos ? end : end - kPrefix.size()),
        .rest = end == std::string::npos ? std::string() : name.substr(end)};
}

/// The parameters of a vector of the B-2 era set, from the names.
struct B2Name {
    std::string stem;                 ///< the name without the compressed file's suffixes
    unsigned resolution = 0;          ///< n
    unsigned storage_bits = 0;        ///< depth of the samples in the .dat file
    unsigned block_size = 16;         ///< J
    std::optional<unsigned> interval; ///< r, when the name says it
    bool restricted = false;
};

/// Takes ".<tag><digits>" off the end of a text.
///
/// @param[in,out] text the text.
/// @param[in] tag the letter.
/// @return the number, or nothing (and the text is not changed) when it does not end so.
[[nodiscard]] inline std::optional<std::uint64_t> take_tagged_number(std::string_view &text,
                                                                     char tag) {
    const std::size_t dot = text.rfind('.');
    if (dot == std::string_view::npos || dot + 2U > text.size() || text[dot + 1U] != tag ||
        !is_digits(text.substr(dot + 2U))) {
        return std::nullopt;
    }
    const std::uint64_t value = number_of(text.substr(dot + 2U));
    text = text.substr(0, dot);
    return value;
}

/// @param[in] stem the name without its suffixes.
/// @return the digits after the last 'n' when they end the stem ("test_p256n05"), else 0.
[[nodiscard]] inline unsigned trailing_n(std::string_view stem) {
    const std::size_t at = stem.rfind('n');
    if (at == std::string_view::npos || !is_digits(stem.substr(at + 1U))) {
        return 0;
    }
    return static_cast<unsigned>(number_of(stem.substr(at + 1U)));
}

/// @param[in] stem the name without its suffixes.
/// @return the digits before "bit" ("sar32bit", "Lowset1_8bit"), else 0.
[[nodiscard]] inline unsigned bits_in(std::string_view stem) {
    const std::size_t at = stem.find("bit");
    if (at == std::string_view::npos) {
        return 0;
    }
    std::size_t first = at;
    while (first > 0U && is_digits(stem.substr(first - 1U, 1U))) {
        --first;
    }
    return first == at ? 0U : static_cast<unsigned>(number_of(stem.substr(first, at - first)));
}

/// @param[in] rz_name the file name of a compressed vector of the B-2 era set.
/// @return what the name says, or nothing when the name has no n.
[[nodiscard]] inline std::optional<B2Name> parse_b2_name(const std::string &rz_name) {
    std::string_view rest = rz_name;
    if (!rest.ends_with(".rz")) {
        return std::nullopt;
    }
    rest.remove_suffix(3);
    B2Name name;
    if (rest.ends_with("-basic")) {
        rest.remove_suffix(6);
    } else if (rest.ends_with("-restricted")) {
        rest.remove_suffix(11);
        name.restricted = true;
    }
    if (const std::optional<std::uint64_t> interval = take_tagged_number(rest, 'r');
        interval.has_value()) {
        const std::optional<std::uint64_t> block = take_tagged_number(rest, 'j');
        if (!block.has_value()) {
            return std::nullopt;
        }
        name.interval = static_cast<unsigned>(*interval);
        name.block_size = static_cast<unsigned>(*block);
    }
    const std::optional<std::uint64_t> suffix_n = take_tagged_number(rest, 'n');
    name.stem = std::string(rest);
    const unsigned stem_bits = bits_in(rest);
    name.resolution = suffix_n.has_value() ? static_cast<unsigned>(*suffix_n) : trailing_n(rest);
    if (name.resolution == 0U) {
        name.resolution = stem_bits;
    }
    if (name.resolution == 0U) {
        return std::nullopt;
    }
    name.storage_bits = stem_bits != 0U ? stem_bits : name.resolution;
    return name;
}

/// @param[in] storage_bits the depth of the samples of a .dat file of the B-2 era set.
/// @return their layout: one octet up to 8 bits, two up to 16 and four above, little endian,
///         unsigned (README121BTest.docx, "General").
[[nodiscard]] inline SampleFormat b2_format(unsigned storage_bits) {
    SampleFormat format;
    format.width = storage_bits <= 8U ? 1U : (storage_bits <= 16U ? 2U : 4U);
    return format;
}

/// What the name of an image of Test5 says.
struct ImageName {
    SampleFormat format;
    std::uint64_t samples = 0; ///< bands times lines times columns
};

/// @param[in] name a name like "aviris_maine_sc10_raw-u16be-224x512x680.raw".
/// @return its layout and number of samples, or nothing when it is not of that form.
[[nodiscard]] inline std::optional<ImageName> parse_image_name(const std::string &name) {
    std::string_view rest = name;
    if (!rest.ends_with(".raw")) {
        return std::nullopt;
    }
    rest.remove_suffix(4);
    const std::size_t dims_at = rest.rfind('-');
    if (dims_at == std::string_view::npos || dims_at == 0U) {
        return std::nullopt;
    }
    const std::string_view dims = rest.substr(dims_at + 1U);
    const std::size_t type_at = rest.substr(0, dims_at).rfind('-');
    if (type_at == std::string_view::npos) {
        return std::nullopt;
    }
    const std::string_view type = rest.substr(type_at + 1U, dims_at - type_at - 1U);
    const std::size_t first_x = dims.find('x');
    const std::size_t last_x = dims.rfind('x');
    if (type.size() < 4U || (type[0] != 'u' && type[0] != 's') || first_x == last_x ||
        first_x == std::string_view::npos || (!type.ends_with("be") && !type.ends_with("le"))) {
        return std::nullopt;
    }
    const std::string_view bits_text = type.substr(1U, type.size() - 3U);
    const std::string_view bands = dims.substr(0, first_x);
    const std::string_view lines = dims.substr(first_x + 1U, last_x - first_x - 1U);
    const std::string_view columns = dims.substr(last_x + 1U);
    if (!is_digits(bits_text) || !is_digits(bands) || !is_digits(lines) || !is_digits(columns)) {
        return std::nullopt;
    }
    const std::uint64_t bits = number_of(bits_text);
    if (bits != 8U && bits != 16U && bits != 32U) {
        return std::nullopt;
    }
    ImageName image;
    image.format.width = static_cast<std::size_t>(bits / 8U);
    image.format.big_endian = type.ends_with("be");
    image.format.is_signed = type[0] == 's';
    image.samples = number_of(bands) * number_of(lines) * number_of(columns);
    return image;
}

} // namespace verify121

#endif // CCSDS121X0B3_MAIN_VERIFY_CASES_HPP
