// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// The bit plane coder of CCSDS 122.0-B-2 (4.5) written out literally, for the harnesses
// fuzz_bpe_words and fuzz_bpe to compare with the core. It follows the text sentence by sentence
// with plain loops over lists of coefficient numbers, keeps no state between planes (every
// condition that refers to "a more significant bit plane" is evaluated again by looking at those
// planes), builds the words of the whole segment before choosing the code options, finds the first
// appearance of a word length in a gaggle by scanning the stream in order, and reads the tables
// from literal_tables.hpp. It shares no code with the core. Where the text leaves a choice open,
// it follows the same one as the core: it protects against slips of the incremental
// code, not against a misreading of the standard; the independent model is in reference/.
// Test code, not library code.
#ifndef CCSDS122X0B2_FUZZ_LITERAL_BPE_HPP
#define CCSDS122X0B2_FUZZ_LITERAL_BPE_HPP

#include "literal_tables.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace literal122 {

using Coefficients = std::array<std::int64_t, 64>; ///< DC, p0 p1 p2, C0 C1 C2, H00 ... H23
using Shifts = std::array<unsigned, 64>;           ///< BitShift of each coefficient

/// A word or a group of bits of the coded stream: kind 'r' for bits that go out as they are, and
/// 'P' typesb[P], 'C' typesb[Ci], 'H' typesb[Hij], 'D' tranD, 'G' tranG, 'I' tranHi for words that
/// are entropy coded when they have 2 or more bits.
struct Token {
    char kind;
    std::string bits;
};

/// @param[in] x a coefficient.
/// @param[in] b a bit plane.
/// @param[in] shift BitShift of its subband.
/// @return t_b(x) of 4.5.2.
inline int type_of(std::int64_t x, int b, unsigned shift) {
    if (b < static_cast<int>(shift)) {
        return -1;
    }
    const std::int64_t magnitude = x < 0 ? -x : x;
    if (magnitude < (std::int64_t{1} << b)) {
        return 0;
    }
    if (magnitude < (std::int64_t{1} << (b + 1))) {
        return 1;
    }
    return 2;
}

/// @param[in] first the number of the first coefficient.
/// @param[in] count how many, in a row.
/// @return the list of coefficient numbers.
inline std::vector<unsigned> run(unsigned first, unsigned count) {
    std::vector<unsigned> list;
    for (unsigned i = 0; i < count; ++i) {
        list.push_back(first + i);
    }
    return list;
}

inline const std::vector<unsigned> &set_p() {
    static const std::vector<unsigned> list = {1, 2, 3};
    return list;
}
inline const std::vector<unsigned> &set_c(unsigned i) {
    static const std::array<std::vector<unsigned>, 3> lists = {run(4, 4), run(8, 4), run(12, 4)};
    return lists[i];
}
inline const std::vector<unsigned> &set_g(unsigned i) {
    static const std::array<std::vector<unsigned>, 3> lists = {run(16, 16), run(32, 16),
                                                               run(48, 16)};
    return lists[i];
}
inline const std::vector<unsigned> &set_h(unsigned i, unsigned j) {
    static const std::array<std::array<std::vector<unsigned>, 4>, 3> lists = {
        {{{run(16, 4), run(20, 4), run(24, 4), run(28, 4)}},
         {{run(32, 4), run(36, 4), run(40, 4), run(44, 4)}},
         {{run(48, 4), run(52, 4), run(56, 4), run(60, 4)}}}};
    return lists[i][j];
}
inline const std::vector<unsigned> &set_d(unsigned i) {
    static std::array<std::vector<unsigned>, 3> built;
    if (built[i].empty()) {
        built[i] = set_c(i);
        for (const unsigned g : set_g(i)) {
            built[i].push_back(g);
        }
    }
    return built[i];
}
inline const std::vector<unsigned> &set_b() {
    static std::vector<unsigned> list;
    if (list.empty()) {
        for (unsigned i = 0; i < 3; ++i) {
            for (const unsigned d : set_d(i)) {
                list.push_back(d);
            }
        }
    }
    return list;
}

/// The highest bit plane that the harnesses reach: their coefficients are below 2^19.
inline constexpr int kTopPlane = 20;

/// One block seen at a bit plane.
class BlockPlane {
  public:
    /// @param[in] coefficients the 64 coefficients.
    /// @param[in] shifts their BitShift.
    BlockPlane(const Coefficients &coefficients, const Shifts &shifts)
        : coefficients_(coefficients), shifts_(shifts) {}

    /// @param[in] index the coefficient.
    /// @param[in] b the plane.
    /// @return its type.
    [[nodiscard]] int type(unsigned index, int b) const {
        return type_of(coefficients_[index], b, shifts_[index]);
    }

