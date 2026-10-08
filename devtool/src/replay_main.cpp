// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Replay driver: runs every file named on the command line, and every regular
// file under each named directory, through LLVMFuzzerTestOneInput. Lets a fuzz
// harness double as a regression test and as a coverage or valgrind workload.
// Tool code, not library code: the STL is fine here.
#include <devtool/fuzz.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace {

bool replay_file(const std::filesystem::path &p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) {
        static_cast<void>(std::fprintf(stderr, "cannot read %s\n", p.string().c_str()));
        return false;
    }
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                                          std::istreambuf_iterator<char>());
    LLVMFuzzerTestOneInput(bytes.data(), bytes.size());
    return true;
}

} // namespace

int main(int argc, char **argv) {
    int files = 0;
    int errors = 0;
    for (int i = 1; i < argc; ++i) {
        const std::filesystem::path arg(argv[i]);
        std::error_code ec;
        if (std::filesystem::is_directory(arg, ec)) {
            for (const auto &entry : std::filesystem::recursive_directory_iterator(arg, ec)) {
                if (!entry.is_regular_file()) {
                    continue;
                }
                ++files;
                if (!replay_file(entry.path())) {
                    ++errors;
                }
            }
        } else {
            ++files;
            if (!replay_file(arg)) {
                ++errors;
            }
        }
    }
    std::printf("replayed %d inputs, %d unreadable\n", files, errors);
    return errors == 0 ? 0 : 1;
}
