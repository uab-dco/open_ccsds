// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shows that the hardware-ready core compiles as strict C++17: this program includes every core
// header, instantiates the templates, and is compiled with -std=c++17 -Wpedantic and warnings as
// errors (see ../CMakeLists.txt).
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds121x0b3/core/array_view.hpp>
#include <ccsds121x0b3/core/block_decoder.hpp>
#include <ccsds121x0b3/core/block_encoder.hpp>
#include <ccsds121x0b3/core/block_lengths.hpp>
#include <ccsds121x0b3/core/cip_fields.hpp>
#include <ccsds121x0b3/core/contracts.hpp>
#include <ccsds121x0b3/core/file_header.hpp>
#include <ccsds121x0b3/core/fs_code.hpp>
#include <ccsds121x0b3/core/header_fields.hpp>
#include <ccsds121x0b3/core/id_table.hpp>
#include <ccsds121x0b3/core/limits.hpp>
#include <ccsds121x0b3/core/mapper.hpp>
#include <ccsds121x0b3/core/option_select.hpp>
#include <ccsds121x0b3/core/packetizer.hpp>
#include <ccsds121x0b3/core/params.hpp>
#include <ccsds121x0b3/core/predictor.hpp>
#include <ccsds121x0b3/core/second_extension.hpp>
#include <ccsds121x0b3/core/status.hpp>
#include <ccsds121x0b3/core/stream_interface.hpp>
#include <ccsds121x0b3/core/zero_block.hpp>

#include <array>
#include <cstdint>

static_assert(__cplusplus == 201703L, "the core check is compiled as strict C++17");

namespace {

// Parameters (3.1.6, 4.3).
static_assert(ccsds121::validate_params(ccsds121::Params{}) == ccsds121::Status::Ok);
static_assert(!ccsds121::is_valid_block_size(12U) && ccsds121::is_valid_block_size(64U));

// Table 5-1: the column and a few IDs.
static_assert(ccsds121::column_of(2U, true) == ccsds121::Column::Restricted12 &&
              ccsds121::column_of(2U, false) == ccsds121::Column::UpTo8 &&
              ccsds121::column_of(32U, false) == ccsds121::Column::UpTo32);
static_assert(ccsds121::id_code(ccsds121::Column::UpTo32, ccsds121::split_option(29U)).value ==
              0b11110U);
static_assert(ccsds121::split_option_count(ccsds121::Column::UpTo16) == 14U);

// The mapper (4.4), with the row (100, 223) of the Green Book example.
static_assert(ccsds121::map_error(223, 100, 8U, ccsds121::Sense::Unsigned) == 155U);
static_assert(ccsds121::unmap_error(223, 155U, 8U, ccsds121::Sense::Unsigned) == 100);

// The second extension (3.4.1) and the zero-block arithmetic (3.5).
static_assert(ccsds121::gamma_of_pair(1U, 2U) == 8U);
static_assert(ccsds121::zero_run_fs_value(64U, 64U) == ccsds121::kRosZeros);
static_assert(ccsds121::blocks_to_segment_end(0U, 200U) == 64U &&
              ccsds121::blocks_to_segment_end(192U, 200U) == 8U);

// The headers (6.3.3, 7.2.2): the extended subfield rule, the sizes and the fill of a file.
static_assert(ccsds121::kFileHeaderBytes == 12U && ccsds121::file_size_bytes(96U + 1U, 5U) == 15U &&
              ccsds121::file_size_bytes(96U, 4U) == 12U);

static_assert(ccsds121::group_sequence_flags(0U, 3U) == ccsds121::SequenceFlags::First &&
              ccsds121::group_sequence_flags(2U, 3U) == ccsds121::SequenceFlags::Continuing &&
              ccsds121::group_sequence_flags(3U, 3U) == ccsds121::SequenceFlags::Last);

struct CountingSink {
    std::uint64_t bits = 0U;
    void write_bits(std::uint32_t /*value*/, unsigned count) noexcept { bits += count; }
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return bits; }
};

struct ZeroSource {
    std::uint64_t position = 0U;
    [[nodiscard]] std::uint32_t peek_bits(unsigned /*count*/) const noexcept { return 0U; }
    void skip_bits(unsigned count) noexcept { position += count; }
    [[nodiscard]] bool overrun() const noexcept { return position > 64U; }
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return position; }
};

static_assert(ccsds121::is_bit_sink<CountingSink>::value);
static_assert(ccsds121::is_bit_source<ZeroSource>::value);

} // namespace