    /// @param[in] list coefficient numbers.
    /// @param[in] b the plane.
    /// @return tmax of the set.
    [[nodiscard]] int tmax(const std::vector<unsigned> &list, int b) const {
        int largest = -1;
        for (const unsigned index : list) {
            largest = std::max(largest, type(index, b));
        }
        return largest;
    }

    /// @param[in] list coefficient numbers.
    /// @param[in] b the plane.
    /// @return typesb: the bits of the coefficients of type 0 or 1, as '0' and '1'.
    [[nodiscard]] std::string types_word(const std::vector<unsigned> &list, int b) const {
        std::string word;
        for (const unsigned index : list) {
            const int t = type(index, b);
            if (t == 0 || t == 1) {
                word.push_back(t == 1 ? '1' : '0');
            }
        }
        return word;
    }

    /// @param[in] list coefficient numbers.
    /// @param[in] b the plane.
    /// @return signsb: the sign of each coefficient of type 1, '1' for negative.
    [[nodiscard]] std::string signs_word(const std::vector<unsigned> &list, int b) const {
        std::string word;
        for (const unsigned index : list) {
            if (type(index, b) == 1) {
                word.push_back(coefficients_[index] < 0 ? '1' : '0');
            }
        }
        return word;
    }

    /// @param[in] types types, in a list.
    /// @return tword: the types that are 0 or 1, as bits.
    [[nodiscard]] static std::string tword(const std::vector<int> &types) {
        std::string word;
        for (const int t : types) {
            if (t == 0 || t == 1) {
                word.push_back(t == 1 ? '1' : '0');
            }
        }
        return word;
    }

    /// @param[in] b the plane.
    /// @return whether tranB was 1 at a more significant plane, found by going down from the top.
    [[nodiscard]] bool tran_b_was_one(int b) const {
        bool one_before = false;
        for (int above = kTopPlane; above > b; --above) {
            const std::string word = one_before ? std::string() : tword({tmax(set_b(), above)});
            if (word == "1") {
                one_before = true;
            }
        }
        return one_before;
    }

    /// tranB of 4.5.3.1.7.
    ///
    /// @param[in] b the plane.
    /// @return "null", "0" or "1".
    [[nodiscard]] std::string tran_b(int b) const {
        if (tran_b_was_one(b)) {
            return "null";
        }
        const std::string word = tword({tmax(set_b(), b)});
        return word.empty() ? "null" : word;
    }

    /// @param[in] i the family.
    /// @param[in] b the plane.
    /// @return whether tmax(Di) was above 0 at a more significant plane.
    [[nodiscard]] bool d_positive_before(unsigned i, int b) const {
        for (int above = kTopPlane; above > b; --above) {
            if (tmax(set_d(i), above) > 0) {
                return true;
            }
        }
        return false;
    }

    /// @param[in] i the family.
    /// @param[in] b the plane.
    /// @return whether tmax(Di) was 1 at a more significant plane.
    [[nodiscard]] bool d_was_one(unsigned i, int b) const {
        for (int above = kTopPlane; above > b; --above) {
            if (tmax(set_d(i), above) == 1) {
                return true;
            }
        }
        return false;
    }

    /// @param[in] i the family.
    /// @param[in] b the plane.
    /// @return whether tmax(Di) is above 0 at the plane or at a more significant one.
    [[nodiscard]] bool d_positive(unsigned i, int b) const {
        for (int above = kTopPlane; above >= b; --above) {
            if (tmax(set_d(i), above) > 0) {
                return true;
            }
        }
        return false;
    }

