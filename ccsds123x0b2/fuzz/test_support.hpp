// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Small pieces shared by the harnesses of ccsds123x0b2. Test code, not library code.
#ifndef CCSDS123X0B2_FUZZ_TEST_SUPPORT_HPP
#define CCSDS123X0B2_FUZZ_TEST_SUPPORT_HPP

#include <cstdio>
#include <cstdlib>
#include <source_location>

namespace testing123 {

/// A property of a harness. Aborts, saying where, when it does not hold.
///
/// @param[in] holds whether the property holds.
/// @param[in] where the place of the call.
inline void require(bool holds, std::source_location where = std::source_location::current()) {
    if (!holds) {
        static_cast<void>(std::fprintf(stderr, "property violated at %s:%u\n", where.file_name(),
                                       static_cast<unsigned>(where.line())));
        std::abort();
    }
}

} // namespace testing123

#endif // CCSDS123X0B2_FUZZ_TEST_SUPPORT_HPP
