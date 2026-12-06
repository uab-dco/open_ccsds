// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The cases of the verification run over the external vectors of CCSDS 122.0-B-1
// (main/verify_samples.cpp): the folders of a set, their .configuration files
// and README-described extras, turned into the parameters of our library. Tool code: the STL is
// used freely.
//
// cppcheck-suppress-file normalCheckLevelMaxBranches
#ifndef CCSDS122X0B2_MAIN_VERIFY_CASES_HPP
#define CCSDS122X0B2_MAIN_VERIFY_CASES_HPP

#include "tool_support.hpp"

#include <ccsds122x0b2/ccsds122.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace verify122 {

namespace fs = std::filesystem;

/// Which of the header parts 2, 3 and 4 each segment carries (headers_to_include of the files).
enum class PartsLayout : std::uint8_t {
    None,      ///< Part 1 only, in every segment (0)
    FirstOnly, ///< Parts 2 and 4 in the first segment only; Part 3 also where S is not the size (1,
               ///< 2)
    Every,     ///< every part in every segment (a variant tried when the first choice fails)
};

/// An intermediate file of the DWT stage (.block.coef, .sub.coef, ...).
struct DwtFile {
    fs::path path;
    std::string suffix; ///< what follows the name of the image in the file name
};

/// A decoded-coefficient file of a lossy stream (BPEdecoded.NNN).
struct DecodedFile {
    fs::path path;
    double bits_per_pixel = 0.0; ///< NNN / 100
};

/// A file of coded bits of the DC or AC stage (test_DCAC).
struct BitsFile {
    fs::path path;
    std::string kind; ///< "dc", "ac" or "dcac"
};

/// One vector: an image, the parameters of its configuration and the files that go with it.
struct Case {
    std::string name; ///< folder/image, or folder/image#extra
    fs::path input;
    fs::path expected;                  ///< the compressed file; empty when only bits files exist
    std::vector<fs::path> alternatives; ///< other versions of the compressed file (kept as found)
    std::vector<DwtFile> dwt;
    std::vector<DecodedFile> decoded;
    std::vector<BitsFile> bits;
    std::string skip_reason; ///< not empty: the case cannot be run, and why
    std::vector<std::string> notes;
    ccsds122::FrameParams frame;
    ccsds122::SegmentPolicy policy;
    PartsLayout layout = PartsLayout::FirstOnly;
    std::uint32_t config_s = 0;
    bool opt_from_readme = false; ///< a variant that tries OptDCSelect = OptACSelect = 0
};

using Config = std::map<std::string, std::int64_t>;

/// @param[in] text a line or a file name.
/// @return it without blanks and carriage returns at both ends.
[[nodiscard]] inline std::string trim(const std::string &text) {
    const std::string blanks = " \t\r\n";
    const std::size_t first = text.find_first_not_of(blanks);
    if (first == std::string::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(blanks) - first + 1U);
}

/// Reads a .configuration file: lines "Key = number" (the keys of the files of the CCSDS vectors).
///
/// @param[in] path the file.
/// @return the values, or nothing when the file cannot be read.
[[nodiscard]] inline std::optional<Config> read_config(const fs::path &path) {
    std::ifstream in(path);
    if (!in) {
        return std::nullopt;
    }
    Config config;
    std::string line;
    while (std::getline(in, line)) {
        const std::size_t equals = line.find('=');
        if (equals == std::string::npos) {
            continue;
        }
        const std::string key = trim(line.substr(0, equals));
        const std::string value = trim(line.substr(equals + 1U));
        const auto number = tool122::parse_integer(value, INT64_MIN, INT64_MAX);
        if (!key.empty() && number.has_value()) {
            config[key] = *number;
        }
    }
    return config;
}

/// @param[in] config a configuration.
/// @param[in] key a key.
/// @param[in] fallback the value if the key is absent.
/// @return the value.
[[nodiscard]] inline std::int64_t value_of(const Config &config, const std::string &key,
                                           std::int64_t fallback = 0) {
    const auto found = config.find(key);
    return found == config.end() ? fallback : found->second;
}

/// @param[in] folder a directory.
/// @param[in] name a file name.
/// @return the path when the file exists, else an empty path.
[[nodiscard]] inline fs::path existing(const fs::path &folder, const std::string &name) {
    std::error_code error;
    const fs::path path = folder / name;
    return fs::is_regular_file(path, error) ? path : fs::path();
}

/// The files of imageLib, found by their name (the inputs that a folder lacks).
class ImageLibrary {
  public:
    /// @param[in] root the folder imageLib, which may not exist.
    explicit ImageLibrary(const fs::path &root) {
        std::error_code error;
        if (!fs::is_directory(root, error)) {
            return;
        }
        for (const auto &entry : fs::recursive_directory_iterator(root, error)) {
            if (entry.is_regular_file(error)) {
                files_.emplace(entry.path().filename().string(), entry.path());
            }
        }
    }

