// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Reference model of the CCSDS 124.0-B-1 compressor, written from the Blue Book alone, to be
// compared with the library. Test code, not library code. It is meant to be
// obviously equal to the book: one function per definition or equation, tagged with its clause,
// plain containers, the whole history indexed by t, no optimization, and no equation merged with
// another or rearranged. Where the text can be read in more than one way, the interpretation
// taken is noted at the code that takes it.
//
// Two kinds of binary vector:
//   Vector  of fixed length: element i is bit i of 1.6.1, so bit N-1 is transmitted first.
//   Text    of variable length, as the book writes constants: '0' and '1', first transmitted
//           first. Concatenation (1.6.1) is +, and the empty vector is "".
//
// Equation (4), AND, is used by none of equations (6) to (22) and is not here.
#ifndef CCSDS124X0B1_FUZZ_REFERENCE_MODEL_HPP
#define CCSDS124X0B1_FUZZ_REFERENCE_MODEL_HPP

#include "format_encoder.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ccsds124ref {

using Vector = std::vector<bool>;
using Text = std::string;
/// The vectors of one name for every time index so far: element t is the one of time t.
using History = std::vector<Vector>;

/// @param[in] t a time index, 0 or more.
/// @return it as a container index.
[[nodiscard]] inline std::size_t index(int t) { return static_cast<std::size_t>(t); }

// 1.6.1: notation
// ------------------------------------------------------------------------------------------------

/// 1.6.1: the boldface zero.
///
/// @param[in] n a length.
/// @return n bits, all '0'.
[[nodiscard]] inline Vector zero_vector(std::size_t n) {
    Vector zero(n, false);
    return zero;
}

/// 1.6.1, equation (1): the left bit-shift {a[N-2], a[N-3], ..., a[1], a[0], 0}.
///
/// @param[in] a a vector of N bits, N at least 1.
/// @return the shifted vector, N bits.
[[nodiscard]] inline Vector left_shift(const Vector &a) {
    const std::size_t n = a.size();
    Vector c(n, false);
    for (std::size_t i = 1; i < n; ++i) {
        c[i] = a[i - 1];
    }
    c[0] = false;
    return c;
}

/// 1.6.1: the bit-wise inverse, ~a.
///
/// @param[in] a a vector.
/// @return its inverse.
[[nodiscard]] inline Vector inverse(const Vector &a) {
    Vector c(a.size(), false);
    for (std::size_t i = 0; i < a.size(); ++i) {
        c[i] = !a[i];
    }
    return c;
}

/// 1.6.1: <a>, the order of the bits reversed.
///
/// @param[in] a a vector.
/// @return the reversed vector.
[[nodiscard]] inline Vector reversed(const Vector &a) {
    const std::size_t n = a.size();
    Vector c(n, false);
    for (std::size_t i = 0; i < n; ++i) {
        c[i] = a[n - 1 - i];
    }
    return c;
}

/// 1.6.1, equation (2): a OR b.
///
/// @param[in] a a vector.
/// @param[in] b a vector of the same length.
/// @return the disjunction.
[[nodiscard]] inline Vector vector_or(const Vector &a, const Vector &b) {
    inputfmt::require(a.size() == b.size());
    Vector c(a.size(), false);
    for (std::size_t i = 0; i < a.size(); ++i) {
        c[i] = !(!a[i] && !b[i]); // 0 only if a_i = b_i = 0
    }
    return c;
}

/// 1.6.1, equation (3): a XOR b.
///
/// @param[in] a a vector.
/// @param[in] b a vector of the same length.
/// @return the exclusive or.
[[nodiscard]] inline Vector vector_xor(const Vector &a, const Vector &b) {
    inputfmt::require(a.size() == b.size());
    Vector c(a.size(), false);
    for (std::size_t i = 0; i < a.size(); ++i) {
        c[i] = a[i] != b[i];
    }
    return c;
}

