// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shared by the case generators of ccsds122x0b2: the expected outputs of some cases, written to
// sample/out/<harness>/manual/<folder>/ under the name of their input. An expected output is
// text worked out by hand from the equations of the standard and typed into the generator. It is
// never taken from what the code computes. Tool code: the STL is used freely.
//
// Local copy of the same file of ccsds124x0b1, unchanged except for the names.
#ifndef CCSDS122X0B2_MAIN_GEN_EXPECTED_HPP
#define CCSDS122X0B2_MAIN_GEN_EXPECTED_HPP

#include "gen_support.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace gen122 {

/// One expected output.
struct Expected {
    std::string harness;
    std::string folder;
    std::string hash; ///< of the input it belongs to
    std::string text;
};

/// The cases of a generator and the expected outputs of some of them.
struct Cases {
    gen::Inventory inventory;
    std::vector<Expected> expected;

    /// Adds a case that only has to satisfy the properties of its harness.
    ///
    /// @param[in] harness harness name.
    /// @param[in] folder subfolder name.
    /// @param[in] description one line.
    /// @param[in] bytes the input.
    void add(const std::string &harness, const std::string &folder, const std::string &description,
             std::vector<std::uint8_t> bytes) {
        inventory.add(harness, folder, description, std::move(bytes));
    }

    /// Adds a case with an expected output worked out by hand.
    ///
    /// @param[in] harness harness name.
    /// @param[in] folder subfolder name.
    /// @param[in] description one line.
    /// @param[in] bytes the input.
    /// @param[in] text the expected output of the harness.
    void add_worked(const std::string &harness, const std::string &folder,
                    const std::string &description, std::vector<std::uint8_t> bytes,
                    const std::string &text) {
        add(harness, folder, description + " (expected output worked by hand)", std::move(bytes));
        expected.push_back(Expected{.harness = harness,
                                    .folder = folder,
                                    .hash = inventory.cases().back().hash,
                                    .text = text});
    }
};

/// Writes the expected outputs, after erasing the output folders of every folder of the
/// inventory (so that none is left behind by a case that changed).
///
/// @param[in] cases the cases.
/// @param[in] root the sample directory (ccsds122x0b2/sample in the repository).
/// @return whether everything was written.
inline bool write_expected(const Cases &cases, const std::filesystem::path &root) {
    std::error_code error;
    for (const gen::Case &c : cases.inventory.cases()) {
        std::filesystem::remove_all(root / "out" / c.harness / "manual" / c.folder, error);
        if (error) {
            return false;
        }
    }
    for (const Expected &e : cases.expected) {
        const std::filesystem::path directory = root / "out" / e.harness / "manual" / e.folder;
        std::filesystem::create_directories(directory, error);
        std::ofstream out(directory / e.hash, std::ios::binary);
        out << e.text;
        if (error || !out) {
            return false;
        }
    }
    return true;
}

/// The whole of a generator program.
///
/// @param[in] module the module.
/// @param[in] cases its cases.
/// @param[in] argc the argument count of main().
/// @param[in] argv the arguments of main(): the sample directory and the inventory document.
/// @return the exit status of the program.
inline int run_generator_with_expected(const Module &module, const Cases &cases, int argc,
                                       char **argv) {
    const int status = run_generator(module, cases.inventory, argc, argv);
    if (status != 0) {
        return status;
    }
    if (!write_expected(cases, argv[1])) {
        static_cast<void>(
            std::fprintf(stderr, "%s: cannot write the outputs\n", module.program.c_str()));
        return 1;
    }
    static_cast<void>(std::printf("wrote %zu expected outputs\n", cases.expected.size()));
    return 0;
}

} // namespace gen122

#endif // CCSDS122X0B2_MAIN_GEN_EXPECTED_HPP
