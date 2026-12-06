// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The counts of a verification run over the reference tables (main/verify_tables.cpp). Every
// comparison belongs to a named check and, for failures, to a group (for instance "omega 9"), so
// that the report can say where the differences are. Tool code: the STL is used freely.
// Tool code: plain loops read more clearly than the algorithms that cppcheck suggests.
// cppcheck-suppress-file useStlAlgorithm
#ifndef CCSDS122X1B1_MAIN_VERIFY_TABLES_REPORT_HPP
#define CCSDS122X1B1_MAIN_VERIFY_TABLES_REPORT_HPP

#include <cstddef>
#include <cstdio>
#include <map>
#include <string>

namespace verify122 {

/// The results of a run: per check, the comparisons that passed, the ones that failed (by group)
/// and the ones that were not made (by reason), plus remarks with their number of occurrences.
class Report {
  public:
    /// @param[in] check the name of the check.
    void pass(const std::string &check) { ++checks_[check].passed; }

    /// A comparison that failed. The first lines of each check are printed at once.
    ///
    /// @param[in] check the name of the check.
    /// @param[in] group where it failed (for instance "omega 9"), for the counts.
    /// @param[in] why what differs.
    void fail(const std::string &check, const std::string &group, const std::string &why) {
        Counts &counts = checks_[check];
        ++counts.failed;
        ++counts.failed_by_group[group];
        if (counts.printed < kMaxPrinted) {
            ++counts.printed;
            static_cast<void>(
                std::printf("FAIL %s [%s]: %s\n", check.c_str(), group.c_str(), why.c_str()));
        }
    }

    /// A comparison that was not made.
    ///
    /// @param[in] check the name of the check.
    /// @param[in] reason why it was not made.
    /// @param[in] count how many comparisons it stands for.
    void skip(const std::string &check, const std::string &reason, std::size_t count = 1) {
        checks_[check].skipped[reason] += count;
    }

    /// Counts a remark, to be listed with its number of occurrences.
    ///
    /// @param[in] text the remark.
    void note(const std::string &text) { ++notes_[text]; }

    /// @return the number of comparisons that passed.
    [[nodiscard]] std::size_t passed() const {
        std::size_t total = 0;
        for (const auto &entry : checks_) {
            total += entry.second.passed;
        }
        return total;
    }

    /// @return the number of comparisons that failed.
    [[nodiscard]] std::size_t failed() const {
        std::size_t total = 0;
        for (const auto &entry : checks_) {
            total += entry.second.failed;
        }
        return total;
    }

    /// @return the number of comparisons that were not made.
    [[nodiscard]] std::size_t skipped() const {
        std::size_t total = 0;
        for (const auto &entry : checks_) {
            for (const auto &reason : entry.second.skipped) {
                total += reason.second;
            }
        }
        return total;
    }

    /// Prints the counts per check, the groups of the failures, the reasons of the skipped
    /// comparisons, the remarks and the totals.
    void print() const {
        for (const auto &[name, counts] : checks_) {
            std::size_t skipped_count = 0;
            for (const auto &reason : counts.skipped) {
                skipped_count += reason.second;
            }
            static_cast<void>(std::printf("   check %s: passed %zu, failed %zu, skipped %zu\n",
                                          name.c_str(), counts.passed, counts.failed,
                                          skipped_count));
            for (const auto &[group, count] : counts.failed_by_group) {
                static_cast<void>(std::printf("      failed %zu in %s\n", count, group.c_str()));
            }
            for (const auto &[reason, count] : counts.skipped) {
                static_cast<void>(std::printf("      skipped %zu: %s\n", count, reason.c_str()));
            }
        }
        for (const auto &[text, count] : notes_) {
            static_cast<void>(std::printf("   note (%zu): %s\n", count, text.c_str()));
        }
        static_cast<void>(std::printf("== verify_tables: passed %zu, failed %zu, skipped %zu\n",
                                      passed(), failed(), skipped()));
    }

  private:
    /// The most failure lines printed for one check; the counts hold all of them.
    static constexpr std::size_t kMaxPrinted = 8;

    struct Counts {
        std::size_t passed = 0;
        std::size_t failed = 0;
        std::size_t printed = 0;
        std::map<std::string, std::size_t> failed_by_group;
        std::map<std::string, std::size_t> skipped;
    };

    std::map<std::string, Counts> checks_;
    std::map<std::string, std::size_t> notes_;
};

} // namespace verify122

#endif // CCSDS122X1B1_MAIN_VERIFY_TABLES_REPORT_HPP