/// 1.6.1: whether a vector of fixed length is the boldface zero.
///
/// @param[in] a a vector.
/// @return whether it has no '1'.
[[nodiscard]] inline bool is_zero(const Vector &a) { return a == zero_vector(a.size()); }

/// 1.6.1: whether a vector of variable length consists of '0' bits only.
///
/// @param[in] a a vector, possibly empty.
/// @return whether it has no '1'.
[[nodiscard]] inline bool is_zero(const Text &a) { return a.find('1') == Text::npos; }

/// 1.6.1: a vector as it is transmitted, bit N-1 first (figure 1-1).
///
/// @param[in] a a vector.
/// @return its bits.
[[nodiscard]] inline Text transmitted(const Vector &a) { return inputfmt::vector_spec::to_text(a); }

/// 1.6.1: BIT_K(X), the K-bit unsigned binary representation; the MSB is transmitted first.
///
/// @param[in] k the number of bits, at most 63.
/// @param[in] x a value of at most 2^K - 1.
/// @return the K bits.
[[nodiscard]] inline Text bit_k(unsigned k, std::uint64_t x) {
    inputfmt::require(k <= 63 && x < (std::uint64_t{1} << k));
    Text bits;
    for (unsigned i = k; i != 0; --i) {
        bits += ((x >> (i - 1)) & 1U) != 0 ? '1' : '0';
    }
    return bits;
}

// 5.2: basic encoding functions
// ------------------------------------------------------------------------------------------------

/// 5.2.2, equation (9), with the floor of equation (5): floor(log2(x) + 1), the largest integer
/// n with n <= log2(x) + 1, that is, with 2^(n-1) <= x.
///
/// @param[in] x a value, 1 to 2^16.
/// @return n.
[[nodiscard]] inline unsigned floor_log2_plus_1(std::uint32_t x) {
    inputfmt::require(x >= 1 && x <= (1U << 16U));
    unsigned n = 1;                                       // 2^0 <= x holds
    while ((std::uint64_t{1} << n) <= std::uint64_t{x}) { // does 2^((n+1)-1) <= x hold?
        ++n;
    }
    return n;
}

/// 5.2.2, table 5-1 and equation (9): COUNT(A).
///
/// @param[in] a an integer, 1 to 2^16 - 1.
/// @return the code of A.
[[nodiscard]] inline Text count(std::uint32_t a) {
    inputfmt::require(a >= 1 && a <= 65535);
    if (a == 1) {
        return Text("0");
    }
    if (a >= 2 && a <= 33) {
        return Text("110") + bit_k(5, a - 2);
    }
    const unsigned e = 2 * floor_log2_plus_1(a - 2) - 6; // equation (9)
    return Text("111") + bit_k(e, a - 2);
}

/// 5.2.3 and 5.2.4: the positions of the '1' bits, starting from the MSB: element i is the
/// position of the i-th one, g_i of 5.2.4. The number of elements is H(a) of 1.6.1.
///
/// @param[in] a a vector.
/// @return g_0 to g_{H(a)-1}, in decreasing order.
[[nodiscard]] inline std::vector<std::size_t> ones_from_msb(const Vector &a) {
    std::vector<std::size_t> g;
    for (std::size_t position = a.size(); position != 0; --position) {
        if (a[position - 1]) {
            g.push_back(position - 1);
        }
    }
    return g;
}

/// 5.2.3, equation (10): RLE(a) = COUNT(C_0) || ... || COUNT(C_{H(a)-1}) || '10', where C_i is
/// one more than the number of consecutive '0' bits preceding the i-th '1' bit, starting at the
/// MSB and decreasing.
///
/// @param[in] a a vector of at most 2^16 - 1 bits.
/// @return its run-length encoding.
[[nodiscard]] inline Text rle(const Vector &a) {
    const std::vector<std::size_t> g = ones_from_msb(a);
    Text out;
    for (const std::size_t one : g) {
        // The zeros that precede it lie towards the MSB, up to another one or the start.
        std::uint32_t zeros = 0;
        for (std::size_t position = one + 1; position < a.size() && !a[position]; ++position) {
            ++zeros;
        }
        const std::uint32_t c_i = zeros + 1;
        out += count(c_i);
    }
    out += "10";
    return out;
}

