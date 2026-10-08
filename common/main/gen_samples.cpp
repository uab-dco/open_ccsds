// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Sample generator of the common harnesses: builds the hand-made cases of the harnesses in
// common/fuzz/ with the input formats described in common/fuzz/format_*.hpp, writes them as
// files named by the sha256 of their content, and writes the inventory document.
//
// Usage: common_gen_samples <sample dir> <inventory file>
//   <sample dir>      the directory that holds in/<harness>/manual/ (common/sample for the repo)
//   <inventory file>  the markdown inventory to write (common/doc/bitio-vectors.md for the repo)
//
// Only the generated subfolders of each manual/ directory are deleted and recreated; regression/
// (cases found by fuzzers) is never touched, only listed. The output is deterministic: the same
// program always writes the same files and the same text.
#include <common/analyzer.hpp>

#include "gen_bit_packer.hpp"
#include "gen_reader.hpp"
#include "gen_roundtrip.hpp"
#include "gen_sample_io.hpp"
#include "gen_samples.hpp"
#include "gen_writer.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>

namespace {

namespace fs = std::filesystem;

/// Regression cases: file name prefix (16 hex digits) to the note of the inventory. Files of a
/// regression folder that are not listed here appear in the inventory with a generic note.
// False positive of GCC -fanalyzer: a static map of strings; the analyzer reports a leak of one of
// its nodes at the end of the initializer, but the map owns and frees them.
COMMON_ANALYZER_IGNORE_BEGIN("-Wanalyzer-malloc-leak")
const std::map<std::string, std::string> kRegressionNotes = {
    {"ac85a95b25483ccb",
     "read_unary with 64 valid bits left in the accumulator by the byte by byte refill"},
    {"c2049b2b79817861",
     "read_unary with 64 valid bits left in the accumulator by the byte by byte refill"},
};
COMMON_ANALYZER_IGNORE_END

/// Harness names in the order of the inventory.
const char *const kHarnesses[] = {"fuzz_bitio_roundtrip", "fuzz_bitio_reader", "fuzz_bitio_writer",
                                  "fuzz_sample_io", "fuzz_bit_packer"};

/// Fails the run with a message.
///
/// @param[in] message what went wrong.
/// @return always 1.
int fail(const std::string &message) {
    static_cast<void>(std::fprintf(stderr, "gen_samples: %s\n", message.c_str()));
    return 1;
}

/// Writes the files of every case, replacing the generated subfolders.
///
/// @param[in] inv the cases.
/// @param[in] root the sample directory.
/// @return empty on success, else the error message.
std::string write_files(const gen::Inventory &inv, const fs::path &root) {
    std::set<std::pair<std::string, std::string>> folders;
    for (const gen::Case &c : inv.cases()) {
        folders.emplace(c.harness, c.folder);
    }
    std::error_code ec;
    for (const auto &[harness, folder] : folders) {
        const fs::path dir = root / "in" / harness / "manual" / folder;
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        if (ec) {
            return "cannot create " + dir.string();
        }
    }
    for (const gen::Case &c : inv.cases()) {
        std::ofstream out(root / "in" / c.harness / "manual" / c.folder / c.hash, std::ios::binary);
        out.write(reinterpret_cast<const char *>(c.bytes.data()),
                  static_cast<std::streamsize>(c.bytes.size()));
        if (!out) {
            return "cannot write " + c.hash;
        }
    }
    return {};
}

/// Lists the files of a harness regression folder, sorted by name.
///
/// @param[in] dir the regression folder; may not exist.
/// @return pairs of file name and size.
std::vector<std::pair<std::string, std::uintmax_t>> list_regression(const fs::path &dir) {
    std::vector<std::pair<std::string, std::uintmax_t>> files;
    std::error_code ec;
    if (fs::is_directory(dir, ec)) {
        for (const auto &entry : fs::directory_iterator(dir, ec)) {
            if (entry.is_regular_file()) {
                files.emplace_back(entry.path().filename().string(), entry.file_size());
            }
        }
    }
    std::ranges::sort(files);
    return files;
}

/// Where the generator reads and writes.
struct Paths {
    fs::path root;      ///< the sample directory
    fs::path inventory; ///< the inventory document
};

/// Writes the inventory document.
///
/// @param[in] inv the cases.
/// @param[in] paths the sample directory (for the regression listing) and the file to write.
/// @return true on success.
bool write_inventory(const gen::Inventory &inv, const Paths &paths) {
    const fs::path &root = paths.root;
    std::ofstream out(paths.inventory, std::ios::binary);
    out << "# Hand-made vectors of the common harnesses\n\n"
           "Every file is named by the sha256 of its content (the table shows the first 16 hex "
           "digits) and lives under `sample/in/<harness>/manual/<folder>/`. Input formats are "
           "described once in `fuzz/format_*.hpp` (shared by the harnesses and the generator) and "
           "documented at the top of each harness in `fuzz/`. No expected-result files: each case "
           "only has to satisfy the harness properties, which are checked against the reference "
           "models in `fuzz/bitio_reference.hpp` (for `fuzz_bit_packer`, against the software "
           "bit writer and reader). Origin: generated by `main/gen_samples.cpp` "
           "(`common_gen_samples <sample dir> <this file>`), which also writes this file: do not "
           "edit it by hand. The `regression` folders hold cases found by fuzzers; they are not "
           "generated and are listed from the files on disk.\n";
    for (const char *harness : kHarnesses) {
        out << "\n## " << harness << "\n\n| Folder/hash | Bytes | Case |\n|---|---|---|\n";
        for (const gen::Case &c : inv.cases()) {
            if (c.harness == harness) {
                out << "| `" << c.folder << "/" << c.hash.substr(0, 16) << "` | " << c.bytes.size()
                    << " | " << c.description << " |\n";
            }
        }
        for (const auto &[name, size] :
             list_regression(root / "in" / harness / "manual" / "regression")) {
            const auto note = kRegressionNotes.find(name.substr(0, 16));
            out << "| `regression/" << name.substr(0, 16) << "` | " << size << " | "
                << (note != kRegressionNotes.end() ? note->second : "no note recorded") << " |\n";
        }
    }
    return static_cast<bool>(out);
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 3) {
        return fail("usage: common_gen_samples <sample dir> <inventory file>");
    }
    gen::Inventory inv;
    gen::roundtrip::add_cases(inv);
    gen::roundtrip::add_incoherent(inv);
    gen::reader::add_cases(inv);
    gen::reader::add_incoherent(inv);
    gen::writer::add_cases(inv);
    gen::writer::add_incoherent(inv);
    gen::sample_io::add_cases(inv);
    gen::sample_io::add_incoherent(inv);
    gen::bit_packer::add_cases(inv);
    gen::bit_packer::add_incoherent(inv);
    const Paths paths{.root = argv[1], .inventory = argv[2]};
    const std::string error = write_files(inv, paths.root);
    if (!error.empty()) {
        return fail(error);
    }
    if (!write_inventory(inv, paths)) {
        return fail("cannot write the inventory");
    }
    std::printf("wrote %zu cases\n", inv.cases().size());
    return 0;
}