    /// The words of stage 1, 2 or 3 of the block at a plane, by 4.5.3.1.8.
    ///
    /// @param[in] stage 1 to 3.
    /// @param[in] b the plane.
    /// @return the tokens.
    [[nodiscard]] std::vector<Token> stage(unsigned stage, int b) const {
        std::vector<Token> tokens;
        const auto add = [&tokens](char kind, const std::string &bits) {
            if (bits.empty()) {
                return;
            }
            tokens.push_back(Token{bits.size() >= 2 ? kind : 'r', bits});
        };
        if (stage == 1) {
            add('P', types_word(set_p(), b));
            add('r', signs_word(set_p(), b));
            return tokens;
        }
        const std::string tranb = tran_b(b);
        const int tmax_b = tmax(set_b(), b);
        if (stage == 2) {
            add('r', tranb == "null" ? "" : tranb);
            if (tranb != "0" && tmax_b != -1) {
                std::vector<int> list;
                for (unsigned i = 0; i < 3; ++i) {
                    if (!d_was_one(i, b)) {
                        list.push_back(tmax(set_d(i), b));
                    }
                }
                add('D', tword(list));
            }
            for (unsigned i = 0; i < 3; ++i) {
                if (d_positive(i, b)) {
                    add('C', types_word(set_c(i), b));
                    add('r', signs_word(set_c(i), b));
                }
            }
            return tokens;
        }
        if (tranb == "0" || tmax_b == -1) {
            return tokens;
        }
        std::vector<int> list;
        for (unsigned i = 0; i < 3; ++i) {
            if (d_positive(i, b)) {
                list.push_back(tmax(set_g(i), b));
            }
        }
        add('G', tword(list));
        for (unsigned i = 0; i < 3; ++i) {
            const int g = tmax(set_g(i), b);
            if (g != 0 && g != -1) {
                add('I', tword({tmax(set_h(i, 0), b), tmax(set_h(i, 1), b), tmax(set_h(i, 2), b),
                                tmax(set_h(i, 3), b)}));
            }
        }
        for (unsigned i = 0; i < 3; ++i) {
            const int g = tmax(set_g(i), b);
            for (unsigned j = 0; j < 4; ++j) {
                const int h = tmax(set_h(i, j), b);
                if (g != 0 && g != -1 && h != 0 && h != -1) {
                    add('H', types_word(set_h(i, j), b));
                    add('r', signs_word(set_h(i, j), b));
                }
            }
        }
        return tokens;
    }

    /// Stage 4 of the block at a plane: the bit b of the magnitude of every coefficient of type 2.
    ///
    /// @param[in] b the plane.
    /// @return the bits.
    [[nodiscard]] std::string stage4(int b) const {
        std::string bits;
        for (unsigned index = 1; index < 64; ++index) {
            if (type(index, b) == 2) {
                const std::int64_t magnitude =
                    coefficients_[index] < 0 ? -coefficients_[index] : coefficients_[index];
                bits.push_back(((magnitude >> b) & 1) != 0 ? '1' : '0');
            }
        }
        return bits;
    }

  private:
    Coefficients coefficients_;
    Shifts shifts_;
};

/// Appends the bits of a number to a string.
///
/// @param[in,out] out the string.
/// @param[in] value a number below 2^length.
/// @param[in] length the number of bits.
inline void append_binary(std::string &out, std::int64_t value, unsigned length) {
    for (unsigned i = 0; i < length; ++i) {
        out.push_back(((value >> (length - 1 - i)) & 1) != 0 ? '1' : '0');
    }
}

/// @param[in] value a number below 2^length.
/// @param[in] length the number of bits.
/// @return the bits as text.
inline std::string binary(std::int64_t value, unsigned length) {
    std::string text;
    append_binary(text, value, length);
    return text;
}

/// @param[in] kind a token kind of an entropy coded word.
/// @param[in] bits the word.
/// @return its symbol by tables 4-12 to 4-14, or -1 for the dash.
inline int symbol_of(char kind, const std::string &bits) {
    unsigned value = 0;
    for (const char c : bits) {
        value = value * 2 + (c == '1' ? 1U : 0U);
    }
    int symbol = 0;
    if (bits.size() == 2) {
        symbol = kTable412[value];
    } else if (bits.size() == 3) {
        symbol = kTable413[value][kind == 'D' ? 1 : 0];
    } else {
        symbol = kTable414[value][(kind == 'H' || kind == 'I') ? 1 : 0];
    }
    if (symbol < 0) {
        std::abort(); // an impossible word was produced
    }
    return symbol;
}

/// @param[in] length 2, 3 or 4.
/// @param[in] position the position of the option in the list of the options of that length.
/// @param[in] symbol the symbol.
/// @return the code word of tables 4-15 to 4-17.
inline std::string code_of(std::size_t length, std::size_t position, int symbol) {
    if (length == 2) {
        return std::string(kTable415[static_cast<std::size_t>(symbol)][position]);
    }
    if (length == 3) {
        return std::string(kTable416[static_cast<std::size_t>(symbol)][position]);
    }
    return std::string(kTable417[static_cast<std::size_t>(symbol)][position]);
}

/// @param[in] length 2, 3 or 4.
/// @param[in] position the position of the option.
/// @return the identifier of table 4-18.
inline std::string identifier_of(std::size_t length, std::size_t position) {
    if (length == 2) {
        return std::string(kTable418Length2[position]);
    }
    if (length == 3) {
        return std::string(kTable418Length3[position]);
    }
    return std::string(kTable418Length4[position]);
}