/// 5.2.4, equation (11): BE(a, b) = a[g_{H(b)-1}] || ... || a[g_0] (the lowest position is
/// transmitted first).
///
/// @param[in] a a vector.
/// @param[in] b a vector of the same length.
/// @return the H(b) extracted bits.
[[nodiscard]] inline Text bit_extraction(const Vector &a, const Vector &b) {
    inputfmt::require(a.size() == b.size());
    const std::vector<std::size_t> g = ones_from_msb(b);
    Text out;
    for (std::size_t i = g.size(); i != 0; --i) {
        out += a[g[i - 1]] ? '1' : '0';
    }
    return out;
}

// 3: inputs and parameters
// ------------------------------------------------------------------------------------------------

/// 3.2: the input vector length.
///
/// @param[in] f F.
/// @return whether 1 <= F <= 2^16 - 1.
[[nodiscard]] inline bool length_in_range(std::uint64_t f) { return f >= 1 && f <= 65535; }

/// 3.3.2: whether the parameters of a time index are what the clause requires. The flags
/// are one bit each by their type, and p_t is free.
///
/// @param[in] t the time index.
/// @param[in] params R_t, p_t, f_t and r_t.
/// @return whether a), c) and d) hold.
[[nodiscard]] inline bool parameters_in_range(int t, const inputfmt::encoder::Params &params) {
    if (params.robustness > 7) { // a)
        return false;
    }
    const int robustness = static_cast<int>(params.robustness);
    if (t <= robustness && !params.send_mask) { // c)
        return false;
    }
    if (t <= robustness && !params.uncompressed) { // d)
        return false;
    }
    return true;
}

// 4.2: mask update
// ------------------------------------------------------------------------------------------------

/// 4.2.1, equation (6): the build vector.
///
/// @param[in] t the time index, 0 or more.
/// @param[in] input I_0 to I_t at least.
/// @param[in] build B_0 to B_{t-1} at least.
/// @param[in] p_t the new mask flag of time t.
/// @return B_t.
[[nodiscard]] inline Vector build_vector(int t, const History &input, const History &build,
                                         bool p_t) {
    if (t > 0 && !p_t) {
        return vector_or(vector_xor(input[index(t)], input[index(t - 1)]), build[index(t - 1)]);
    }
    return zero_vector(input[index(t)].size());
}

/// 4.2.2, equation (7) and its note: the mask vector.
///
/// @param[in] t the time index, 0 or more.
/// @param[in] initial_mask M_0 (3.3.1).
/// @param[in] input I_0 to I_t at least.
/// @param[in] build B_0 to B_{t-1} at least.
/// @param[in] mask M_0 to M_{t-1} at least.
/// @param[in] p_t the new mask flag of time t.
/// @return M_t.
[[nodiscard]] inline Vector mask_vector(int t, const Vector &initial_mask, const History &input,
                                        const History &build, const History &mask, bool p_t) {
    if (t == 0) {
        return initial_mask;
    }
    if (!p_t) {
        return vector_or(vector_xor(input[index(t)], input[index(t - 1)]), mask[index(t - 1)]);
    }
    return vector_or(vector_xor(input[index(t)], input[index(t - 1)]), build[index(t - 1)]);
}

/// 4.2.3, equation (8): the change vector.
///
/// @param[in] t the time index, 0 or more.
/// @param[in] mask M_0 to M_t at least.
/// @return D_t.
[[nodiscard]] inline Vector change_vector(int t, const History &mask) {
    if (t > 0) {
        return vector_xor(mask[index(t)], mask[index(t - 1)]);
    }
    return zero_vector(mask[index(t)].size());
}

// 5.3.2: intermediate calculations
// ------------------------------------------------------------------------------------------------