// NOLINTNEXTLINE(readability-function-size): a flat list of independent checks
int main() {
    int failures = 0;

    CountingSink sink;
    ccsds121::write_fs(sink, 70U);
    failures += sink.bit_count() == 71U ? 0 : 1;

    ZeroSource source;
    std::uint64_t zeros = 0U;
    failures += ccsds121::read_fs(source, 100U, zeros) == ccsds121::Status::TruncatedData ? 0 : 1;
    ZeroSource id_source;
    ccsds121::Option option;
    failures +=
        ccsds121::read_id(id_source, ccsds121::Column::UpTo8, option) == ccsds121::Status::Ok &&
                option.kind == ccsds121::OptionKind::ZeroBlock
            ? 0
            : 1;

    // The preprocessor and its inverse, over the Green Book sequence.
    ccsds121::Params params;
    params.block_size = 8U;
    ccsds121::Preprocessor pre;
    ccsds121::Postprocessor post;
    pre.init(params);
    post.init(params);
    const std::array<std::int64_t, 8> samples{101, 101, 100, 101, 99, 101, 223, 100};
    for (const std::int64_t x : samples) {
        const ccsds121::PreprocessedSample out = pre.process(x);
        const std::int64_t back = out.is_reference ? post.reference(x) : post.sample(out.delta);
        failures += back == x ? 0 : 1;
    }

    // A view of a block.
    const std::array<std::uint32_t, 8> block{7U, 0U, 0U, 0U, 0U, 0U, 0U, 0U};
    const ccsds121::ArrayView<const std::uint32_t> view(block.data(), block.size());
    failures += ccsds121::is_all_zeros_block(view, true) ? 0 : 1;
    failures += ccsds121::is_all_zeros_block(view, false) ? 1 : 0;

    const ccsds121::GammaDecoding pair = ccsds121::pair_of_gamma(8U);
    failures += pair.first == 1U && pair.second == 2U && pair.beta == 3U && pair.ms == 6U ? 0 : 1;

    std::uint32_t count = 0U;
    failures +=
        ccsds121::decode_zero_run(4U, 64U, count) == ccsds121::Status::Ok && count == 64U ? 0 : 1;

    // The block coder and its inverse (templates instantiated with the sink and source above).
    ccsds121::BlockEncoder encoder;
    CountingSink coded;
    encoder.init(params);
    for (std::int64_t i = 0; i < 8; ++i) {
        encoder.push_sample(coded, 100 + i);
    }
    encoder.finish(coded);
    failures += coded.bit_count() > 0U && encoder.at_block_boundary() ? 0 : 1;
    ccsds121::BlockDecoder decoder;
    ZeroSource zeros_source;
    std::int64_t decoded = 0;
    decoder.init(params, 8U);
    // An endless supply of zeros: the zero-block option, a reference sample and a codeword that
    // never ends, so the stream is refused as truncated and no sample is delivered.
    failures +=
        decoder.next_sample(zeros_source, decoded) == ccsds121::Status::TruncatedData ? 0 : 1;
    failures += decoder.samples_left() == 8U ? 0 : 1;

    // The headers and the packets (5.3, 6.3.3, 7.2.2), over the same sink and source.
    ccsds121::FileHeader header;
    header.params = params;
    CountingSink header_bits;
    ccsds121::write_file_header(header_bits, header);
    failures += header_bits.bit_count() == 96U ? 0 : 1;
    ZeroSource header_source;
    failures += ccsds121::read_file_header(header_source, header) == ccsds121::Status::TruncatedData
                    ? 0
                    : 1;
    ccsds121::CipFields cip;
    cip.params = params;
    CountingSink cip_bits;
    ccsds121::write_cip_fields(cip_bits, cip);
    failures += cip_bits.bit_count() == ccsds121::cip_fields_bits(params) ? 0 : 1;
    ZeroSource cip_source;
    failures +=
        ccsds121::read_cip_fields(cip_source, 80U, cip) == ccsds121::Status::InvalidCodedData ? 0
                                                                                              : 1;
    const std::array<std::int64_t, 16> input{5, 5, 5, 5, 5, 5, 5, 5, 9, 9, 9, 9, 9, 9, 9, 9};
    CountingSink packet_bits;
    const std::uint64_t covered = ccsds121::encode_packet(
        params, 1U, ccsds121::ArrayView<const std::int64_t>(input.data(), input.size()),
        packet_bits);
    failures += covered == 8U ? 0 : 1;
    std::array<std::int64_t, 16> output{};
    std::uint64_t produced = 0U;
    ZeroSource packet_source;
    failures +=
        ccsds121::decode_packet(params, 1U, 16U, packet_source,
                                ccsds121::ArrayView<std::int64_t>(output.data(), output.size()),
                                produced) == ccsds121::Status::TruncatedData
            ? 0
            : 1;
    failures += encoder.cds_count() != 0U && !encoder.run_pending() ? 0 : 1;
    failures += decoder.cds_count() == 1U && !decoder.in_block() ? 0 : 1;

    // The lengths and the selection (3.7).
    const ccsds121::OptionChoice choice =
        ccsds121::select_option(ccsds121::Column::UpTo8, 8U, view, false);
    failures += choice.length == ccsds121::no_compression_length(3U, 8U, view, false) ||
                        choice.length < ccsds121::no_compression_length(3U, 8U, view, false)
                    ? 0
                    : 1;
    return failures;
}
