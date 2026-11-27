// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Text and ordered containers of the test code, made so that MemorySanitizer sees every write to
// them. The C++ standard library of the toolchain image and the libFuzzer runtime are not
// instrumented, and MemorySanitizer reports memory that such code wrote as uninitialized:
//   - std::set and std::map link their nodes inside libstdc++
//     (std::_Rb_tree_insert_and_rebalance);
//   - libFuzzer holds its own copies of templates over std::string, and in the linked program
//     they replace the instrumented copies of the harness;
//   - in the other direction, an instrumented copy of a member of std::string that a harness
//     holds is also the one that libFuzzer and libstdc++ run on their own strings, and then it
//     reads memory that they wrote.
// A string type with its own character traits is a type that neither of them has, so all of its
// code is compiled in the harness, and the sorted vectors below take the place of std::set and
// std::map. Test code, not library code.
#ifndef CCSDS123X0B2_FUZZ_TEST_TEXT_HPP
#define CCSDS123X0B2_FUZZ_TEST_TEXT_HPP

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace testing123 {

/// std::char_traits<char> under another name, which makes String a type of its own. Not an
/// allocator of its own: GCC -fanalyzer (14.2) wrongly reports the copy of such an empty
/// allocator as a use of an uninitialized value, in a finding that no pragma can waive.
struct TextTraits : std::char_traits<char> {};

/// std::string for the test code.
using String = std::basic_string<char, TextTraits>;

/// A set of strings, kept as a sorted vector.
class StringSet {
  public:
    /// @param[in] value any string.
    /// @return whether the value was added, that is, it was not in the set.
    bool insert(const String &value) {
        const auto at = std::ranges::lower_bound(values_, value);
        if (at != values_.end() && *at == value) {
            return false;
        }
        values_.insert(at, value);
        return true;
    }
    /// @param[in] value any string.
    /// @return whether the value is in the set.
    [[nodiscard]] bool contains(const String &value) const {
        return std::ranges::binary_search(values_, value);
    }
    /// @return the number of strings.
    [[nodiscard]] std::size_t size() const { return values_.size(); }
    /// @return the first string, in increasing order.
    [[nodiscard]] auto begin() const { return values_.begin(); }
    /// @return the end of the strings.
    [[nodiscard]] auto end() const { return values_.end(); }
    /// @return whether two sets hold the same strings.
    bool operator==(const StringSet &) const = default;

  private:
    std::vector<String> values_;
};

/// A map from strings to strings, kept as a vector sorted by key.
class StringMap {
  public:
    using Entry = std::pair<String, String>;

    /// @param[in] key any string.
    /// @param[in] value any string.
    /// @return whether the entry was added, that is, the key was not in the map.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the usual order of a map entry
    bool insert(const String &key, const String &value) {
        const auto at = std::ranges::lower_bound(entries_, key, {}, &Entry::first);
        if (at != entries_.end() && at->first == key) {
            return false;
        }
        entries_.insert(at, Entry{key, value});
        return true;
    }
    /// @param[in] key any string.
    /// @return the entry of the key, or a null pointer if there is none. Valid until the next
    /// insert.
    [[nodiscard]] const Entry *find(const String &key) const {
        const auto at = std::ranges::lower_bound(entries_, key, {}, &Entry::first);
        return at != entries_.end() && at->first == key ? &*at : nullptr;
    }
    /// @return the first entry, in increasing order of the keys.
    [[nodiscard]] auto begin() const { return entries_.begin(); }
    /// @return the end of the entries.
    [[nodiscard]] auto end() const { return entries_.end(); }

  private:
    std::vector<Entry> entries_;
};

} // namespace testing123

#endif // CCSDS123X0B2_FUZZ_TEST_TEXT_HPP
