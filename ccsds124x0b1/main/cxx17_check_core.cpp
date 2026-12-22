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
#include <ccsds124x0b1/core/array_view.hpp>
#include <ccsds124x0b1/core/bit_extract.hpp>
#include <ccsds124x0b1/core/bit_ops.hpp>
#include <ccsds124x0b1/core/bit_vector.hpp>
#include <ccsds124x0b1/core/change_history.hpp>
#include <ccsds124x0b1/core/contracts.hpp>
#include <ccsds124x0b1/core/counter_code.hpp>
#include <ccsds124x0b1/core/decoder.hpp>
#include <ccsds124x0b1/core/encoder.hpp>
#include <ccsds124x0b1/core/limits.hpp>
#include <ccsds124x0b1/core/mask_transform.hpp>
#include <ccsds124x0b1/core/mask_update.hpp>
#include <ccsds124x0b1/core/packet_parser.hpp>
#include <ccsds124x0b1/core/params.hpp>
#include <ccsds124x0b1/core/recovering_decoder.hpp>
#include <ccsds124x0b1/core/run_length.hpp>
#include <ccsds124x0b1/core/status.hpp>
#include <ccsds124x0b1/core/stream_history.hpp>
#include <ccsds124x0b1/core/stream_interface.hpp>
#include <ccsds124x0b1/core/word_source.hpp>

#include <array>
#include <cstdint>

static_assert(__cplusplus == 201703L, "the core check is compiled as strict C++17");

namespace {

static_assert(ccsds124::bit_width(0U) == 0U && ccsds124::bit_width(1U) == 1U &&
              ccsds124::bit_width(0xFFFFFFFFU) == 32U);
static_assert(ccsds124::lowest_one(0x80000000U) == 31U);
static_assert(ccsds124::word_count(1U) == 1U && ccsds124::word_count(32U) == 1U &&
              ccsds124::word_count(33U) == 2U &&
              ccsds124::word_count(ccsds124::kMaxVectorLength) == 2048U);
static_assert(ccsds124::validate_vector_length(0U) == ccsds124::Status::InvalidParameter &&
              ccsds124::validate_vector_length(65536U) == ccsds124::Status::InvalidParameter);

static_assert(ccsds124::count_codeword(1U).length == 1U &&
              ccsds124::count_codeword(ccsds124::kMaxCountValue).length == 29U);
static_assert(ccsds124::max_packet_bits(1U) == 18U &&
              ccsds124::max_packet_bits(ccsds124::kMaxVectorLength) == 622619U);
static_assert(ccsds124::effective_robustness(0U, 2U, 15U) == 15U &&
              ccsds124::effective_robustness(0U, 7U, 3U) == 7U);
static_assert(ccsds124::inverse_mask_transform_word(ccsds124::mask_transform_word(0xF00F1234U, 0U,
                                                                                  0xFFFFFFFFU),
                                                    0U, 0xFFFFFFFFU) == 0xF00F1234U);

struct CountingSink {
    std::uint64_t bits = 0U;
    void write_bits(std::uint32_t /*value*/, unsigned count) noexcept { bits += count; }
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return bits; }
};

/// A stream of zeros that never ends: every COUNT reads as 1.
struct ZeroSource {
    std::uint64_t bits = 0U;
    [[nodiscard]] static std::uint32_t peek_bits(unsigned /*count*/) noexcept { return 0U; }
    void skip_bits(unsigned count) noexcept { bits += count; }
    [[nodiscard]] static bool overrun() noexcept { return false; }
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return bits; }
};

static_assert(ccsds124::is_bit_sink<CountingSink>::value);
static_assert(ccsds124::is_bit_source<ZeroSource>::value);
static_assert(!ccsds124::is_bit_sink<ZeroSource>::value);

/// Uses every template of the coding primitives once.
///
/// @return whether the calls gave what the zeros stand for.
bool check_primitives() noexcept {
    std::array<std::uint32_t, 2> first{1U, 1U};
    std::array<std::uint32_t, 2> second{3U, 1U};
    const ccsds124::VectorView a(first.data(), first.size());
    const ccsds124::VectorView b(second.data(), second.size());
    constexpr std::uint32_t kLength = 40U;

    CountingSink sink;
    ccsds124::write_count(40U, sink);
    ccsds124::write_reversed_run_length(ccsds124::read_only(a), sink);
    ccsds124::write_bit_extract(ccsds124::read_only(a), ccsds124::read_only(b), sink);
    ccsds124::write_reversed_bit_extract(ccsds124::read_only(a), ccsds124::read_only(b), true,
                                         sink);

    ZeroSource source;
    ccsds124::read_bit_deposit(source, ccsds124::read_only(b), a);
    ccsds124::read_reversed_bit_deposit(source, ccsds124::read_only(b), a);
    ccsds124::invert_mask_transform(a, kLength);
    // Zeros give runs of 1 for ever, so the code runs past the limit.
    const ccsds124::Status runs = ccsds124::read_reversed_run_length(source, kLength, a);
    return sink.bits != 0U && runs == ccsds124::Status::InvalidCodedData;
}

