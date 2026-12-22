// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// A literal reading of the headers of the standard, for the harnesses: the file header (7.2.2,
// table 7-1, row by row) and the fields of the Source Data Field of the CIP (6.3.3, field by field)
// as strings of the characters '0' and '1'. It is written from the tables as text, with a lookup
// per field and no shifts or masks (so it guards against slips, not
// against a misreading). Test code, not library code.
#ifndef CCSDS121X0B3_FUZZ_LITERAL_HEADERS_HPP
#define CCSDS121X0B3_FUZZ_LITERAL_HEADERS_HPP

#include <ccsds121x0b3/core/cip_fields.hpp>
#include <ccsds121x0b3/core/file_header.hpp>

#include <cstddef>
#include <cstdint>
#include <string>

namespace literal121 {

/// @param[in] value a number below 2^width.
/// @param[in] width the number of bits, 0 to 64.
/// @return the number in binary, most significant bit first, width characters.
[[nodiscard]] inline std::string binary(std::uint64_t value, std::size_t width) {
    std::string out(width, '0');
    for (std::size_t i = 0; i < width; ++i) {
        if (((value / (std::uint64_t{1} << (width - 1U - i))) % 2U) != 0U) {
            out[i] = '1';
        }
    }
    return out;
}

/// @param[in] mode a preprocessor mode.
/// @return the Predictor Type field.
[[nodiscard]] inline std::string predictor_field(ccsds121::PreprocessorMode mode) {
    return mode == ccsds121::PreprocessorMode::UnitDelay ? "001" : "000";
}

/// @param[in] mode a preprocessor mode.
/// @return the Preprocessor Status field.
[[nodiscard]] inline std::string status_field(ccsds121::PreprocessorMode mode) {
    return mode == ccsds121::PreprocessorMode::Absent ? "0" : "1";
}

/// @param[in] p valid parameters.
/// @return the Data Sense field ('1' positive, which an absent preprocessor must have).
[[nodiscard]] inline std::string sense_field(const ccsds121::Params &p) {
    return p.preprocessor == ccsds121::PreprocessorMode::Absent ||
                   p.sense == ccsds121::Sense::Unsigned
               ? "1"
               : "0";
}

/// @param[in] j a block size.
/// @return the Block Size field of table 7-1.
[[nodiscard]] inline std::string file_block_field(std::uint32_t j) {
    return j == 8U ? "00" : (j == 16U ? "01" : (j == 32U ? "10" : "11"));
}

/// @param[in] header a valid header.
/// @return its 96 bits, as table 7-1 lists the fields.
[[nodiscard]] inline std::string file_header(const ccsds121::FileHeader &header) {
    const ccsds121::Params &p = header.params;
    std::string bits;
    bits += "0";                                   // Reserved, 1
    bits += binary(header.word_size - 1U, 3);      // Output Word Size (B), 3
    bits += status_field(p.preprocessor);          // Preprocessor Status, 1
    bits += predictor_field(p.preprocessor);       // Predictor Type, 3
    bits += "00";                                  // Mapper Type, 2
    bits += sense_field(p);                        // Data Sense, 1
    bits += "00000000";                            // Reserved, 8
    bits += binary(p.resolution - 1U, 5);          // Input Data Resolution, 5
    bits += "0";                                   // Reserved, 1
    bits += file_block_field(p.block_size);        // Block Size, 2
    bits += p.restricted ? "1" : "0";              // Restricted Code Option, 1
    bits += binary(p.reference_interval - 1U, 12); // Reference Sample Interval, 12
    bits += "00000000";                            // Reserved, 8
    bits += binary(header.sample_count - 1U, 48);  // Number of Samples (N), 48
    return bits;
}

/// @param[in] fields valid fields.
/// @return the bits of the Source Data Field up to the end of the last subfield (no ICS).
[[nodiscard]] inline std::string cip(const ccsds121::CipFields &fields) {
    const ccsds121::Params &p = fields.params;
    std::string bits;
    bits += "0000" + binary(fields.packet_count - 1U, 12); // Grouping Data Length (6.3.3.2)
    bits += binary(static_cast<std::uint8_t>(fields.technique), 8); // CTI (6.3.3.3)
    bits += binary((p.reference_interval - 1U) % 256U, 8);          // RSI (6.3.3.4)
    // Preprocessor subfield (6.3.3.5.2.2), a to f after the header.
    bits += "00";
    bits += status_field(p.preprocessor);
    bits += predictor_field(p.preprocessor);
    bits += "00";
    bits += p.block_size == 8U ? "00" : (p.block_size == 16U ? "01" : "10");
    bits += sense_field(p);
    bits += binary(p.resolution - 1U, 5);
    // Entropy Coder subfield (6.3.3.5.3.2).
    bits += "01";
    bits += p.resolution <= 8U ? "01" : (p.resolution <= 16U ? "10" : "11");
    bits += binary(fields.cds_per_packet - 1U, 12);
    // Extended Parameters (6.3.3.5.1.1 a to c, 6.3.3.5.5.2).
    if (p.block_size > 16U || p.reference_interval > 256U || p.restricted) {
        bits += "11";
        bits += "00";
        bits += p.block_size == 8U
                    ? "0000"
                    : (p.block_size == 16U ? "0001" : (p.block_size == 32U ? "0010" : "0011"));
        bits += "0";
        bits += p.restricted ? "1" : "0";
        bits += "00";
        bits += binary((p.reference_interval - 1U) / 256U, 4);
    }
    return bits;
}

} // namespace literal121

#endif // CCSDS121X0B3_FUZZ_LITERAL_HEADERS_HPP
