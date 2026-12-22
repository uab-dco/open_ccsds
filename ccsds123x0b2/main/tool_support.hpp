// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// What the compressor and decompressor tools share: the command line, numbers and lists of
// numbers, files, working memory and the layout of the weight tables. Tool code: the STL is used
// freely; errors end up as one message on stderr.
#ifndef CCSDS123X0B2_MAIN_TOOL_SUPPORT_HPP
#define CCSDS123X0B2_MAIN_TOOL_SUPPORT_HPP

#include <ccsds123x0b2/ccsds123.hpp>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace tool123 {

/// Prints one line, "error: <message>", on stderr.
///
/// @param[in] message what went wrong.
/// @return false, for `return fail(...)`.
inline bool fail(const std::string &message) {
    static_cast<void>(std::fprintf(stderr, "error: %s\n", message.c_str()));
    return false;
}

/// @param[in] error an error of the library.
/// @return a description of it.
[[nodiscard]] inline std::string describe(ccsds123::Error error) {
    using ccsds123::Error;
    switch (error) {
    case Error::InvalidImageParameter:
        return "invalid image parameter";
    case Error::InvalidPredictorParameter:
        return "invalid predictor parameter, or a combination that the standard does not allow";
    case Error::InvalidEncodingParameter:
        return "invalid encoder parameter, or a combination that the standard does not allow";
    case Error::InvalidHeaderParameter:
        return "invalid header option or supplementary information table, or parameter values "
               "that disagree with the header options";
    case Error::MissingSideInformation:
        return "the header omits a table that is needed: give its values (see --help)";
    case Error::InsufficientMemory:
        return "not enough memory";
    case Error::InvalidRawImage:
        return "the raw image file does not have the size of the image, or --sample-bytes "
               "cannot hold D bits";
    case Error::InvalidSample:
        return "a sample of the raw image is outside the dynamic range";
    case Error::InvalidErrorLimit:
        return "periodic error limits: wrong number of values, or a value that does not fit its "
               "bit depth";
    case Error::OutputOverflow:
        return "the output buffer is too small";
    case Error::InvalidCodedData:
        return "invalid compressed data";
    case Error::TruncatedData:
        return "the compressed data ends too early";
    }
    return "unknown error";
}

/// One option of a tool.
struct OptionSpec {
    std::string_view name; ///< without the two dashes
    bool has_value;
    bool repeatable = false;
};

/// A parsed command line: the options with their values, and the other arguments.
class CommandLine {
  public:
    /// Parses "--name", "--name value" and "--name=value" as the specs say; "--help" is always
    /// known.
    ///
    /// @param[in] arguments the arguments after the program name.
    /// @param[in] specs the options of the tool.
    /// @return whether the command line is well formed; a message was printed when not.
    [[nodiscard]] bool parse(std::span<const std::string_view> arguments,
                             std::span<const OptionSpec> specs) {
        for (std::size_t i = 0; i < arguments.size(); ++i) {
            const std::string_view argument = arguments[i];
            if (!argument.starts_with("--")) {
                positional_.emplace_back(argument);
                continue;
            }
            std::string_view name = argument.substr(2);
            std::optional<std::string_view> value;
            if (const std::size_t equals = name.find('='); equals != std::string_view::npos) {
                value = name.substr(equals + 1);
                name = name.substr(0, equals);
            }
            if (name == "help" && !value.has_value()) {
                help_ = true;
                continue;
            }
            const auto spec = std::ranges::find(specs, name, &OptionSpec::name);
            if (spec == specs.end()) {
                return fail("unknown option --" + std::string(name));
            }
            if (spec->has_value && !value.has_value()) {
                if (i + 1 == arguments.size()) {
                    return fail("option --" + std::string(name) + " needs a value");
                }
                value = arguments[++i];
            } else if (!spec->has_value && value.has_value()) {
                return fail("option --" + std::string(name) + " takes no value");
            }
            std::vector<std::string> &values = options_[std::string(name)];
            if (!values.empty() && !spec->repeatable) {
                return fail("option --" + std::string(name) + " is given twice");
            }
            values.emplace_back(value.value_or(""));
        }
        return true;
    }

