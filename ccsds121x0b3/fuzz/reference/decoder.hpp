// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Independent reference model of CCSDS 121.0-B-3: a decoder, for round trips.
// The decompression process is derived from the compressor (1.2); this inverts the coder with the
// logic of CCSDS 120.0-G-4, section 5.4. Test code.
#ifndef CCSDS121X0B3_FUZZ_REFERENCE_DECODER_HPP
#define CCSDS121X0B3_FUZZ_REFERENCE_DECODER_HPP

#include "encoder.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ref121 {

/// The result of decode().
struct Decoded {
    std::string error;                 ///< empty when the decoding succeeded
    std::vector<std::int64_t> samples; ///< the decoded samples, padding included
    std::size_t bits_used = 0;         ///< bits of the stream that the CDSes took
};

/// A cursor on a bit string. A read past the end sets the flag and gives zeros.
class Cursor {
  public:
    explicit Cursor(const std::string &bits) : bits_(bits) {}

    /// @param[in] width 0 to 64.
    /// @return the next width bits as an unsigned number (most significant first).
    std::uint64_t take(unsigned width) {
        std::uint64_t value = 0;
        for (unsigned i = 0; i < width; ++i) {
            value = (value << 1U) | (take_bit() ? 1U : 0U);
        }
        return value;
    }

    /// @return the next bit.
    bool take_bit() {
        if (position_ >= bits_.size()) {
            overrun_ = true;
            return false;
        }
        return bits_[position_++] == '1';
    }

    /// @param[in] text a bit string.
    /// @return whether the stream continues with text.
    [[nodiscard]] bool starts_with(const std::string &text) const {
        return !text.empty() && bits_.compare(position_, text.size(), text) == 0;
    }

    /// @param[in] count bits to skip.
    void skip(std::size_t count) { position_ += count; }

    /// Reads a FS codeword (3.2.1): the number of zeros before the next one.
    ///
    /// @param[in] limit the largest number of zeros accepted.
    /// @param[out] zeros the number of zeros, when the function returns true.
    /// @return whether a codeword of at most limit zeros was read.
    bool take_fs(std::uint64_t limit, std::uint64_t &zeros) {
        zeros = 0;
        while (position_ < bits_.size() && bits_[position_] == '0') {
            ++position_;
            if (++zeros > limit) {
                return false;
            }
        }
        if (position_ >= bits_.size()) {
            overrun_ = true;
            return false;
        }
        ++position_; // the one
        return true;
    }

    /// @return whether a read went past the end.
    [[nodiscard]] bool overrun() const { return overrun_; }
    /// @return the number of bits consumed.
    [[nodiscard]] std::size_t position() const { return position_; }

  private:
    const std::string &bits_;
    std::size_t position_ = 0;
    bool overrun_ = false;
};

/// The inverse of the second-extension transform of 3.4.1 (G-4, 5.4, table 5-1 logic): from gamma
/// find the triangular number below it.
///
/// @param[in] gamma the symbol.
/// @param[out] a delta_(2j-1).
/// @param[out] b delta_(2j).
inline void invert_gamma(std::uint64_t gamma, std::uint64_t &a, std::uint64_t &b) {
    std::uint64_t s = 0; // s = delta_(2j-1) + delta_(2j), the largest with s(s+1)/2 <= gamma
    while ((s + 1U) * (s + 2U) / 2U <= gamma) {
        ++s;
    }
    b = gamma - s * (s + 1U) / 2U;
    a = s - b;
}

/// Reads the single-block CDS body for a row of table 5-1 (after the ID and the reference).
///
/// @param[in] p valid parameters.
/// @param[in,out] in the stream.
/// @param[in] row the option.
/// @param[in,out] block the block, with has_reference set; its delta values are filled in.
/// @return an error text, empty if all went well.
inline std::string read_single_block(const Params &p, Cursor &in, std::size_t row, PreBlock &block) {
    const std::size_t start = first_coded(block);
    const std::uint64_t max_delta = (std::uint64_t{1} << p.n) - 1U;
    if (row == kRowNoCompression) {
        for (std::size_t i = start; i < p.j; ++i) {
            block.delta[i] = in.take(p.n);
        }
    } else if (row == kRowSecondExt) {
        for (std::size_t i = 0; i < p.j; i += 2U) {
            std::uint64_t gamma = 0;
            if (!in.take_fs(std::uint64_t{1} << 24U, gamma)) {
                return "truncated or oversized second-extension codeword";
            }
            invert_gamma(gamma, block.delta[i], block.delta[i + 1U]);
        }
        if (block.has_reference && block.delta[0] != 0U) {
            return "second extension: the first value of a block with reference is not 0";
        }
    } else {
        const unsigned k = static_cast<unsigned>(row - kRowFirstK);
        for (std::size_t i = start; i < p.j; ++i) {
            std::uint64_t high = 0;
            if (!in.take_fs(std::uint64_t{1} << 33U, high)) {
                return "truncated or oversized FS codeword";
            }
            block.delta[i] = high << k;
        }
        for (std::size_t i = start; i < p.j; ++i) {
            block.delta[i] |= in.take(k);
        }
    }
    for (const std::uint64_t d : block.delta) {
        // cppcheck-suppress useStlAlgorithm ; one plain check of the range of the preprocessed samples
        if (d > max_delta) {
            return "a preprocessed sample does not fit in n bits";
        }
    }
    return in.overrun() ? "truncated stream" : "";
}

