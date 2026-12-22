// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// Reference model of CCSDS 122.0-B-2: the bit plane coding of the AC coefficients (4.5) as literal
// text. For every block and bit plane the types of the coefficients (4.5.2) are recomputed from
// the coefficient values; the words of stages 1 to 3 (4.5.3.1) are formed with the transition
// words defined by "in current or any more significant bit planes" evaluated by looking at those
// bit planes again, one by one; the words of two, three and four bits are mapped to symbols
// (4.5.3.2) and coded with the code option of the gaggle (4.5.3.3); stage 4 is the raw refinement
// bits (4.5.4). Slow on purpose: nothing is remembered from one bit plane to the next.
#ifndef CCSDS122X0B2_FUZZ_REFMODEL_BPE_HPP
#define CCSDS122X0B2_FUZZ_REFMODEL_BPE_HPP

#include "blocks.hpp"
#include "reading_switches.hpp"
#include "tables.hpp"

#include <algorithm>
#include <array>
#include <vector>

namespace testing122::reference {

/// An AC coefficient with the BitShift of its subband (4.1).
struct AcCoef {
    Int value = 0;
    int shift = 0;
};

/// The 63 AC coefficients of a block: parents p_i, children C_i, grandchildren H_ij.
struct AcBlock {
    std::array<AcCoef, 3> parent;
    std::array<std::array<AcCoef, 4>, 3> child;
    std::array<std::array<std::array<AcCoef, 4>, 4>, 3> grand;
};

/// @param[in] b a block.
/// @param[in] shift the BitShift of every subband, in the order of Subband.
/// @return its AC coefficients with their BitShift (table 4-2 gives the subband of each).
inline AcBlock make_ac_block(const Block &b, const std::array<int, 10> &shift) {
    AcBlock a;
    for (Size i = 0; i < 3; ++i) {
        a.parent[i] = {b.parent[i], shift[static_cast<Size>(kParentSubband[i])]};
        for (Size m = 0; m < 4; ++m) {
            a.child[i][m] = {b.child[i][m], shift[static_cast<Size>(kChildSubband[i])]};
            for (Size j = 0; j < 4; ++j) {
                a.grand[i][j][m] = {b.grand[i][j][m], shift[static_cast<Size>(kGrandSubband[i])]};
            }
        }
    }
    return a;
}

/// Equation 13.
///
/// @param[in] b a block.
/// @return BitDepthAC_Block: ceil(log2(1 + max |x|)) over the 63 AC coefficients.
inline int ac_bit_depth_of_block(const Block &b) {
    Int largest = 0;
    for (Size i = 0; i < 3; ++i) {
        largest = std::max(largest, absolute(b.parent[i]));
        for (Size m = 0; m < 4; ++m) {
            largest = std::max(largest, absolute(b.child[i][m]));
            for (Size j = 0; j < 4; ++j) {
                largest = std::max(largest, absolute(b.grand[i][j][m]));
            }
        }
    }
    return ceil_log2(1 + largest);
}

// ---- Sets of coefficients (4.1, 4.5.3.1.1 to 4.5.3.1.3) ----------------------------------------

using CoefSet = std::vector<const AcCoef *>;

/// @param[in] b a block.
/// @return P = {p0, p1, p2}.
inline CoefSet set_parents(const AcBlock &b) { return {&b.parent[0], &b.parent[1], &b.parent[2]}; }

/// @param[in] b a block.
/// @param[in] i the family.
/// @return C_i in the order of table 4-1.
inline CoefSet set_children(const AcBlock &b, Size i) {
    CoefSet s;
    for (const AcCoef &x : b.child[i]) {
        s.push_back(&x);
    }
    return s;
}

/// @param[in] b a block.
/// @param[in] i the family.
/// @param[in] j the group, 0 to 3.
/// @return H_ij in the order of table 4-1.
inline CoefSet set_group(const AcBlock &b, Size i, Size j) {
    CoefSet s;
    for (const AcCoef &x : b.grand[i][j]) {
        s.push_back(&x);
    }
    return s;
}

/// @param[in] b a block.
/// @param[in] i the family.
/// @return G_i, the grandchildren of family i: H_i0, H_i1, H_i2, H_i3.
inline CoefSet set_grandchildren(const AcBlock &b, Size i) {
    CoefSet s;
    for (Size j = 0; j < 4; ++j) {
        const CoefSet h = set_group(b, i, j);
        s.insert(s.end(), h.begin(), h.end());
    }
    return s;
}

/// @param[in] b a block.
/// @param[in] i the family.
/// @return D_i = {C_i, G_i} (4.5.3.1.2).
inline CoefSet set_descendants_of_family(const AcBlock &b, Size i) {
    CoefSet s = set_children(b, i);
    const CoefSet g = set_grandchildren(b, i);
    s.insert(s.end(), g.begin(), g.end());
    return s;
}

/// @param[in] b a block.
/// @return B = {D_0, D_1, D_2} (4.5.3.1.3).
inline CoefSet set_all_descendants(const AcBlock &b) {
    CoefSet s;
    for (Size i = 0; i < 3; ++i) {
        const CoefSet d = set_descendants_of_family(b, i);
        s.insert(s.end(), d.begin(), d.end());
    }
    return s;
}

// ---- Types (4.5.2) ------------------------------------------------------------------------------

/// A bit plane above every bit plane that can hold a bit: "any more significant bit plane" looks
/// up to here. The coefficients are far below 2^40.
inline constexpr int kTopPlane = 40;

/// 4.5.2: the type t_b(x) of an AC coefficient at bit plane b: -1 if b < BitShift of its subband
/// (this takes precedence: the coefficient has no bit at this plane), else 0 if |x| < 2^b, 1 if
/// 2^b <= |x| < 2^(b+1), 2 if 2^(b+1) <= |x|. The text lists -1 last and does not
/// say which wins for a coefficient that is both; the precedence follows "each AC coefficient
/// typically proceeds from type 0 to 1, to 2, to -1".
///
/// @param[in] x the coefficient.
/// @param[in] b the bit plane.
/// @return -1, 0, 1 or 2.
inline int type_at(const AcCoef &x, int b) {
    if (b < x.shift) {
        return -1;
    }
    const Int a = absolute(x.value);
    if (a < pow2(b)) {
        return 0;
    }
    return a < pow2(b + 1) ? 1 : 2;
}

/// @param[in] s a set of coefficients.
/// @param[in] b the bit plane.
/// @return tmax(s) at plane b: the largest type in the set.
inline int tmax(const CoefSet &s, int b) {
    int m = -1;
    for (const AcCoef *x : s) {
        m = std::max(m, type_at(*x, b));
    }
    return m;
}

/// "More significant bit planes" are all those above b up to kTopPlane, including
/// those above the AC bit depth of the block, where every type is 0 (so nothing changes there).
///
/// @param[in] s a set of coefficients.
/// @param[in] b the bit plane.
/// @return whether tmax(s) = 1 at some bit plane more significant than b.
inline bool tmax_was_one_before(const CoefSet &s, int b) {
    for (int b2 = b + 1; b2 <= kTopPlane; ++b2) {
        if (tmax(s, b2) == 1) {
            return true;
        }
    }
    return false;
}

/// @param[in] s a set of coefficients.
/// @param[in] b the bit plane.
/// @return whether tmax(s) > 0 at plane b or at some more significant plane.
inline bool tmax_positive_now_or_before(const CoefSet &s, int b) {
    for (int b2 = b; b2 <= kTopPlane; ++b2) {
        if (tmax(s, b2) > 0) {
            return true;
        }
    }
    return false;
}

// ---- Words (4.5.3.1.4) --------------------------------------------------------------------------

/// types_b[s]: the b-th magnitude bit of each coefficient of the set with type 0 or 1.
///
/// @param[in] s the set, in order.
/// @param[in] b the bit plane.
/// @return the word.
inline Bits types_word(const CoefSet &s, int b) {
    Bits w;
    for (const AcCoef *x : s) {
        const int t = type_at(*x, b);
        if (t == 0 || t == 1) {
            w += magnitude_bit(x->value, b) == 1 ? '1' : '0';
        }
    }
    return w;
}

/// signs_b(s): the sign of each coefficient of the set with type 1, 1 for negative.
///
/// @param[in] s the set, in order.
/// @param[in] b the bit plane.
/// @return the word.
inline Bits signs_word(const CoefSet &s, int b) {
    Bits w;
    for (const AcCoef *x : s) {
        if (type_at(*x, b) == 1) {
            w += x->value < 0 ? '1' : '0';
        }
    }
    return w;
}

/// tword[Lambda]: the type values equal to 0 or 1 of a list of type values, as bits.
///
/// @param[in] types the list.
/// @return the word.
inline Bits type_word(const std::vector<int> &types) {
    Bits w;
    for (const int t : types) {
        if (t == 0 || t == 1) {
            w += t == 1 ? '1' : '0';
        }
    }
    return w;
}

/// The kinds of words, which decide the symbol table (4.5.3.2.3) and whether the word is coded.
enum class WordKind { TypesP, TypesC, TypesH, TranB, TranD, TranG, TranH };

/// A word of stages 1 to 3 with the sign bits that follow it.
struct Word {
    WordKind kind;
    Bits bits;  ///< the types or transition word
    Bits signs; ///< signs_b of the same set, never coded further
};

/// 4.5.3.1.7: tranB at plane b: null if tranB = 1 at a more significant plane (that happens at the
/// highest plane where tmax(B) is 1, so it is null once tmax(B) was 1 before), else tword of
/// tmax(B). Here null is not 0 in the tests "tranB != 0" of 4.5.3.1.8; and with
/// different BitShift values tmax(B) can be 1 again at a lower plane (the first selected
/// coefficient is then type -1), in which case the word is still null, as the definition says.
///
/// @param[in] all_descendants the set B.
/// @param[in] b the bit plane.
/// @return the word: empty (null), "0" or "1".
inline Bits transition_b(const CoefSet &all_descendants, int b) {
    if (tmax_was_one_before(all_descendants, b)) {
        return Bits();
    }
    return type_word({tmax(all_descendants, b)});
}

/// 4.5.3.1.8: the words of the stages 1, 2 and 3 of a block at bit plane b, in the order in which
/// they are written.
///
/// @param[in] blk the AC coefficients of the block.
/// @param[in] b the bit plane.
/// @param[in] switches the reading switches (all_tran_h_first).
/// @return the words of stage 1, stage 2 and stage 3 (index 0, 1, 2).
inline std::array<std::vector<Word>, 3> block_words(const AcBlock &blk, int b,
                                                    const ReadingSwitches &switches) {
    std::array<std::vector<Word>, 3> out;
    // Stage 1 (parents): types_b[P], signs_b[P]. Here the signs word of a set comes
    // right after its types word (so the words are ordered family by family in stages 2 and 3).
    const CoefSet parents = set_parents(blk);
    const Bits parent_types = types_word(parents, b);
    if (!parent_types.empty()) {
        out[0].push_back({WordKind::TypesP, parent_types, signs_word(parents, b)});
    }
    // Stage 2 (children).
    const CoefSet all = set_all_descendants(blk);
    const Bits tran_b = transition_b(all, b);
    if (!tran_b.empty()) {
        out[1].push_back({WordKind::TranB, tran_b, Bits()});
    }
    if (tran_b == "0" || tmax(all, b) == -1) {
        return out; // tranD, the children and the whole of stage 3 are omitted
    }
    std::array<CoefSet, 3> family;
    for (Size i = 0; i < 3; ++i) {
        family[i] = set_descendants_of_family(blk, i);
    }
    std::vector<int> tran_d_types;
    for (Size i = 0; i < 3; ++i) {
        if (!tmax_was_one_before(family[i], b)) {
            tran_d_types.push_back(tmax(family[i], b));
        }
    }
    const Bits tran_d = type_word(tran_d_types);
    if (!tran_d.empty()) {
        out[1].push_back({WordKind::TranD, tran_d, Bits()});
    }
    std::array<bool, 3>
        family_known{}; // tmax(D_i) > 0 in the current or any more significant plane
    for (Size i = 0; i < 3; ++i) {
        family_known[i] = tmax_positive_now_or_before(family[i], b);
        if (family_known[i]) {
            const CoefSet children = set_children(blk, i);
            const Bits t = types_word(children, b);
            if (!t.empty()) {
                out[1].push_back({WordKind::TypesC, t, signs_word(children, b)});
            }
        }
    }
    // Stage 3 (grandchildren).
    std::vector<int> tran_g_types;
    for (Size i = 0; i < 3; ++i) {
        if (family_known[i]) {
            tran_g_types.push_back(tmax(set_grandchildren(blk, i), b));
        }
    }
    const Bits tran_g = type_word(tran_g_types);
    if (!tran_g.empty()) {
        out[2].push_back({WordKind::TranG, tran_g, Bits()});
    }
    std::array<Word, 3> tran_h{};
    std::array<bool, 3> has_tran_h{};
    std::array<std::vector<Word>, 3> group_words;
    for (Size i = 0; i < 3; ++i) {
        const int tg = tmax(set_grandchildren(blk, i), b);
        if (tg == 0 || tg == -1) {
            continue;
        }
        std::vector<int> group_types;
        for (Size j = 0; j < 4; ++j) {
            group_types.push_back(tmax(set_group(blk, i, j), b));
        }
        const Bits th = type_word(group_types);
        if (!th.empty()) {
            tran_h[i] = {WordKind::TranH, th, Bits()};
            has_tran_h[i] = true;
        }
        for (Size j = 0; j < 4; ++j) {
            const int tj = group_types[j];
            if (tj == 0 || tj == -1) {
                continue;
            }
            const CoefSet group = set_group(blk, i, j);
            const Bits t = types_word(group, b);
            if (!t.empty()) {
                group_words[i].push_back({WordKind::TypesH, t, signs_word(group, b)});
            }
        }
    }
    if (switches.all_tran_h_first) {
        for (Size i = 0; i < 3; ++i) {
            if (has_tran_h[i]) {
                out[2].push_back(tran_h[i]);
            }
        }
        for (Size i = 0; i < 3; ++i) {
            out[2].insert(out[2].end(), group_words[i].begin(), group_words[i].end());
        }
    } else {
        for (Size i = 0; i < 3; ++i) {
            if (has_tran_h[i]) {
                out[2].push_back(tran_h[i]);
            }
            out[2].insert(out[2].end(), group_words[i].begin(), group_words[i].end());
        }
    }
    return out;
}

/// 4.5.4: the bits of stage 4 of a block at bit plane b: the b-th magnitude bit of each AC
/// coefficient of type 2, in the order p_i; C_i members; H_ij members (table 4-1 orders).
///
/// @param[in] blk the AC coefficients of the block.
/// @param[in] b the bit plane.
/// @return the bits.
inline Bits stage4_bits(const AcBlock &blk, int b) {
    CoefSet order = set_parents(blk);
    for (Size i = 0; i < 3; ++i) {
        const CoefSet c = set_children(blk, i);
        order.insert(order.end(), c.begin(), c.end());
    }
    for (Size i = 0; i < 3; ++i) {
        for (Size j = 0; j < 4; ++j) {
            const CoefSet h = set_group(blk, i, j);
            order.insert(order.end(), h.begin(), h.end());
        }
    }
    Bits out;
    for (const AcCoef *x : order) {
        if (type_at(*x, b) == 2) {
            out += magnitude_bit(x->value, b) == 1 ? '1' : '0';
        }
    }
    return out;
}

// ---- Entropy coding of the words (4.5.3.2, 4.5.3.3) ---------------------------------------------

/// 4.5.3.2.3: the symbol of a word of two, three or four bits (tables 4-12, 4-13, 4-14).
///
/// @param[in] kind the kind of word, which selects the column of the table.
/// @param[in] bits the word.
/// @return the symbol.
inline int symbol_of(WordKind kind, const Bits &bits) {
    const Size v = word_value(bits);
    int s = -1;
    switch (bits.size()) {
    case 2:
        s = kSymbol2[v];
        break;
    case 3:
        s = kind == WordKind::TranD ? kSymbol3TranD[v] : kSymbol3[v];
        break;
    case 4:
        if (kind == WordKind::TypesC) {
            s = kSymbol4Children[v];
        } else if (kind == WordKind::TypesH || kind == WordKind::TranH) {
            s = kSymbol4Groups[v];
        } else {
            fail("symbol_of: a four-bit word of a kind that cannot have four bits");
        }
        break;
    default:
        fail("symbol_of: word of a length that is not coded");
    }
    if (s < 0) {
        fail("symbol_of: an impossible word value (table 4-11)");
    }
    return s;
}

/// 4.5.3.3.4, 4.5.3.3.5: the code option for the words of one length in a gaggle: the one that
/// minimizes the encoded length; the uncoded option if it is among the best, else the smallest.
///
/// @param[in] length 2, 3 or 4.
/// @param[in] symbols the symbols of all the words of that length in the gaggle (stages 1 to 3).
/// @return the option, 0 to option_count(length) - 1.
inline int choose_word_option(int length, const std::vector<int> &symbols) {
    const int uncoded = option_count(length) - 1;
    auto cost = [&](int option) {
        Size total = 0;
        for (const int s : symbols) {
            total += codeword(length, option, s).size();
        }
        return total;
    };
    int best = uncoded;
    Size best_cost = cost(uncoded);
    for (int option = 0; option < uncoded; ++option) {
        if (cost(option) < best_cost) {
            best = option;
            best_cost = cost(option);
        }
    }
    return best;
}

/// @param[in] w a word.
/// @return whether it is replaced by a codeword: every word of two bits or more except tranB.
inline bool is_entropy_coded(const Word &w) {
    return w.bits.size() >= 2 && w.kind != WordKind::TranB;
}

/// 4.5: the coded bit plane b of all the blocks of a segment, stage by stage.
///
/// @param[in] blocks the AC coefficients of the S blocks.
/// @param[in] ac_depth BitDepthAC_Block of every block.
/// @param[in] dc the DC coefficients of the S blocks.
/// @param[in] b the bit plane.
/// @param[in] q the DC quantization factor of equation 15.
/// @param[in] dc_shift BitShift(LL3).
/// @param[in] switches the reading switches.
/// @return the bits of the stages 0 to 4 (index 0 to 4).
inline std::array<Bits, 5> encode_plane(const std::vector<AcBlock> &blocks,
                                        const std::vector<int> &ac_depth,
                                        const std::vector<Int> &dc, int b, int q, int dc_shift,
                                        const ReadingSwitches &switches) {
    std::array<Bits, 5> out;
    const Size count = blocks.size();
    // Stage 0 (4.5.2): bit b of the two's-complement DC coefficient, when dc_shift <= b < q.
    // Here it exists only at the planes b <= BitDepthAC - 1 that are coded at all; the
    // DC bits above them are those of 4.3.3, and the bit of a block whose AC depth is at most b is
    // still written (the DC bits are not "nothing to code", 4.5.1).
    if (b >= dc_shift && b < q) {
        for (Size m = 0; m < count; ++m) {
            out[0] += twos_bit(dc[m], b) == 1 ? '1' : '0';
        }
    }
    // Words of the stages 1 to 3 of every active block.
    std::vector<std::array<std::vector<Word>, 3>> words(count);
    std::vector<bool> active(count);
    for (Size m = 0; m < count; ++m) {
        active[m] = !switches.skip_exhausted_blocks || b < ac_depth[m];
        if (active[m]) {
            words[m] = block_words(blocks[m], b, switches);
        }
    }
    // Code option of each gaggle (16 blocks) for each word length, over its words of all stages.
    // One option per gaggle, bit plane and word length, chosen over the words of
    // the stages 1 to 3 together (4.5.3.3.4: "over all of the words in the gaggle").
    const Size gaggles = (count + 15) / 16;
    std::vector<std::array<int, 5>> option(gaggles);
    for (Size g = 0; g < gaggles; ++g) {
        for (int length = 2; length <= 4; ++length) {
            std::vector<int> symbols;
            for (Size m = g * 16; m < std::min(count, g * 16 + 16); ++m) {
                for (const auto &stage : words[m]) {
                    for (const Word &w : stage) {
                        if (is_entropy_coded(w) && static_cast<int>(w.bits.size()) == length) {
                            symbols.push_back(symbol_of(w.kind, w.bits));
                        }
                    }
                }
            }
            option[g][static_cast<Size>(length)] =
                symbols.empty() ? -1 : choose_word_option(length, symbols);
        }
    }
    // Emission, in the order of figure 4-10; the option ID goes before the first codeword of that
    // length of the gaggle (4.5.3.3.6).
    std::vector<std::array<bool, 5>> id_written(gaggles);
    for (Size stage = 1; stage <= 3; ++stage) {
        for (Size m = 0; m < count; ++m) {
            const Size g = m / 16;
            for (const Word &w : words[m][stage - 1]) {
                if (!is_entropy_coded(w)) {
                    out[stage] += w.bits;
                } else {
                    const int length = static_cast<int>(w.bits.size());
                    const Size l = static_cast<Size>(length);
                    const int opt = option[g][l];
                    if (!id_written[g][l]) {
                        out[stage] += word_option_id(length, opt);
                        id_written[g][l] = true;
                    }
                    if (opt == option_count(length) - 1 && !switches.uncoded_writes_symbol) {
                        out[stage] += w.bits;
                    } else {
                        out[stage] += codeword(length, opt, symbol_of(w.kind, w.bits));
                    }
                }
                out[stage] += w.signs;
            }
        }
    }
    for (Size m = 0; m < count; ++m) {
        if (active[m]) {
            out[4] += stage4_bits(blocks[m], b);
        }
    }
    return out;
}

} // namespace testing122::reference

#endif // CCSDS122X0B2_FUZZ_REFMODEL_BPE_HPP