    [[nodiscard]] bool help() const { return help_; }

    [[nodiscard]] const std::vector<std::string> &positional() const { return positional_; }

    [[nodiscard]] bool has(const std::string &name) const { return options_.contains(name); }

    /// @return the value of an option, or nothing when it was not given.
    [[nodiscard]] std::optional<std::string> value(const std::string &name) const {
        const auto found = options_.find(name);
        if (found == options_.end()) {
            return std::nullopt;
        }
        return found->second.front();
    }

    /// @return the values of a repeatable option, in the order given.
    [[nodiscard]] std::vector<std::string> values(const std::string &name) const {
        const auto found = options_.find(name);
        return found == options_.end() ? std::vector<std::string>{} : found->second;
    }

  private:
    std::map<std::string, std::vector<std::string>> options_;
    std::vector<std::string> positional_;
    bool help_ = false;
};

/// Reads a whole integer, decimal or, with the prefix 0x, hexadecimal.
///
/// @param[in] text the characters of the number and nothing else.
/// @param[in] low the smallest value accepted.
/// @param[in] high the largest value accepted.
/// @return the number, or nothing when the text is not such a number.
[[nodiscard]] inline std::optional<std::int64_t>
parse_integer(std::string_view text, std::int64_t low, std::int64_t high) {
    int base = 10;
    if (text.starts_with("0x") || text.starts_with("0X")) {
        text.remove_prefix(2);
        base = 16;
    }
    std::int64_t value = 0;
    const char *const end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value, base);
    if (text.empty() || result.ec != std::errc{} || result.ptr != end || value < low ||
        value > high) {
        return std::nullopt;
    }
    return value;
}

/// Reads the integer value of an option into a variable; the variable keeps its value when the
/// option is not given. The accepted values are those of the type of the variable.
///
/// @param[in] line the command line.
/// @param[in] name the option.
/// @param[in,out] target the variable.
/// @return whether the option is absent or holds a number that fits.
template <typename T>
[[nodiscard]] bool read_number(const CommandLine &line, const std::string &name, T &target) {
    const std::optional<std::string> text = line.value(name);
    if (!text.has_value()) {
        return true;
    }
    const auto largest = static_cast<std::int64_t>(std::min<std::uint64_t>(
        std::numeric_limits<T>::max(), std::numeric_limits<std::int64_t>::max()));
    const std::optional<std::int64_t> value =
        parse_integer(*text, std::numeric_limits<T>::min(), largest);
    if (!value.has_value()) {
        return fail("option --" + name + ": '" + *text + "' is not a number in range");
    }
    target = static_cast<T>(*value);
    return true;
}

/// Reads the value of an option that is one of a few words.
///
/// @param[in] line the command line.
/// @param[in] name the option.
/// @param[in] words the accepted words, each with its value.
/// @param[in,out] target keeps its value when the option is not given.
/// @return whether the option is absent or holds one of the words.
template <typename T>
[[nodiscard]] bool read_word(const CommandLine &line, const std::string &name,
                             std::initializer_list<std::pair<std::string_view, T>> words,
                             T &target) {
    const std::optional<std::string> text = line.value(name);
    if (!text.has_value()) {
        return true;
    }
    std::string accepted;
    for (const auto &[word, value] : words) {
        if (*text == word) {
            target = value;
            return true;
        }
        accepted += accepted.empty() ? "" : ", ";
        accepted += word;
    }
    return fail("option --" + name + ": '" + *text + "' is not one of " + accepted);
}

/// @param[in] path a file.
/// @param[out] bytes its contents.
/// @return whether it was read.
[[nodiscard]] inline bool read_file(const std::string &path, std::vector<std::uint8_t> &bytes) {
    std::error_code ignored;
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    // A directory opens as a stream, with a size that means nothing.
    const std::streamoff size = in && !std::filesystem::is_directory(path, ignored)
                                    ? static_cast<std::streamoff>(in.tellg())
                                    : -1;
    if (size < 0) {
        return fail("cannot read " + path);
    }
    bytes.resize(static_cast<std::size_t>(size));
    in.seekg(0);
    in.read(reinterpret_cast<char *>(bytes.data()), size);
    return in ? true : fail("cannot read " + path);
}