/// Two cycles of the encoder: an input vector sent as it is, then one coded against it.
///
/// @return whether both were accepted and wrote something.
bool check_encoder() noexcept {
    constexpr std::uint32_t kLength = 40U;
    std::array<std::uint32_t, ccsds124::encoder_memory_words(kLength)> block{};
    const std::array<std::uint32_t, 2> zeros{0U, 0U};
    const std::array<std::uint32_t, 2> input{0x80000001U, 0x81U};
    const ccsds124::ConstVectorView initial_mask(zeros.data(), zeros.size());
    const ccsds124::ConstVectorView vector(input.data(), input.size());
    ccsds124::Encoder encoder;
    CountingSink sink;
    const bool started =
        encoder.init(kLength, initial_mask,
                     ccsds124::make_encoder_memory({block.data(), block.size()}, kLength)) ==
        ccsds124::Status::Ok;
    const ccsds124::CycleParams first{0U, false, true, true};
    const ccsds124::CycleParams second{0U, true, true, false};
    const bool both = started && encoder.encode(first, vector, sink) == ccsds124::Status::Ok &&
                      encoder.encode(second, initial_mask, sink) == ccsds124::Status::Ok;
    return both && sink.bits != 0U;
}

static_assert(ccsds124::decoder_memory_words(33U) == 42U);
static_assert(ccsds124::plain_decoder_memory_words(33U) == 12U);

/// Instantiates the decoder and, through it, the parser: zeros are counts of 1 that run past F.
///
/// @return whether the zeros were refused.
bool check_decoder() noexcept {
    constexpr std::uint32_t kLength = 40U;
    std::array<std::uint32_t, ccsds124::decoder_memory_words(kLength)> block{};
    ccsds124::Decoder decoder;
    const bool started =
        decoder.init(kLength, ccsds124::make_decoder_memory({block.data(), block.size()},
                                                            kLength)) == ccsds124::Status::Ok;
    ZeroSource source;
    ccsds124::DecodeResult result;
    const ccsds124::LossCount nothing_lost{true, 0U};
    return started &&
           decoder.decode(source, nothing_lost, result) == ccsds124::Status::InvalidCodedData;
}

static_assert(ccsds124::is_bit_source<ccsds124::WordSource>::value);
static_assert(ccsds124::kept_vector_words(1U) == ccsds124::kept_vector_words(32U) &&
              ccsds124::kept_words(33U) == 2U);
static_assert(ccsds124::recovering_memory_words(33U, 0U) == 28U);

/// A stream of zeros that never ends, as a source that can be copied and decoded from.
///
/// @return whether the recovering decoder refused the zeros and delivered nothing.
bool check_recovering_decoder() noexcept {
    constexpr std::uint32_t kLength = 40U;
    constexpr std::size_t kRecords = 2U;
    std::array<std::uint32_t, ccsds124::recovering_memory_words(kLength, kRecords)> block{};
    std::array<ccsds124::KeptOutputVector, kRecords> records{};
    ccsds124::RecoveringDecoder decoder;
    const ccsds124::RecoveringMemory memory = ccsds124::make_recovering_memory(
        {block.data(), block.size()}, kLength, {records.data(), records.size()});
    const bool started = decoder.init(kLength, memory) == ccsds124::Status::Ok;
    const std::array<std::uint32_t, 1> zeros{0U};
    const ccsds124::WordSource unit({zeros.data(), zeros.size()}, 32U);
    ccsds124::DecodeResult result;
    const ccsds124::LossCount nothing_lost{true, 0U};
    std::uint32_t delivered = 0U;
    const ccsds124::Status status = decoder.decode(
        unit, 32U, nothing_lost, result,
        [&delivered](const ccsds124::RecoveredVector &found) noexcept { delivered += found.back; });
    return started && status != ccsds124::Status::Ok && delivered == 0U && decoder.kept() == 0U;
}

} // namespace

int main() {
    const ccsds124::CycleParams params{0U, false, true, true};
    const bool params_ok = ccsds124::validate_cycle_params(params, 0U) == ccsds124::Status::Ok;
    const bool decoders = check_decoder() && check_recovering_decoder();
    return params_ok && check_primitives() && check_encoder() && decoders ? 0 : 1;
}
