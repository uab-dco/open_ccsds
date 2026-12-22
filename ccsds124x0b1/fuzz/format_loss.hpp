// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_loss: what happens to each output vector on the way, and a run of the
// compressor in the format of fuzz_encoder.
//
//   0      flags     bit 0: the decoder is not given F
//   1      n         bytes of the fate table, clamped to what is left
//   2...   fates     two bits per output vector, the first one in bits 0-1 of the first byte:
//                    0 received; 1 lost; 2 received, with the number of lost ones told as
//                    unknown; 3 received without its last bit. Output vectors past the table
//                    are received.
//   ...    an input of fuzz_encoder (format_encoder.hpp), up to the end
//
// Fates count the output vectors, so refused cycles have none. Parsing never fails.
#ifndef CCSDS124X0B1_FUZZ_FORMAT_LOSS_HPP
#define CCSDS124X0B1_FUZZ_FORMAT_LOSS_HPP

#include "format_encoder.hpp"
#include "format_vector.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::loss {

enum class Fate : std::uint8_t {
    Received = 0,
    Lost = 1,
    CountUnknown = 2, ///< received; the decoder is not told how many were lost before
    Damaged = 3       ///< received without its last bit
};

struct Input {
    bool learn_length = false; ///< the decoder is not given F
    std::span<const std::uint8_t> fates;
    std::span<const std::uint8_t> run; ///< an input of fuzz_encoder

    /// @param[in] index an output vector, from 0.
    /// @return what happens to it.
    [[nodiscard]] Fate fate(std::size_t index) const {
        if (index / 4 >= fates.size()) {
            return Fate::Received;
        }
        return static_cast<Fate>((fates[index / 4] >> (2 * (index % 4))) & 3U);
    }
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty; it must outlive the result.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.learn_length = get(data, 0, vector_spec::kByte) % 2 != 0;
    const Region table = prefixed_region(data, 1, vector_spec::kByte);
    in.fates = data.subspan(table.start, table.size);
    const Region rest = tail_region(data.size(), table.start + table.size);
    in.run = data.subspan(rest.start, rest.size);
    return in;
}

/// Builds the bytes of an input, for the case generator.
///
/// @param[in] learn_length the decoder is not given F.
/// @param[in] fates the fates of the first output vectors, at most 1020.
/// @param[in] run an input of fuzz_encoder.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t>
build(bool learn_length, const std::vector<Fate> &fates, const std::vector<std::uint8_t> &run) {
    require(fates.size() <= 1020);
    std::vector<std::uint8_t> table((fates.size() + 3) / 4, 0);
    for (std::size_t i = 0; i < fates.size(); ++i) {
        table[i / 4] = static_cast<std::uint8_t>(
            table[i / 4] | (static_cast<unsigned>(fates[i]) << (2 * (i % 4))));
    }
    std::vector<std::uint8_t> bytes{static_cast<std::uint8_t>(learn_length ? 1 : 0),
                                    static_cast<std::uint8_t>(table.size())};
    bytes.insert(bytes.end(), table.begin(), table.end());
    bytes.insert(bytes.end(), run.begin(), run.end());
    return bytes;
}

} // namespace inputfmt::loss

#endif // CCSDS124X0B1_FUZZ_FORMAT_LOSS_HPP