/// @param[in] path a file to create or replace.
/// @param[in] bytes its contents.
/// @return whether it was written.
[[nodiscard]] inline bool write_file(const std::string &path, std::span<const std::uint8_t> bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char *>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    out.close();
    return out ? true : fail("cannot write " + path);
}

/// @param[in] text any text.
/// @return its words, separated by white space or commas.
[[nodiscard]] inline std::vector<std::string> split_words(std::string_view text) {
    constexpr std::string_view kSeparators = " \t\r\n,";
    std::vector<std::string> words;
    std::size_t begin = text.find_first_not_of(kSeparators);
    while (begin != std::string_view::npos) {
        const std::size_t end = std::min(text.find_first_of(kSeparators, begin), text.size());
        words.emplace_back(text.substr(begin, end - begin));
        begin = text.find_first_not_of(kSeparators, end);
    }
    return words;
}

/// @param[in] path a text file.
/// @param[out] words its words.
/// @return whether it was read.
[[nodiscard]] inline bool read_words(const std::string &path, std::vector<std::string> &words) {
    std::vector<std::uint8_t> bytes;
    if (!read_file(path, bytes)) {
        return false;
    }
    words = split_words(std::string(bytes.begin(), bytes.end()));
    return true;
}

/// Reads a list of integers: the value of an option, either the numbers themselves separated by
/// commas, or @FILE with the numbers in a text file, separated by white space or commas.
///
/// @param[in] line the command line.
/// @param[in] name the option, which must have been given.
/// @param[in] low the smallest value accepted.
/// @param[in] high the largest value accepted.
/// @param[out] numbers the list.
/// @return whether the list was read.
[[nodiscard]] inline bool read_list(const CommandLine &line, const std::string &name,
                                    std::int64_t low, std::int64_t high,
                                    std::vector<std::int64_t> &numbers) {
    const std::string text = line.value(name).value_or("");
    std::vector<std::string> words;
    if (text.starts_with("@")) {
        if (!read_words(text.substr(1), words)) {
            return false;
        }
    } else {
        words = split_words(text);
    }
    numbers.clear();
    numbers.reserve(words.size());
    for (const std::string &word : words) {
        const std::optional<std::int64_t> value = parse_integer(word, low, high);
        if (!value.has_value()) {
            return fail("option --" + name + ": '" + word + "' is not a number in range");
        }
        numbers.push_back(*value);
    }
    return true;
}

/// Reads a list that has a given number of entries.
///
/// @param[in] line the command line.
/// @param[in] name the option, which must have been given.
/// @param[in] low the smallest value accepted.
/// @param[in] high the largest value accepted.
/// @param[in] count the number of entries.
/// @param[out] numbers the list.
/// @return whether a list of that length was read.
[[nodiscard]] inline bool read_list_of(const CommandLine &line, const std::string &name,
                                       std::int64_t low, std::int64_t high, std::uint64_t count,
                                       std::vector<std::int64_t> &numbers) {
    if (!read_list(line, name, low, high, numbers)) {
        return false;
    }
    if (numbers.size() != count) {
        return fail("option --" + name + " needs " + std::to_string(count) + " values and has " +
                    std::to_string(numbers.size()));
    }
    return true;
}

/// An array whose allocation can fail without ending the program.
template <typename T> class Buffer {
  public:
    /// @param[in] count the number of elements, which are value initialized.
    /// @return whether the memory was obtained.
    [[nodiscard]] bool allocate(std::uint64_t count) {
        if (count > std::numeric_limits<std::size_t>::max() / sizeof(T) / 2U) {
            return fail("not enough memory");
        }
        data_.reset(new (std::nothrow) T[static_cast<std::size_t>(count)]());
        size_ = static_cast<std::size_t>(count);
        return data_ != nullptr ? true : fail("not enough memory");
    }

    [[nodiscard]] std::span<T> span() { return {data_.get(), size_}; }

  private:
    std::unique_ptr<T[]> data_;
    std::size_t size_ = 0;
};