/// Decodes a data set.
///
/// @param[in] p valid parameters.
/// @param[in] bits the CDSes (and possibly fill bits after them).
/// @param[in] sample_count N, the number of samples of the data set, padding not included: at
///            least one.
/// @return the samples and the number of bits used, or an error text.
inline Decoded decode(const Params &p, const std::string &bits, std::size_t sample_count) {
    Decoded out;
    out.error = check_params(p);
    if (!out.error.empty()) {
        return out;
    }
    if (sample_count == 0U) {
        out.error = "no samples";
        return out;
    }
    const std::size_t block_count = (sample_count + p.j - 1U) / p.j;
    std::vector<PreBlock> blocks(block_count);
    Cursor in(bits);
    // The reference intervals and the segments are those of the encoder (4.2.6, 3.5.2).
    std::size_t at = 0;
    bool after_run = false; // whether the CDS before this one is one of the zero-block option
    while (at < block_count) {
        const std::size_t in_interval = p.r - at % p.r;
        const std::size_t in_segment =
            std::min<std::size_t>(kSegmentBlocks - (at % p.r) % kSegmentBlocks,
                                  std::min<std::size_t>(in_interval, block_count - at));
        PreBlock &block = blocks[at];
        block.delta.assign(p.j, 0U);
        block.has_reference = uses_reference(p) && at % p.r == 0U;
        const std::size_t start = in.position();
        std::size_t row = kRows;
        for (std::size_t candidate = 0; candidate < kRows && row == kRows; ++candidate) {
            if (in.starts_with(id_bits(p, candidate))) {
                row = candidate;
            }
        }
        if (row == kRows) {
            out.error = "no option ID matches";
            return out;
        }
        in.skip(id_bits(p, row).size());
        if (block.has_reference) {
            const std::uint64_t raw = in.take(p.n);
            const std::uint64_t sign = std::uint64_t{1} << (p.n - 1U);
            block.reference = (p.is_signed && (raw & sign) != 0U)
                                  ? static_cast<std::int64_t>(raw) - (std::int64_t{1} << p.n)
                                  : static_cast<std::int64_t>(raw);
        }
        if (row == kRowZeroBlock) {
            std::uint64_t zeros = 0;
            if (!in.take_fs(63U, zeros)) {
                out.error = "bad zero-block codeword";
                return out;
            }
            // Table 3-2: 0 to 3 zeros are 1 to 4 blocks, 4 zeros are ROS, 5 to 63 zeros are as
            // many blocks.
            const std::size_t run = zeros == 4U ? in_segment : (zeros < 4U ? zeros + 1U : zeros);
            if (run > in_segment || run == 0U) {
                out.error = "zero-block run longer than the segment";
                return out;
            }
            // 3.5.3: ROS denotes a remainder of five blocks or more, and then "shall be
            // used"; "each sequence" of All-Zeros blocks within a segment has one codeword.
            if (zeros == 4U && in_segment < 5U) {
                out.error = "ROS with fewer than five blocks left";
                return out;
            }
            if (zeros != 4U && run >= 5U && run == in_segment) {
                out.error = "the remainder of a segment is not coded as ROS";
                return out;
            }
            if (after_run && (at % p.r) % kSegmentBlocks != 0U) {
                out.error = "two zero-block codewords for one sequence";
                return out;
            }
            after_run = true;
            for (std::size_t i = 1; i < run; ++i) {
                blocks[at + i].delta.assign(p.j, 0U);
                blocks[at + i].has_reference = false;
            }
            at += run;
        } else {
            const std::string error = read_single_block(p, in, row, block);
            if (!error.empty()) {
                out.error = error;
                return out;
            }
            // 3.7.2 to 3.7.4: what an encoder writes for this block is a Zero-Block CDS when it
            // is All-Zeros, and otherwise the CDS of the option it selects.
            if (is_all_zeros(block)) {
                out.error = "an All-Zeros block is not coded by the Zero-Block option";
                return out;
            }
            if (bits.substr(start, in.position() - start) !=
                write_single_block(p, block, select_option(p, block)).bits) {
                out.error = "another option codes the block";
                return out;
            }
            after_run = false;
            ++at;
        }
    }
    out.bits_used = in.position();
    // 2.2: the preprocessed values of the padding samples are zero, as an encoder pads.
    for (std::size_t i = sample_count; i < block_count * p.j; ++i) {
        if (blocks[i / p.j].delta[i % p.j] != 0U) {
            out.error = "a padding sample that is not zero after preprocessing";
            return out;
        }
    }
    if (!postprocess(p, blocks, out.samples)) {
        out.error = "a preprocessed sample cannot come from any sample";
        return out;
    }
    out.samples.resize(sample_count);
    return out;
}

} // namespace ref121

#endif // CCSDS121X0B3_FUZZ_REFERENCE_DECODER_HPP