    /// @param[in] name a file name.
    /// @return its path in imageLib, or an empty path.
    [[nodiscard]] fs::path find(const std::string &name) const {
        const auto found = files_.find(name);
        return found == files_.end() ? fs::path() : found->second;
    }

  private:
    std::map<std::string, fs::path> files_;
};

/// The suffixes of the DWT intermediates that are looked for next to an image.
inline constexpr std::array<const char *, 7> kDwtSuffixes = {
    ".block.coef",      ".block.coef.shifted", ".sub.coef",      ".block.coef.f0",
    ".block.coef.f0i4", ".sub.coef.f0",        ".block.coef.new"};

/// Finds the files that go with an image.
///
/// @param[in] folder the folder.
/// @param[in] base the file name of the image.
/// @param[in,out] c the case: dwt and decoded are filled.
inline void find_companions(const fs::path &folder, const std::string &base, Case &c) {
    for (const char *suffix : kDwtSuffixes) {
        if (const fs::path path = existing(folder, base + suffix); !path.empty()) {
            c.dwt.push_back({path, suffix});
        }
    }
    std::error_code error;
    std::vector<fs::path> names;
    for (const auto &entry : fs::directory_iterator(folder, error)) {
        names.push_back(entry.path());
    }
    std::ranges::sort(names);
    for (const fs::path &path : names) {
        const std::string name = path.filename().string();
        const std::size_t at = name.find("BPEdecoded.");
        if (name.rfind(base, 0) != 0U || at == std::string::npos) {
            continue;
        }
        const auto digits = tool122::parse_integer(name.substr(at + 11U), 0, 100000);
        if (digits.has_value()) {
            c.decoded.push_back({path, static_cast<double>(*digits) / 100.0});
        }
    }
}

/// Turns a configuration into the parameters of a case.
///
/// @param[in] config the values of the configuration, with any change of the extras applied.
/// @param[in,out] c the case: the frame, the policy and the layout are set, or skip_reason.
inline void apply_config(const Config &config, Case &c) {
    static constexpr std::array<const char *, 7> kRequired = {
        "ImageWidth",   "ImageHeight",    "PixelBitDepth", "S",
        "SegByteLimit", "CodeWordLength", "DWTType"};
    for (const char *key : kRequired) {
        if (!config.contains(key)) {
            c.skip_reason = tool122::join({"the configuration has no ", key});
            return;
        }
    }
    ccsds122::ImageParams &image = c.frame.image;
    image.width = static_cast<std::uint32_t>(value_of(config, "ImageWidth"));
    image.height = static_cast<std::uint32_t>(value_of(config, "ImageHeight"));
    image.bit_depth = static_cast<std::uint32_t>(value_of(config, "PixelBitDepth"));
    image.signed_pixels = value_of(config, "SignedPixels") != 0;
    image.integer_dwt = value_of(config, "DWTType") == 1;
    if (value_of(config, "TransposeImg") != 0) {
        c.skip_reason = "TransposeImg is set; the compressor of the library never writes it";
        return;
    }
    if (ccsds122::validate_image_params(image) != ccsds122::Status::Ok) {
        c.skip_reason = tool122::join(
            {"image ", std::to_string(image.width), "x", std::to_string(image.height), " depth ",
             std::to_string(image.bit_depth),
             " is outside the limits of B-2 (17 or more columns and rows, table 3-1 depths)"});
        return;
    }
    const std::int64_t headers = value_of(config, "headers_to_include", 2);
    if (headers < 0 || headers > 2) {
        c.skip_reason = "headers_to_include is not 0, 1 or 2";
        return;
    }
    c.layout = headers == 0 ? PartsLayout::None : PartsLayout::FirstOnly;
    c.frame.code_word_bytes = static_cast<std::uint8_t>(value_of(config, "CodeWordLength"));
    c.frame.opt_dc_select = value_of(config, "OptDCSelect") != 0;
    c.frame.opt_ac_select = value_of(config, "OptACSelect") != 0;
    c.config_s = static_cast<std::uint32_t>(value_of(config, "S"));
    const std::uint64_t blocks = ccsds122::image_geometry(image).block_count;
    c.frame.segment_blocks = c.config_s;
    if (blocks < c.config_s) {
        c.frame.segment_blocks = static_cast<std::uint32_t>(blocks);
        c.notes.push_back(
            tool122::join({"S of the file (", std::to_string(c.config_s), ") is above the ",
                           std::to_string(blocks), " blocks: S taken as the block count"}));
    }
    if (value_of(config, "CustomWtFlag") != 0) {
        c.frame.custom_weights = true;
        for (std::size_t i = 0; i < c.frame.weights.exponent.size(); ++i) {
            c.frame.weights.exponent[i] = static_cast<std::uint8_t>(
                value_of(config, tool122::join({"CustomWt[", std::to_string(i), "]"})));
        }
    }
    const std::uint32_t word = c.frame.code_word_bytes;
    const auto limit = static_cast<std::uint32_t>(value_of(config, "SegByteLimit"));
    c.policy = ccsds122::lossless_policy(word);
    const std::uint32_t unit = word == 0U ? 1U : word;
    c.policy.seg_byte_limit = std::min(limit, ccsds122::kMaxSegByteLimit) / unit * unit;
    c.policy.dc_stop = value_of(config, "DCStop") != 0;
    c.policy.bit_plane_stop = static_cast<std::uint8_t>(value_of(config, "BitPlaneStop"));
    c.policy.stage_stop = static_cast<std::uint8_t>(value_of(config, "StageStop"));
    c.policy.use_fill = value_of(config, "UseFill") != 0;
    c.frame.adjust_last_byte_limit = value_of(config, "adjust_byte_limit_for_last_segment") != 0;
}