/// The working memory of the library.
class WorkspaceBuffers {
  public:
    /// @param[in] sizes what the library asks for.
    /// @return whether the memory was obtained.
    [[nodiscard]] bool allocate(const ccsds123::WorkspaceSizes &sizes) {
        return representatives_.allocate(sizes.representatives) &&
               central_differences_.allocate(sizes.central_differences) &&
               weights_.allocate(sizes.weights) && error_limits_.allocate(sizes.error_limits) &&
               sample_adaptive_.allocate(sizes.sample_adaptive_states) &&
               hybrid_encoder_.allocate(sizes.hybrid_encoder_states) &&
               hybrid_accumulators_.allocate(sizes.hybrid_accumulators) &&
               hybrid_values_.allocate(sizes.hybrid_values);
    }

    [[nodiscard]] ccsds123::Workspace workspace() {
        return ccsds123::Workspace{.representatives = representatives_.span(),
                                   .central_differences = central_differences_.span(),
                                   .weights = weights_.span(),
                                   .error_limits = error_limits_.span(),
                                   .sample_adaptive_states = sample_adaptive_.span(),
                                   .hybrid_encoder_states = hybrid_encoder_.span(),
                                   .hybrid_accumulators = hybrid_accumulators_.span(),
                                   .hybrid_values = hybrid_values_.span()};
    }

  private:
    Buffer<ccsds123::Sample> representatives_;
    Buffer<ccsds123::Sample> central_differences_;
    Buffer<ccsds123::WeightVector> weights_;
    Buffer<ccsds123::ErrorLimitPair> error_limits_;
    Buffer<ccsds123::SampleAdaptiveBandState> sample_adaptive_;
    Buffer<ccsds123::HybridEncoderState> hybrid_encoder_;
    Buffer<std::uint64_t> hybrid_accumulators_;
    Buffer<std::uint32_t> hybrid_values_;
};

/// @param[in] line the command line.
/// @param[in,out] format receives --layout and --endian; --sample-bytes is read apart, because
///                its default depends on D.
/// @return whether the options are well formed.
[[nodiscard]] inline bool read_layout_and_endian(const CommandLine &line,
                                                 ccsds123::RawFormat &format) {
    using ccsds123::SampleLayout;
    return read_word<SampleLayout>(
               line, "layout",
               {{"bsq", SampleLayout::Bsq}, {"bip", SampleLayout::Bip}, {"bil", SampleLayout::Bil}},
               format.layout) &&
           read_word<common::ByteOrder>(
               line, "endian",
               {{"big", common::ByteOrder::Big}, {"little", common::ByteOrder::Little}},
               format.byte_order);
}

/// @param[in] line the command line.
/// @param[in] dynamic_range D.
/// @param[in,out] format receives --sample-bytes, or the smallest container of D bits.
/// @return whether the option is well formed.
[[nodiscard]] inline bool read_sample_bytes(const CommandLine &line, unsigned dynamic_range,
                                            ccsds123::RawFormat &format) {
    format.bytes_per_sample = ccsds123::smallest_sample_bytes(dynamic_range);
    return read_number(line, "sample-bytes", format.bytes_per_sample);
}

