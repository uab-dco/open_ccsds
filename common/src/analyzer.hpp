// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef COMMON_ANALYZER_HPP
#define COMMON_ANALYZER_HPP

// Internal: marks a statement as a known false positive of the GCC static analyzer (-fanalyzer).
// Put COMMON_ANALYZER_IGNORE_BEGIN("-Wanalyzer-...") before the statement,
// COMMON_ANALYZER_IGNORE_END after it, and a comment saying why the finding is false. The macros
// are empty for every compiler other than GCC. Not part of the public interface.

#if defined(__GNUC__) && !defined(__clang__)
#define COMMON_ANALYZER_PRAGMA(text) _Pragma(#text)
#define COMMON_ANALYZER_IGNORE_BEGIN(option)                                                       \
    _Pragma("GCC diagnostic push") COMMON_ANALYZER_PRAGMA(GCC diagnostic ignored option)
#define COMMON_ANALYZER_IGNORE_END _Pragma("GCC diagnostic pop")
#else
#define COMMON_ANALYZER_IGNORE_BEGIN(option)
#define COMMON_ANALYZER_IGNORE_END
#endif

#endif // COMMON_ANALYZER_HPP