/// The coded bit planes of a segment.
///
/// @param[in] blocks the coefficients of the blocks.
/// @param[in] shifts BitShift of each of the 64 positions.
/// @param[in] depth_ac BitDepthAC.
/// @param[in] dc_q q.
/// @param[in] stop_plane BitPlaneStop.
/// @param[in] stop_stage the stage (1 to 4) of that plane after which coding ends.
/// @param[in] limit the number of bits after which the coded bits are dropped, or 0 for none.
/// @return the bits.
inline std::string encode_planes(const std::vector<Coefficients> &blocks, const Shifts &shifts,
                                 unsigned depth_ac, unsigned dc_q, unsigned stop_plane,
                                 unsigned stop_stage, std::size_t limit) {
    std::string out;
    if (stop_plane >= depth_ac) {
        return out;
    }
    std::vector<unsigned> depth_of_block;
    for (const Coefficients &block : blocks) {
        std::int64_t largest = 0;
        for (unsigned i = 1; i < 64; ++i) {
            largest = std::max<std::int64_t>(largest, block[i] < 0 ? -block[i] : block[i]);
        }
        unsigned d = 0;
        while ((std::int64_t{1} << d) < 1 + largest) {
            ++d;
        }
        depth_of_block.push_back(d);
    }
    const std::size_t gaggles = (blocks.size() + 15) / 16;
    for (int b = static_cast<int>(depth_ac) - 1; b >= 0; --b) {
        const auto plane = static_cast<unsigned>(b);
        if (plane < dc_q && plane >= shifts[0]) { // stage 0: bit b of the two's complement DC
            for (const Coefficients &block : blocks) {
                const std::int64_t floor_part =
                    block[0] >= 0 ? block[0] >> b : -(((-block[0] - 1) >> b) + 1);
                out.push_back((floor_part % 2 != 0) ? '1' : '0');
            }
        }
        // The words of the plane: [stage][block].
        std::array<std::vector<std::vector<Token>>, 4> words;
        for (unsigned stage = 1; stage <= 3; ++stage) {
            for (std::size_t m = 0; m < blocks.size(); ++m) {
                words[stage].push_back(plane < depth_of_block[m]
                                           ? BlockPlane(blocks[m], shifts).stage(stage, b)
                                           : std::vector<Token>{});
            }
        }
        // The option of each gaggle and each word length: the fewest bits, ties to the uncoded
        // option and then to the smallest option.
        std::vector<std::array<std::size_t, 3>> chosen(gaggles);
        for (std::size_t g = 0; g < gaggles; ++g) {
            for (std::size_t length = 2; length <= 4; ++length) {
                const std::size_t options = length;
                std::vector<std::size_t> bits(options, 0);
                for (unsigned stage = 1; stage <= 3; ++stage) {
                    for (std::size_t m = g * 16; m < std::min(blocks.size(), g * 16 + 16); ++m) {
                        for (const Token &token : words[stage][m]) {
                            if (token.kind != 'r' && token.bits.size() == length) {
                                for (std::size_t o = 0; o < options; ++o) {
                                    bits[o] += code_of(length, o, symbol_of(token.kind, token.bits))
                                                   .size();
                                }
                            }
                        }
                    }
                }
                std::size_t best = options - 1; // the uncoded option is the last of each list
                for (std::size_t o = 0; o < options; ++o) {
                    if (bits[o] < bits[best]) {
                        best = o;
                    }
                }
                chosen[g][length - 2] = best;
            }
        }
        std::vector<std::array<bool, 3>> seen(gaggles, std::array<bool, 3>{false, false, false});
        for (unsigned stage = 1; stage <= 3; ++stage) {
            for (std::size_t m = 0; m < blocks.size(); ++m) {
                const std::size_t g = m / 16;
                for (const Token &token : words[stage][m]) {
                    if (token.kind == 'r') {
                        out += token.bits;
                        continue;
                    }
                    const std::size_t length = token.bits.size();
                    if (!seen[g][length - 2]) {
                        out += identifier_of(length, chosen[g][length - 2]);
                        seen[g][length - 2] = true;
                    }
                    out +=
                        code_of(length, chosen[g][length - 2], symbol_of(token.kind, token.bits));
                }
            }
            if (plane == stop_plane && stage == stop_stage) {
                return limit != 0 && out.size() > limit ? out.substr(0, limit) : out;
            }
        }
        for (std::size_t m = 0; m < blocks.size(); ++m) {
            if (plane < depth_of_block[m]) {
                out += BlockPlane(blocks[m], shifts).stage4(b);
            }
        }
        if (plane == stop_plane) {
            break;
        }
    }
    return limit != 0 && out.size() > limit ? out.substr(0, limit) : out;
}

} // namespace literal122

#endif // CCSDS122X0B2_FUZZ_LITERAL_BPE_HPP