/// Reads --weight-init-table values: for z = 0 to NZ - 1 the components of Lambda_z in the order
/// of the weight vector (4.6.2): in full prediction mode N, W and NW, then the components of
/// bands z - 1 to z - P*z. This is the order of the table in the header (5.3.3.3.2.2).
///
/// @param[in] line the command line.
/// @param[in] name the option, which must have been given.
/// @param[in] predictor P and the prediction mode.
/// @param[in,out] bands NZ entries; the weight initialization vectors are set.
/// @return whether the list was read.
[[nodiscard]] inline bool read_weight_init(const CommandLine &line, const std::string &name,
                                           const ccsds123::PredictorParams &predictor,
                                           std::span<ccsds123::BandParams> bands) {
    const bool full = predictor.mode == ccsds123::PredictionMode::Full;
    std::uint64_t count = 0;
    for (std::size_t z = 0; z < bands.size(); ++z) {
        count += ccsds123::local_difference_count(
            predictor.mode,
            ccsds123::previous_bands(predictor.prediction_bands, static_cast<std::uint32_t>(z)));
    }
    std::vector<std::int64_t> values;
    if (!read_list_of(line, name, std::numeric_limits<std::int32_t>::min(),
                      std::numeric_limits<std::int32_t>::max(), count, values)) {
        return false;
    }
    std::size_t next = 0;
    for (std::size_t z = 0; z < bands.size(); ++z) {
        for (unsigned i = 0; full && i < ccsds123::kDirectionalDifferences; ++i) {
            bands[z].directional_weight_init[i] = static_cast<std::int32_t>(values[next++]);
        }
        const unsigned previous =
            ccsds123::previous_bands(predictor.prediction_bands, static_cast<std::uint32_t>(z));
        for (unsigned i = 0; i < previous; ++i) {
            bands[z].central_weight_init[i] = static_cast<std::int32_t>(values[next++]);
        }
    }
    return true;
}

/// Reads weight exponent offsets: for z = 0 to NZ - 1, in full prediction mode the intra-band
/// offset, then the inter-band offsets of bands z - 1 to z - P*z. This is the order of the table
/// in the header (5.3.3.3.3.2).
///
/// @param[in] line the command line.
/// @param[in] name the option, which must have been given.
/// @param[in] predictor P and the prediction mode.
/// @param[in,out] bands NZ entries; the weight exponent offsets are set.
/// @return whether the list was read.
[[nodiscard]] inline bool read_weight_offsets(const CommandLine &line, const std::string &name,
                                              const ccsds123::PredictorParams &predictor,
                                              std::span<ccsds123::BandParams> bands) {
    const bool full = predictor.mode == ccsds123::PredictionMode::Full;
    std::uint64_t count = 0;
    for (std::size_t z = 0; z < bands.size(); ++z) {
        count += (full ? 1U : 0U) + ccsds123::previous_bands(predictor.prediction_bands,
                                                             static_cast<std::uint32_t>(z));
    }
    std::vector<std::int64_t> values;
    if (!read_list_of(line, name, ccsds123::kMinWeightExponentOffset,
                      ccsds123::kMaxWeightExponentOffset, count, values)) {
        return false;
    }
    std::size_t next = 0;
    for (std::size_t z = 0; z < bands.size(); ++z) {
        if (full) {
            bands[z].intra_band_offset = static_cast<std::int8_t>(values[next++]);
        }
        const unsigned previous =
            ccsds123::previous_bands(predictor.prediction_bands, static_cast<std::uint32_t>(z));
        for (unsigned i = 0; i < previous; ++i) {
            bands[z].inter_band_offset[i] = static_cast<std::int8_t>(values[next++]);
        }
    }
    return true;
}

/// Reads one value for each band into a member of the band table.
///
/// @param[in] line the command line.
/// @param[in] name the option, which must have been given.
/// @param[in] high the largest value accepted; the smallest is 0.
/// @param[in,out] items NZ entries.
/// @param[in] store sets the value in an entry.
/// @return whether the list was read.
template <typename T, typename Store>
[[nodiscard]] bool read_per_band(const CommandLine &line, const std::string &name,
                                 std::int64_t high, std::span<T> items, Store store) {
    std::vector<std::int64_t> values;
    if (!read_list_of(line, name, 0, high, items.size(), values)) {
        return false;
    }
    for (std::size_t z = 0; z < items.size(); ++z) {
        store(items[z], values[z]);
    }
    return true;
}

} // namespace tool123

#endif // CCSDS123X0B2_MAIN_TOOL_SUPPORT_HPP
