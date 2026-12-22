// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The counts of a verification run over external vectors (main/verify_samples.cpp). Tool code:
// the STL is used freely.
#ifndef CCSDS124X0B1_MAIN_VERIFY_REPORT_HPP
#define CCSDS124X0B1_MAIN_VERIFY_REPORT_HPP

#include <cstddef>
#include <cstdio>
#include <map>
#include <string>

namespace verify124 {

/// The results of one set of vectors. A vector is compared by one or more checks. It fails when a
/// check failed; else it passes when at least one check compared it; else it is skipped.
class Report {
  public:
    /// Starts the checks of a vector.
    void begin(const std::string &vector_name) {
        name_ = vector_name;
        compared_ = 0;
        failed_ = 0;
    }

    /// @param[in] check what was compared.
    /// @param[in] why empty when it came out as expected, else what differs.
    void check(const std::string &check, const std::string &why) {
        ++compared_;
        if (why.empty()) {
            ++checks_[check].passed;
        } else {
            ++checks_[check].failed;
            ++failed_;
            std::printf("FAIL %s: %s: %s\n", name_.c_str(), check.c_str(), why.c_str());
        }
    }

    /// A comparison that was not made.
    ///
    /// @param[in] check what was not compared.
    /// @param[in] reason why.
    void skip(const std::string &check, const std::string &reason) {
        ++checks_[check].skipped[reason];
    }

    /// Ends the checks of a vector.
    void end() {
        ++run_;
        if (failed_ != 0) {
            ++failed_vectors_;
        } else if (compared_ != 0) {
            ++passed_vectors_;
        } else {
            ++skipped_vectors_;
        }
    }

    /// Counts a remark, to be listed with its number of occurrences.
    void note(const std::string &text) { ++notes_[text]; }

    /// Prints the counts.
    ///
    /// @param[in] set the name of the set.
    void print(const std::string &set) const {
        std::printf("== %s: vectors run %zu, passed %zu, failed %zu, skipped %zu\n", set.c_str(),
                    run_, passed_vectors_, failed_vectors_, skipped_vectors_);
        for (const auto &[name, counts] : checks_) {
            std::size_t skipped = 0;
            for (const auto &[reason, count] : counts.skipped) {
                skipped += count;
            }
            std::printf("   check %s: passed %zu, failed %zu, skipped %zu\n", name.c_str(),
                        counts.passed, counts.failed, skipped);
            for (const auto &[reason, count] : counts.skipped) {
                std::printf("      skipped %zu: %s\n", count, reason.c_str());
            }
        }
        for (const auto &[text, count] : notes_) {
            std::printf("   note (%zu): %s\n", count, text.c_str());
        }
    }

    /// @return 0 when something was compared and nothing failed, else 1.
    [[nodiscard]] int exit_status() const {
        return failed_vectors_ == 0 && passed_vectors_ != 0 ? 0 : 1;
    }

  private:
    struct Counts {
        std::size_t passed = 0;
        std::size_t failed = 0;
        std::map<std::string, std::size_t> skipped;
    };

    std::map<std::string, Counts> checks_;
    std::map<std::string, std::size_t> notes_;
    std::string name_;
    std::size_t compared_ = 0;
    std::size_t failed_ = 0;
    std::size_t run_ = 0;
    std::size_t passed_vectors_ = 0;
    std::size_t failed_vectors_ = 0;
    std::size_t skipped_vectors_ = 0;
};

} // namespace verify124

#endif // CCSDS124X0B1_MAIN_VERIFY_REPORT_HPP
