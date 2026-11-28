// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Between the vectors of the input formats (one element per bit) and the words of the core
// (core/bit_vector.hpp). One bit at a time. Test code, not library code.
#ifndef CCSDS124X0B1_FUZZ_CORE_VECTORS_HPP
#define CCSDS124X0B1_FUZZ_CORE_VECTORS_HPP

#include <ccsds124x0b1/core/bit_vector.hpp>

#include "format_vector.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace testing124 {

using Words = std::vector<std::uint32_t>;

/// @param[in] vector F bits, F at least 1.
/// @return the words of the core, with zeros above bit F-1.
[[nodiscard]] inline Words to_words(const inputfmt::vector_spec::Bits &vector) {
    Words words((vector.size() + 31) / 32, 0U);
    for (std::size_t i = 0; i < vector.size(); ++i) {
        if (vector[i]) {
            words[i / 32] |= std::uint32_t{1} << (i % 32);
        }
    }
    return words;
}

/// @param[in] words words of the core.
/// @param[in] length F, at most 32 * words.size().
/// @return the F bits; aborts if a bit above bit F-1 is set or the number of words is wrong.
[[nodiscard]] inline inputfmt::vector_spec::Bits from_words(const Words &words,
                                                            std::size_t length) {
    require(words.size() == (length + 31) / 32);
    inputfmt::vector_spec::Bits vector(length);
    for (std::size_t i = 0; i < words.size() * 32; ++i) {
        const bool bit = ((words[i / 32] >> (i % 32)) & 1U) != 0;
        if (i < length) {
            vector[i] = bit;
        } else {
            require(!bit);
        }
    }
    return vector;
}

/// @param[in] words words; they must outlive the view.
/// @return a view of them.
[[nodiscard]] inline ccsds124::VectorView view(Words &words) {
    return {words.data(), words.size()};
}

/// @param[in] words words; they must outlive the view.
/// @return a view of them, only to be read.
[[nodiscard]] inline ccsds124::ConstVectorView view(const Words &words) {
    return {words.data(), words.size()};
}

} // namespace testing124

#endif // CCSDS124X0B1_FUZZ_CORE_VECTORS_HPP