/// Fills the files of a case: the input (in the folder, else in imageLib) and the expected output.
///
/// @param[in] folder the folder of the case.
/// @param[in] base the file name of the image.
/// @param[in] library imageLib.
/// @param[in,out] c the case.
inline void find_input(const fs::path &folder, const std::string &base, const ImageLibrary &library,
                       Case &c) {
    c.input = existing(folder, base);
    if (c.input.empty()) {
        c.input = library.find(base);
        if (!c.input.empty()) {
            c.notes.push_back("input taken from imageLib");
        }
    }
    if (c.input.empty() && c.skip_reason.empty()) {
        c.skip_reason = tool122::join({"input absent: ", base});
    }
}

/// The compressed file of an image, under the names that the folders use.
///
/// @param[in] folder the folder.
/// @param[in] base the file name of the image.
/// @return the path, or an empty path.
[[nodiscard]] inline fs::path find_expected(const fs::path &folder, const std::string &base) {
    for (const char *suffix : {".block.coef.out", ".out", "..out"}) {
        if (const fs::path path = existing(folder, base + suffix); !path.empty()) {
            return path;
        }
    }
    return {};
}

/// @param[in] folder the name of a folder of the set, such as test_hdr234_mode_2byte.
/// @param[in] name what to replace.
/// @param[in] with its replacement.
/// @return the name with the first occurrence replaced.
[[nodiscard]] inline std::string replaced(std::string folder, const std::string &name,
                                          const std::string &with) {
    const std::size_t at = folder.find(name);
    if (at != std::string::npos) {
        folder.replace(at, name.size(), with);
    }
    return folder;
}

