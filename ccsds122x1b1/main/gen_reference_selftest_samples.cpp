// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file normalCheckLevelMaxBranches
//
// Generator of the hand-made cases of fuzz_reference_selftest: one input file of
// one byte per case of the reference model, named by the sha256 of its content, and the expected
// output next to it under sample/out. The expected text is the one derived by hand in
// fuzz/output_reference_selftest.hpp (the "want" of each case), never the output of the model.
// Only its own subfolders (worked, property) are erased and rebuilt. Tool code: the STL is used
// freely.
//
// Usage: ccsds122x1b1_gen_reference_selftest_samples <sample dir>
#include "../fuzz/output_reference_selftest.hpp"

#include <devtool/sha256.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace {

/// @param[in] path a file to write.
/// @param[in] text its content.
/// @return whether it was written.
bool write_file(const std::filesystem::path &path, const std::string &text) {
    std::ofstream out(path, std::ios::binary);
    out << text;
    return static_cast<bool>(out);
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 2) {
        static_cast<void>(std::fprintf(
            stderr, "usage: ccsds122x1b1_gen_reference_selftest_samples <sample dir>\n"));
        return 1;
    }
    const std::filesystem::path samples(argv[1]);
    const std::string harness = "fuzz_reference_selftest";
    const auto &list = testing122x1::selftest::cases();
    std::error_code ec;
    for (const char *folder : {"worked", "property"}) {
        std::filesystem::remove_all(samples / "in" / harness / "manual" / folder, ec);
        std::filesystem::remove_all(samples / "out" / harness / "manual" / folder, ec);
    }
    for (std::size_t i = 0; i < list.size(); ++i) {
        const std::string name = list[i].name;
        const std::string folder = name.starts_with("property_") ? "property" : "worked";
        const std::array<std::uint8_t, 1> content = {static_cast<std::uint8_t>(i)};
        const std::string hash = dco::sha256_hex(content);
        const std::filesystem::path input = samples / "in" / harness / "manual" / folder / hash;
        const std::filesystem::path output = samples / "out" / harness / "manual" / folder / hash;
        std::filesystem::create_directories(input.parent_path(), ec);
        std::filesystem::create_directories(output.parent_path(), ec);
        const std::string bytes(1, static_cast<char>(content[0]));
        if (!write_file(input, bytes) || !write_file(output, name + "\n" + list[i].want() + "\n")) {
            static_cast<void>(
                std::fprintf(stderr, "cannot write the files of case %s\n", name.c_str()));
            return 1;
        }
    }
    return 0;
}