/// 5.3.2.1, equation (13).
///
/// @param[in] f_t the send mask flag.
/// @param[in] r_t the uncompressed flag.
/// @return the bit d_t.
[[nodiscard]] inline bool d_bit(bool f_t, bool r_t) { return !f_t && !r_t; }

/// 5.3.2.2: whether D_t' = 0 for every t' in {t-R_t-1, t-R_t-2, ..., t-R_t-C}.
///
/// @param[in] t the time index.
/// @param[in] robustness R_t.
/// @param[in] c a candidate for C_t, 0 or more, with t - R_t - c at least 0; 0 means no t'.
/// @param[in] change D_0 to D_t at least.
/// @return whether all of them are zero.
[[nodiscard]] inline bool no_changes(int t, int robustness, int c, const History &change) {
    for (int k = 1; k <= c; ++k) {
        const int t_prime = t - robustness - k;
        if (!is_zero(change[index(t_prime)])) {
            return false;
        }
    }
    return true;
}

/// 5.3.2.2: C_t, the maximum integer with C_t <= min(t, 15) - R_t for which the changes above
/// are all zero.
///
/// @param[in] t the time index, above R_t.
/// @param[in] robustness R_t, 0 to 7.
/// @param[in] change D_0 to D_t at least.
/// @return C_t.
[[nodiscard]] inline int c_count(int t, int robustness, const History &change) {
    int c = std::min(t, 15) - robustness;
    inputfmt::require(c >= 0);
    while (!no_changes(t, robustness, c, change)) { // c = 0 always passes
        --c;
    }
    return c;
}

/// 5.3.2.2, equation (14): the effective robustness level.
///
/// @param[in] t the time index.
/// @param[in] robustness R_t, 0 to 7.
/// @param[in] change D_0 to D_t at least.
/// @return V_t, 0 to 15.
[[nodiscard]] inline int effective_robustness(int t, int robustness, const History &change) {
    if (t - robustness <= 0) {
        return robustness;
    }
    return robustness + c_count(t, robustness, change);
}

// 5.3.3.1: h_t
// ------------------------------------------------------------------------------------------------

/// The OR of the change vectors of a range of time indices, as written in equation (16).
///
/// @param[in] first the first time index of the range.
/// @param[in] last its last one; below `first`, the range is empty and the result zero.
/// @param[in] length F.
/// @param[in] change D_0 to D_last at least.
/// @return D_first OR ... OR D_last.
[[nodiscard]] inline Vector or_of_changes(int first, int last, std::size_t length,
                                          const History &change) {
    Vector result = zero_vector(length);
    for (int i = first; i <= last; ++i) {
        result = vector_or(result, change[index(i)]);
    }
    return result;
}

/// 5.3.3.1, equation (16); the first case that applies is taken.
///
/// @param[in] t the time index.
/// @param[in] robustness R_t, 0 to 7.
/// @param[in] change D_0 to D_t.
/// @return X_t.
[[nodiscard]] inline Vector x_vector(int t, int robustness, const History &change) {
    const std::size_t length = change[index(t)].size();
    if (robustness == 0) {
        return reversed(change[index(t)]);
    }
    if (t - robustness <= 0) {
        return reversed(or_of_changes(1, t, length, change));
    }
    return reversed(or_of_changes(t - robustness, t, length, change));
}

/// 5.3.3.1, equation (17).
///
/// @param[in] mask_t M_t.
/// @param[in] x X_t.
/// @return y_t, H(X_t) bits.
[[nodiscard]] inline Text y_vector(const Vector &mask_t, const Vector &x) {
    return bit_extraction(reversed(inverse(mask_t)), x);
}

/// 5.3.3.1, equation (18).
///
/// @param[in] v V_t.
/// @param[in] x X_t.
/// @param[in] y y_t.
/// @return e_t: "", "0" or "1".
[[nodiscard]] inline Text e_vector(int v, const Vector &x, const Text &y) {
    if (v == 0 || is_zero(x)) {
        return Text();
    }
    // cppcheck-suppress knownConditionTrueFalse ; the cases are written as equation (18) has them
    if (is_zero(y) && v > 0 && !is_zero(x)) {
        return Text("0");
    }
    return Text("1");
}