/// Makes the cases of one folder of a set.
///
/// @param[in] folder the folder test_*.
/// @param[in] library imageLib.
/// @return the cases, in order of file name.
[[nodiscard]] inline std::vector<Case> cases_of_folder(const fs::path &folder,
                                                       const ImageLibrary &library) {
    std::vector<Case> cases;
    const std::string folder_name = folder.filename().string();
    std::vector<std::string> names;
    std::error_code error;
    for (const auto &entry : fs::directory_iterator(folder, error)) {
        names.push_back(entry.path().filename().string());
    }
    std::ranges::sort(names);
    constexpr std::string_view kConfiguration = ".configuration";
    for (const std::string &file : names) {
        if (file.size() <= kConfiguration.size() ||
            file.compare(file.size() - kConfiguration.size(), kConfiguration.size(),
                         kConfiguration) != 0) {
            continue;
        }
        const std::string base = file.substr(0, file.size() - kConfiguration.size());
        Case c;
        c.name = folder_name + "/" + base;
        const auto config = read_config(folder / file);
        if (!config) {
            c.skip_reason = "the configuration cannot be read";
        } else {
            apply_config(*config, c);
        }
        find_input(folder, base, library, c);
        c.expected = find_expected(folder, base);
        if (const fs::path original = existing(folder, base + ".block.coef.out.original");
            !original.empty()) {
            c.alternatives.push_back(original);
        }
        if (c.expected.empty() && c.skip_reason.empty()) {
            c.skip_reason = "expected compressed file absent";
        }
        find_companions(folder, base, c);
        cases.push_back(std::move(c));
    }
    // The cases that have no configuration file of their own, described by the README of the
    // folder.
    const bool mode = folder_name.find("_mode_") != std::string::npos;
    const bool oddsize = folder_name.find("oddsize") != std::string::npos;
    if (mode || oddsize) {
        const std::string sibling = mode ? replaced(folder_name, "_mode_", "_") : folder_name;
        const std::string image = mode ? "marstest.raw" : "spot-la_b3.raw";
        const auto config =
            read_config(folder.parent_path() / sibling / (image + ".configuration"));
        for (const std::string &file : names) {
            const std::string prefix = image + ".block.coef.out.";
            if (file.rfind(prefix, 0) != 0U) {
                continue;
            }
            const std::string tag = file.substr(prefix.size());
            Config changed = config.value_or(Config());
            Case c;
            c.name = folder_name + "/" + image + "#" + tag;
            if (mode && tag == "DCStop") {
                // The README says BitPlaneStop and StageStop are ignored (4.2.3.2.3 c), so their
                // values are free, but the header of the vector holds them: the values of the
                // lossless configuration (BitPlaneStop 0, StageStop 3), not the 1 of the other
                // vectors of the folder.
                changed["DCStop"] = 1;
                changed["BitPlaneStop"] = 0;
                changed["StageStop"] = 3;
                c.notes.push_back("README: DCStop 1, BitPlaneStop and StageStop ignored (0 and 3 "
                                  "taken, as the header of the vector has them)");
            } else if (mode && tag.rfind("b1StageStop", 0) == 0U) {
                changed["BitPlaneStop"] = 1;
                changed["StageStop"] = tool122::parse_integer(tag.substr(11U), 0, 3).value_or(3);
            } else if (oddsize && tag == "600") {
                changed["SegByteLimit"] = 3000;
                changed["UseFill"] = 1;
                changed["adjust_byte_limit_for_last_segment"] = 1;
                c.notes.push_back("README: bpp 6, 3000 bytes; the last segment 1500, no Part 2");
            } else {
                continue;
            }
            if (!config) {
                c.skip_reason = "the configuration of the image in the sibling folder is absent";
            } else {
                apply_config(changed, c);
            }
            find_input(folder, image, library, c);
            c.expected = folder / file;
            find_companions(folder, image, c);
            c.dwt.clear();
            c.decoded.clear();
            cases.push_back(std::move(c));
        }
    }
    // test_DCAC: files of coded bits of the DC and AC stages of the 32x32 images, whose
    // parameters are those of the same image in test_hdr1_*.
    if (folder_name == "test_DCAC") {
        std::map<std::string, Case> by_image;
        for (const std::string &file : names) {
            for (const auto &[ending, kind] :
                 {std::pair<const char *, const char *>{".dcacBitsOnly", "dcac"},
                  {".dcBitsOnly", "dc"},
                  {".acBitsOnly", "ac"}}) {
                const std::string tail = ending;
                if (file.size() <= tail.size() ||
                    file.compare(file.size() - tail.size(), tail.size(), tail) != 0) {
                    continue;
                }
                const std::string base = file.substr(0, file.size() - tail.size());
                Case &c = by_image[base];
                c.bits.push_back({folder / file, kind});
            }
        }
        const std::string suffix =
            folder.parent_path().filename().string() == "Output2Byte" ? "2byte" : "byte";
        for (auto &[base, c] : by_image) {
            c.name = folder_name + "/" + base;
            const auto config = read_config(folder.parent_path() / ("test_hdr1_" + suffix) /
                                            (base + ".configuration"));
            if (!config) {
                c.skip_reason = "the configuration in test_hdr1_* is absent";
            } else {
                apply_config(*config, c);
            }
            find_input(folder, base, library, c);
            find_companions(folder, base, c);
            c.decoded.clear();
            cases.push_back(std::move(c));
        }
    }
    return cases;
}

/// @param[in] set_folder the folder of a set (OutputByte or Output2Byte).
/// @param[in] library_folder the folder imageLib.
/// @return every case of the set, folder by folder.
[[nodiscard]] inline std::vector<Case> cases_of_set(const fs::path &set_folder,
                                                    const fs::path &library_folder) {
    const ImageLibrary library(library_folder);
    std::vector<fs::path> folders;
    std::error_code error;
    for (const auto &entry : fs::directory_iterator(set_folder, error)) {
        if (entry.is_directory(error) && entry.path().filename().string().rfind("test_", 0) == 0U) {
            folders.push_back(entry.path());
        }
    }
    std::ranges::sort(folders);
    std::vector<Case> cases;
    for (const fs::path &folder : folders) {
        std::vector<Case> more = cases_of_folder(folder, library);
        for (Case &c : more) {
            cases.push_back(std::move(c));
        }
    }
    return cases;
}

} // namespace verify122

#endif // CCSDS122X0B2_MAIN_VERIFY_CASES_HPP
