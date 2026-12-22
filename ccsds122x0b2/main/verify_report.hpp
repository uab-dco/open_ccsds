// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The counts of a verification run over external vectors (main/verify_samples.cpp). Tool code:
// the STL is used freely.
//
// Local copy of the same file of ccsds121x0b3, with the namespace changed and a limit
// on the failure lines that are printed.
#ifndef CCSDS122X0B2_MAIN_VERIFY_REPORT_HPP
#define CCSDS122X0B2_MAIN_VERIFY_REPORT_HPP

#include <cstddef>
#include <cstdio>
#include <map>
#include <numeric>
#include <string>

namespace verify122 {

/// The results of one set of vectors. A vector is compared by one or more checks. It fails when a
/// check failed; else it passes when at least one check compared it; else it is skipped.
class Report {
  public:
    /// Starts the checks of a vector.
    ///
    /// @param[in] vector_name what the vector is called in the messages.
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
            if (printed_failures_ < kMaxFailureLines) {
                std::printf("FAIL %s: %s: %s\n", name_.c_str(), check.c_str(), why.c_str());
                ++printed_failures_;
            }
        }
    }

    /// A comparison whose outcome is information, not a verdict (a file whose meaning is not
    /// certain, or a float comparison): it is printed and counted, and never fails the vector.
    ///
    /// @param[in] check what was compared.
    /// @param[in] text what the comparison found.
    void info(const std::string &check, const std::string &text) {
        ++compared_;
        ++checks_[check].informational;
        if (printed_infos_ < kMaxFailureLines) {
            std::printf("INFO %s: %s: %s\n", name_.c_str(), check.c_str(), text.c_str());
            ++printed_infos_;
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
    ///
    /// @param[in] text the remark.
    void note(const std::string &text) { ++notes_[text]; }

    /// Prints the counts.
    ///
    /// @param[in] set the name of the set.
    void print(const std::string &set) const {
        if (printed_failures_ < failed_total()) {
            std::printf("   (%zu more failures not printed)\n", failed_total() - printed_failures_);
        }
        std::printf("== %s: vectors run %zu, passed %zu, failed %zu, skipped %zu\n", set.c_str(),
                    run_, passed_vectors_, failed_vectors_, skipped_vectors_);
        for (const auto &[name, counts] : checks_) {
            std::size_t skipped = 0;
            for (const auto &[reason, count] : counts.skipped) {
                skipped += count;
            }
            std::printf("   check %s: passed %zu, failed %zu, skipped %zu, informational %zu\n",
                        name.c_str(), counts.passed, counts.failed, skipped, counts.informational);
            for (const auto &[reason, count] : counts.skipped) {
                std::printf("      skipped %zu: %s\n", count, reason.c_str());
            }
        }
        for (const auto &[text, count] : notes_) {
            std::printf("   note (%zu): %s\n", count, text.c_str());
        }
    }

    /// @return 1 when a vector failed, 77 (skipped, for ctest) when nothing was compared, else 0.
    [[nodiscard]] int exit_status() const {
        if (failed_vectors_ != 0) {
            return 1;
        }
        return passed_vectors_ != 0 ? 0 : 77;
    }

  private:
    /// The most failure lines printed; the counts hold all of them.
    static constexpr std::size_t kMaxFailureLines = 200;

    struct Counts {
        std::size_t passed = 0;
        std::size_t failed = 0;
        std::size_t informational = 0;
        std::map<std::string, std::size_t> skipped;
    };

    [[nodiscard]] std::size_t failed_total() const {
        return std::accumulate(
            checks_.begin(), checks_.end(), std::size_t{0},
            [](std::size_t sum, const auto &entry) { return sum + entry.second.failed; });
    }

    std::map<std::string, Counts> checks_;
    std::map<std::string, std::size_t> notes_;
    std::string name_;
    std::size_t compared_ = 0;
    std::size_t failed_ = 0;
    std::size_t printed_failures_ = 0;
    std::size_t printed_infos_ = 0;
    std::size_t run_ = 0;
    std::size_t passed_vectors_ = 0;
    std::size_t failed_vectors_ = 0;
    std::size_t skipped_vectors_ = 0;
};

} // namespace verify122

#endif // CCSDS122X0B2_MAIN_VERIFY_REPORT_HPP