/// 5.3.3.1, equation (19).
///
/// @param[in] v V_t.
/// @param[in] x X_t.
/// @param[in] y y_t.
/// @return k_t: "" or y_t.
[[nodiscard]] inline Text k_vector(int v, const Vector &x, const Text &y) {
    if (v == 0 || is_zero(x) || is_zero(y)) {
        return Text();
    }
    return y;
}

/// 5.3.3.1, equation (20): whether p_i is set to one more than once for i in {max(0, t-V_t), ...,
/// t}.
///
/// @param[in] t the time index.
/// @param[in] v V_t.
/// @param[in] p p_0 to p_t at least.
/// @return whether two or more of those flags are one.
[[nodiscard]] inline bool new_mask_more_than_once(int t, int v, const std::vector<bool> &p) {
    int times = 0;
    for (int i = std::max(0, t - v); i <= t; ++i) {
        if (p[index(i)]) {
            ++times;
        }
    }
    return times > 1;
}

/// 5.3.3.1, equation (20).
///
/// @param[in] k k_t.
/// @param[in] t the time index.
/// @param[in] v V_t.
/// @param[in] p p_0 to p_t at least.
/// @return c_t: "", "0" or "1".
[[nodiscard]] inline Text c_vector(const Text &k, int t, int v, const std::vector<bool> &p) {
    if (k.empty()) {
        return Text();
    }
    // cppcheck-suppress knownConditionTrueFalse ; the cases are written as equation (20) has them
    if (!k.empty() && !new_mask_more_than_once(t, v, p)) {
        return Text("0");
    }
    return Text("1");
}

/// 5.3.3.1, equation (15): h_t = RLE(X_t) || BIT_4(V_t) || e_t || k_t || c_t || d_t.
///
/// @param[in] x X_t.
/// @param[in] v V_t, 0 to 15.
/// @param[in] e e_t.
/// @param[in] k k_t.
/// @param[in] c c_t.
/// @param[in] d d_t.
/// @return h_t.
[[nodiscard]] inline Text h_vector(const Vector &x, int v, const Text &e, const Text &k,
                                   const Text &c, bool d) {
    return rle(x) + bit_k(4, static_cast<std::uint64_t>(v)) + e + k + c + (d ? "1" : "0");
}

// 5.3.3.2 and 5.3.3.3: q_t and u_t
// ------------------------------------------------------------------------------------------------

/// 5.3.3.2, equation (21).
///
/// @param[in] d d_t.
/// @param[in] f_t the send mask flag.
/// @param[in] mask_t M_t.
/// @return q_t.
[[nodiscard]] inline Text q_vector(bool d, bool f_t, const Vector &mask_t) {
    if (d) {
        return Text();
    }
    if (f_t) {
        return Text("1") + rle(reversed(vector_xor(mask_t, left_shift(mask_t))));
    }
    return Text("0");
}

/// 5.3.3.3, equation (22). "c_t = 1" means that c_t is the vector '1'.
///
/// @param[in] d d_t.
/// @param[in] r_t the uncompressed flag.
/// @param[in] f_t the send mask flag.
/// @param[in] c c_t.
/// @param[in] input_t I_t.
/// @param[in] x X_t.
/// @param[in] mask_t M_t.
/// @return u_t.
[[nodiscard]] inline Text u_vector(bool d, bool r_t, bool f_t, const Text &c, const Vector &input_t,
                                   const Vector &x, const Vector &mask_t) {
    const bool c_is_one = c == "1";
    if (d && c_is_one) {
        return bit_extraction(input_t, vector_or(reversed(x), mask_t));
    }
    if (d && !c_is_one) {
        return bit_extraction(input_t, mask_t);
    }
    if (r_t) {
        const auto length = static_cast<std::uint32_t>(input_t.size()); // F
        return Text("1") + count(length) + transmitted(input_t);
    }
    // cppcheck-suppress knownConditionTrueFalse ; the cases are written as equation (22) has them
    if (!r_t && f_t && c_is_one) {
        return Text("0") + bit_extraction(input_t, vector_or(reversed(x), mask_t));
    }
    return Text("0") + bit_extraction(input_t, mask_t);
}

