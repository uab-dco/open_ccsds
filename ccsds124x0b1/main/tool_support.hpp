// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// What the compressor and decompressor tools share: the command line, numbers and files. Tool
// code: the STL is used freely; errors end up as one message on stderr.
//
// Local copy of the generic parts of ccsds123x0b2/main/tool_support.hpp:
// fail(), OptionSpec, CommandLine, parse_integer(), read_number(),
// read_file() and write_file(), unchanged except for the namespace and that read_number() takes
// its limits. describe() is that of this library.
#ifndef CCSDS124X0B1_MAIN_TOOL_SUPPORT_HPP
#define CCSDS124X0B1_MAIN_TOOL_SUPPORT_HPP

#include <ccsds124x0b1/ccsds124.hpp>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace tool124 {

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
[[nodiscard]] inline std::string describe(ccsds124::Error error) {
    using ccsds124::Error;
    switch (error) {
    case Error::InvalidParameter:
        return "a vector length or compression parameter that the standard does not allow";
    case Error::InsufficientMemory:
        return "the vector length of the stream is too large for the memory";
    case Error::InvalidVector:
        return "not a whole input vector, or a fill bit that is not zero";
    case Error::OutputOverflow:
        return "the output buffer is too small";
    case Error::InvalidCodedData:
        return "invalid compressed data";
    case Error::TruncatedData:
        return "the compressed data ends too early";
    case Error::UndecodableVector:
        return "this output vector does not give its input vector: the file is not a whole "
               "compressed stream";
    }
    return "unknown error";
}

/// One option of a tool.
struct OptionSpec {
    std::string_view name; ///< without the two dashes
    bool has_value;
};

/// A parsed command line: the options with their values, and the other arguments.
class CommandLine {
  public:
    /// Parses "--name", "--name value" and "--name=value" as the specs say; "--help" is always
    /// known. An option is given at most once.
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
            if (!options_.emplace(std::string(name), std::string(value.value_or(""))).second) {
                return fail("option --" + std::string(name) + " is given twice");
            }
        }
        return true;
    }

    [[nodiscard]] bool help() const { return help_; }

    [[nodiscard]] const std::vector<std::string> &positional() const { return positional_; }

    /// @return the value of an option, or nothing when it was not given.
    [[nodiscard]] std::optional<std::string> value(const std::string &name) const {
        const auto found = options_.find(name);
        if (found == options_.end()) {
            return std::nullopt;
        }
        return found->second;
    }

  private:
    std::map<std::string, std::string> options_;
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
/// option is not given.
///
/// @param[in] line the command line.
/// @param[in] name the option.
/// @param[in] low the smallest value accepted, representable in T.
/// @param[in] high the largest value accepted, representable in T.
/// @param[in,out] target the variable.
/// @return whether the option is absent or holds a number in range.
template <typename T>
[[nodiscard]] bool read_number(const CommandLine &line, const std::string &name, std::int64_t low,
                               std::int64_t high, T &target) {
    const std::optional<std::string> text = line.value(name);
    if (!text.has_value()) {
        return true;
    }
    const std::optional<std::int64_t> value = parse_integer(*text, low, high);
    if (!value.has_value()) {
        return fail("option --" + name + ": '" + *text + "' is not a number in range");
    }
    target = static_cast<T>(*value);
    return true;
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

} // namespace tool124

#endif // CCSDS124X0B1_MAIN_TOOL_SUPPORT_HPP
