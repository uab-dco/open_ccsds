// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shared pieces of the sample generator gen_samples: the list of cases being built. Tool code,
// not library code: the STL is used freely.
#ifndef COMMON_MAIN_GEN_SAMPLES_HPP
#define COMMON_MAIN_GEN_SAMPLES_HPP

#include <devtool/sha256.hpp>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace gen {

/// One generated input file.
struct Case {
    std::string harness;     ///< for example fuzz_bitio_reader
    std::string folder;      ///< subfolder of the harness manual/ directory
    std::string description; ///< one line for the inventory
    std::vector<std::uint8_t> bytes;
    std::string hash; ///< sha256 of the bytes, 64 lowercase hexadecimal characters
};

/// The cases of all harnesses, in the order they are added (which is the order of the
/// inventory).
class Inventory {
  public:
    /// Adds a case. Aborts when the same bytes were already added to the same harness folder
    /// (the file name would collide and the inventory would lie).
    ///
    /// @param[in] harness harness name.
    /// @param[in] folder subfolder name; "regression" is reserved for regression cases.
    /// @param[in] description one line, without the character '|'.
    /// @param[in] bytes the content of the file.
    void add(const std::string &harness, const std::string &folder, const std::string &description,
             std::vector<std::uint8_t> bytes) {
        Case c{.harness = harness,
               .folder = folder,
               .description = description,
               .bytes = std::move(bytes),
               .hash = {}};
        c.hash = dco::sha256_hex(c.bytes);
        bool clash = folder == "regression" || description.find('|') != std::string::npos;
        for (const Case &other : cases_) {
            clash = clash ||
                    (other.harness == harness && other.folder == folder && other.hash == c.hash);
        }
        if (clash) {
            static_cast<void>(std::fprintf(stderr, "invalid or duplicate case: %s/%s %s\n",
                                           harness.c_str(), folder.c_str(), description.c_str()));
            std::abort();
        }
        cases_.push_back(std::move(c));
    }

    /// @return all cases, in insertion order.
    [[nodiscard]] const std::vector<Case> &cases() const { return cases_; }

  private:
    std::vector<Case> cases_;
};

/// Builds the description of a repeated or parametrized case.
///
/// @param[in] value any number.
/// @return its decimal text.
inline std::string num(unsigned long long value) { return std::to_string(value); }

} // namespace gen

#endif // COMMON_MAIN_GEN_SAMPLES_HPP