// The compressor: one cycle after another (2.1: mask update, then encoding)
// ------------------------------------------------------------------------------------------------

class Compressor {
  public:
    /// 3.2 and 3.3.1.
    ///
    /// @param[in] initial_mask M_0; its length is F, which must be in range (3.2).
    explicit Compressor(Vector initial_mask) : initial_mask_(std::move(initial_mask)) {
        inputfmt::require(length_in_range(initial_mask_.size()));
    }

    /// One cycle, at the time index that is the number of cycles accepted so far.
    ///
    /// @param[in] params R_t, p_t, f_t and r_t.
    /// @param[in] input_t I_t, F bits.
    /// @return o_t, or nothing when the parameters are refused (3.3.2); then no state changes and
    ///         the time index is not consumed.
    [[nodiscard]] std::optional<Text> compress(const inputfmt::encoder::Params &params,
                                               const Vector &input_t) {
        inputfmt::require(input_t.size() == initial_mask_.size()); // 3.2
        const int t = static_cast<int>(input_.size());
        if (!parameters_in_range(t, params)) {
            return std::nullopt;
        }
        const int robustness = static_cast<int>(params.robustness); // R_t
        const bool p_t = params.new_mask;
        const bool f_t = params.send_mask;
        const bool r_t = params.uncompressed;

        // 4.2: mask update.
        input_.push_back(input_t);
        new_mask_.push_back(p_t);
        build_.push_back(build_vector(t, input_, build_, p_t));
        mask_.push_back(mask_vector(t, initial_mask_, input_, build_, mask_, p_t));
        change_.push_back(change_vector(t, mask_));
        const Vector &mask_t = mask_[index(t)];

        // 5.3.2: intermediate calculations.
        const bool d = d_bit(f_t, r_t);
        const int v = effective_robustness(t, robustness, change_);

        // 5.3.3: the three components.
        const Vector x = x_vector(t, robustness, change_);
        const Text y = y_vector(mask_t, x);
        const Text e = e_vector(v, x, y);
        const Text k = k_vector(v, x, y);
        const Text c = c_vector(k, t, v, new_mask_);
        const Text h = h_vector(x, v, e, k, c, d);
        const Text q = q_vector(d, f_t, mask_t);
        const Text u = u_vector(d, r_t, f_t, c, input_t, x, mask_t);

        return h + q + u; // 5.3.1, equation (12)
    }

  private:
    Vector initial_mask_;        // M_0
    History input_;              // I_t
    std::vector<bool> new_mask_; // p_t
    History build_;              // B_t
    History mask_;               // M_t
    History change_;             // D_t
};

/// Runs the model on a harness input.
///
/// @param[in] in what inputfmt::encoder::parse gives. Cycle::allowed is not read: the model
///            applies 3.3.2 itself.
/// @return "init refused\n" for a length outside 3.2; otherwise one line for each cycle, o_t in
///         transmission order or "refused", each line ended by '\n' (nothing without cycles).
[[nodiscard]] inline std::string output_text(const inputfmt::encoder::Input &in) {
    if (!length_in_range(in.length)) {
        return "init refused\n";
    }
    inputfmt::require(in.initial_mask.size() == in.length); // 3.3.1
    Compressor compressor(in.initial_mask);
    std::string text;
    for (const inputfmt::encoder::Cycle &cycle : in.cycles) {
        const std::optional<Text> o = compressor.compress(cycle.params, cycle.input);
        text += o.has_value() ? *o : Text("refused");
        text += '\n';
    }
    return text;
}

} // namespace ccsds124ref

#endif // CCSDS124X0B1_FUZZ_REFERENCE_MODEL_HPP
