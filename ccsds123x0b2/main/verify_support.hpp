// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// What the verification run over external vectors (main/verify_samples.cpp) shares: files, the
// result of every check, the memory of a header, and the calls of the library. Tool code: the STL
// is used freely.
#ifndef CCSDS123X0B2_MAIN_VERIFY_SUPPORT_HPP
#define CCSDS123X0B2_MAIN_VERIFY_SUPPORT_HPP

#include <ccsds123x0b2/ccsds123.hpp>

#include <common/bit_reader.hpp>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace verify123 {

using Bytes = std::vector<std::uint8_t>;

/// @param[in] path a file.
/// @return its contents, or nothing when it cannot be read.
inline std::optional<Bytes> read_file(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    Bytes bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (in.bad()) {
        return std::nullopt;
    }
    return bytes;
}

/// @param[in] path a text file.
/// @return its contents, or nothing when it cannot be read.
inline std::optional<std::string> read_text(const std::filesystem::path &path) {
    const std::optional<Bytes> bytes = read_file(path);
    if (!bytes.has_value()) {
        return std::nullopt;
    }
    return std::string(bytes->begin(), bytes->end());
}

/// @param[in] directory a directory that exists.
/// @param[in] extension a file name extension with its dot.
/// @return the files of the directory that have it, sorted by name.
inline std::vector<std::filesystem::path> files_with(const std::filesystem::path &directory,
                                                     std::string_view extension) {
    std::vector<std::filesystem::path> found;
    for (const auto &entry : std::filesystem::directory_iterator(directory)) {
        if (entry.is_regular_file() && entry.path().extension() == extension) {
            found.push_back(entry.path());
        }
    }
    std::ranges::sort(found);
    return found;
}

/// @param[in] error an error of the library.
/// @return its name.
inline std::string error_name(ccsds123::Error error) {
    using ccsds123::Error;
    switch (error) {
    case Error::InvalidImageParameter:
        return "InvalidImageParameter";
    case Error::InvalidPredictorParameter:
        return "InvalidPredictorParameter";
    case Error::InvalidEncodingParameter:
        return "InvalidEncodingParameter";
    case Error::InvalidHeaderParameter:
        return "InvalidHeaderParameter";
    case Error::MissingSideInformation:
        return "MissingSideInformation";
    case Error::InsufficientMemory:
        return "InsufficientMemory";
    case Error::InvalidRawImage:
        return "InvalidRawImage";
    case Error::InvalidSample:
        return "InvalidSample";
    case Error::InvalidErrorLimit:
        return "InvalidErrorLimit";
    case Error::OutputOverflow:
        return "OutputOverflow";
    case Error::InvalidCodedData:
        return "InvalidCodedData";
    case Error::TruncatedData:
        return "TruncatedData";
    }
    return "unknown";
}

/// The results of one set of vectors. A vector is compared by one or more checks. It fails when a
/// check failed; else it disagrees when a comparison came out as a recorded disagreement between
/// the vector and the interpretation of the standard that the library follows;
/// else it passes when at least one check compared it; else it is
/// skipped. A disagreement is never counted as passed.
class Report {
  public:
    /// Starts the checks of a vector.
    void begin(const std::string &vector_name) {
        name_ = vector_name;
        compared_ = 0;
        failed_ = 0;
        disagreed_ = 0;
    }

    /// @param[in] check what was compared.
    /// @param[in] ok whether it came out as expected.
    /// @param[in] why what differs, when not ok.
    /// @return ok.
    bool check(const std::string &check, bool ok, const std::string &why = {}) {
        ++compared_;
        if (ok) {
            ++checks_[check].passed;
        } else {
            ++checks_[check].failed;
            ++failed_;
            std::printf("FAIL %s: %s: %s\n", name_.c_str(), check.c_str(), why.c_str());
        }
        return ok;
    }

    /// A comparison that came out as a recorded disagreement.
    ///
    /// @param[in] check what was compared.
    /// @param[in] what the disagreement, to be listed with its number of occurrences.
    void disagree(const std::string &check, const std::string &what) {
        ++disagreed_;
        ++checks_[check].disagreed[what];
    }

    /// A comparison that was not made.
    ///
    /// @param[in] check what was not compared.
    /// @param[in] reason why.
    void skip(const std::string &check, const std::string &reason) {
        ++checks_[check].skipped[reason];
    }

    /// Ends the checks of a vector.
    void end() {
        ++run_;
        if (failed_ != 0) {
            ++failed_vectors_;
        } else if (disagreed_ != 0) {
            ++disagreeing_vectors_;
        } else if (compared_ != 0) {
            ++passed_vectors_;
        } else {
            ++skipped_vectors_;
        }
    }

    /// Counts a remark, to be listed with its number of occurrences.
    void note(const std::string &text) { ++notes_[text]; }

    /// Prints the counts.
    ///
    /// @param[in] set the name of the set.
    void print(const std::string &set) const {
        std::printf("== %s: vectors run %zu, passed %zu, failed %zu, disagree %zu, skipped %zu\n",
                    set.c_str(), run_, passed_vectors_, failed_vectors_, disagreeing_vectors_,
                    skipped_vectors_);
        for (const auto &[name, counts] : checks_) {
            std::printf("   check %-24s passed %zu, failed %zu, disagree %zu, skipped %zu\n",
                        name.c_str(), counts.passed, counts.failed, total(counts.disagreed),
                        total(counts.skipped));
            for (const auto &[what, count] : counts.disagreed) {
                std::printf("      disagree %zu: %s\n", count, what.c_str());
            }
            for (const auto &[reason, count] : counts.skipped) {
                std::printf("      skipped %zu: %s\n", count, reason.c_str());
            }
        }
        for (const auto &[text, count] : notes_) {
            std::printf("   note (%zu): %s\n", count, text.c_str());
        }
    }

    /// @return 0 when something was compared and nothing failed, else 1.
    [[nodiscard]] int exit_status() const {
        return failed_vectors_ == 0 && passed_vectors_ + disagreeing_vectors_ != 0 ? 0 : 1;
    }

  private:
    struct Counts {
        std::size_t passed = 0;
        std::size_t failed = 0;
        std::map<std::string, std::size_t> disagreed;
        std::map<std::string, std::size_t> skipped;
    };

    /// @return the sum of the occurrences.
    static std::size_t total(const std::map<std::string, std::size_t> &occurrences) {
        std::size_t sum = 0;
        for (const auto &[text, count] : occurrences) {
            sum += count;
        }
        return sum;
    }

    std::map<std::string, Counts> checks_;
    std::map<std::string, std::size_t> notes_;
    std::string name_;
    std::size_t compared_ = 0;
    std::size_t failed_ = 0;
    std::size_t disagreed_ = 0;
    std::size_t run_ = 0;
    std::size_t passed_vectors_ = 0;
    std::size_t failed_vectors_ = 0;
    std::size_t disagreeing_vectors_ = 0;
    std::size_t skipped_vectors_ = 0;
};

/// The parameters of a compressed image together with the memory that they refer to.
struct Header {
    std::vector<ccsds123::BandParams> bands;
    std::vector<std::uint8_t> accumulator_table;
    std::vector<ccsds123::SupplementaryTable> tables;
    std::vector<std::uint32_t> table_elements;
    ccsds123::SideInformation supplied;
    ccsds123::Parameters params;

    /// @return the view of the memory that the library takes.
    ccsds123::HeaderMemory memory() {
        ccsds123::HeaderMemory memory;
        memory.bands = {bands.data(), bands.size()};
        memory.accumulator_table = {accumulator_table.data(), accumulator_table.size()};
        memory.tables = {tables.data(), tables.size()};
        memory.table_elements = {table_elements.data(), table_elements.size()};
        memory.supplied = supplied;
        return memory;
    }
};

/// The largest number of elements that the run allocates for any one array.
inline constexpr std::uint64_t kLargestArray = std::uint64_t{1} << 26U;

/// @return side information that declares every omittable table as supplied.
inline ccsds123::SideInformation every_table() {
    return {.weight_init = true,
            .weight_exponent_offsets = true,
            .damping = true,
            .offsets = true,
            .accumulator_init = true};
}

/// Allocates the memory of a header and reads it. The values of Header::bands and of the
/// accumulator table that are already there are kept as side information.
///
/// @param[in] compressed a compressed image, its header alone, or any bytes.
/// @param[in,out] header the memory and, on success, the parameters.
/// @return nothing, or the error of the library; InsufficientMemory also when the header asks for
///         more than kLargestArray elements.
inline std::expected<void, ccsds123::Error> read_header(std::span<const std::uint8_t> compressed,
                                                        Header &header) {
    const std::expected<ccsds123::HeaderSizes, ccsds123::Error> sizes =
        ccsds123::read_sizes(compressed);
    if (!sizes.has_value()) {
        return std::unexpected(sizes.error());
    }
    if ((*sizes).supplementary_element_count > kLargestArray) {
        return std::unexpected(ccsds123::Error::InsufficientMemory);
    }
    header.bands.resize((*sizes).image.nz);
    header.accumulator_table.resize((*sizes).image.nz);
    header.tables.resize((*sizes).supplementary_table_count);
    header.table_elements.resize(static_cast<std::size_t>((*sizes).supplementary_element_count));
    return ccsds123::read_parameters(compressed, header.memory(), header.params);
}

/// Writes the header of parameters that were read.
///
/// @param[in] params valid parameters.
/// @return the header bytes.
inline Bytes written_header(const ccsds123::Parameters &params) {
    ccsds123::PackerSink counter({});
    ccsds123::write_header(params.image, params.predictor, params.encoding, params.header, counter);
    Bytes bytes(static_cast<std::size_t>(counter.bit_count() / 8U));
    ccsds123::PackerSink sink(bytes);
    ccsds123::write_header(params.image, params.predictor, params.encoding, params.header, sink);
    sink.finish();
    return bytes;
}

/// @param[in] one first byte string.
/// @param[in] other second byte string.
/// @return a description of where they differ.
inline std::string difference(std::span<const std::uint8_t> one,
                              std::span<const std::uint8_t> other) {
    const std::size_t common_size = std::min(one.size(), other.size());
    std::size_t at = 0;
    while (at < common_size && one[at] == other[at]) {
        ++at;
    }
    return "sizes " + std::to_string(one.size()) + " and " + std::to_string(other.size()) +
           ", first difference at byte " + std::to_string(at);
}

/// The working memory of one call of the library.
struct Buffers {
    std::vector<ccsds123::Sample> representatives;
    std::vector<ccsds123::Sample> central_differences;
    std::vector<ccsds123::WeightVector> weights;
    std::vector<ccsds123::ErrorLimitPair> error_limits;
    std::vector<ccsds123::SampleAdaptiveBandState> sample_adaptive_states;
    std::vector<ccsds123::HybridEncoderState> hybrid_encoder_states;
    std::vector<std::uint64_t> hybrid_accumulators;
    std::vector<std::uint32_t> hybrid_values;

    /// @param[in] sizes the sizes that the library asks for.
    /// @return the workspace of these arrays.
    ccsds123::Workspace workspace(const ccsds123::WorkspaceSizes &sizes) {
        representatives.resize(sizes.representatives);
        central_differences.resize(sizes.central_differences);
        weights.resize(sizes.weights);
        error_limits.resize(sizes.error_limits);
        sample_adaptive_states.resize(sizes.sample_adaptive_states);
        hybrid_encoder_states.resize(sizes.hybrid_encoder_states);
        hybrid_accumulators.resize(sizes.hybrid_accumulators);
        hybrid_values.resize(sizes.hybrid_values);
        return {.representatives = representatives,
                .central_differences = central_differences,
                .weights = weights,
                .error_limits = error_limits,
                .sample_adaptive_states = sample_adaptive_states,
                .hybrid_encoder_states = hybrid_encoder_states,
                .hybrid_accumulators = hybrid_accumulators,
                .hybrid_values = hybrid_values};
    }
};

/// The periodic error limit values of an image.
struct Limits {
    std::vector<std::uint16_t> absolute;
    std::vector<std::uint16_t> relative;
};

/// What decompression gives.
struct Decoded {
    Bytes raw;
    Limits limits;
    std::vector<std::uint64_t> hybrid_accumulators;
};

/// Decompresses a compressed image.
///
/// @param[in] compressed the compressed image.
/// @param[in,out] header its header, read with its side information.
/// @param[in] format the format of the raw image to produce.
/// @return the results; or the error of the library; InsufficientMemory also when the image needs
///         arrays above kLargestArray.
inline std::expected<Decoded, ccsds123::Error>
decompress_image(std::span<const std::uint8_t> compressed, Header &header,
                 const ccsds123::RawFormat &format) {
    const auto sizes = ccsds123::decompression_sizes(header.params);
    if (!sizes.has_value()) {
        return std::unexpected(sizes.error());
    }
    const ccsds123::ImageParams &image = header.params.image;
    const std::uint64_t samples = std::uint64_t{image.nx} * image.ny * image.nz;
    if (samples > kLargestArray) {
        return std::unexpected(ccsds123::Error::InsufficientMemory);
    }
    Decoded decoded;
    decoded.raw.resize(static_cast<std::size_t>(ccsds123::raw_image_size(image, format)));
    decoded.limits.absolute.resize(static_cast<std::size_t>((*sizes).limits.absolute));
    decoded.limits.relative.resize(static_cast<std::size_t>((*sizes).limits.relative));
    Buffers buffers;
    const ccsds123::Workspace workspace = buffers.workspace((*sizes).workspace);
    const auto result = ccsds123::decompress(
        compressed, header.memory(), format, workspace, decoded.raw,
        {.absolute = decoded.limits.absolute, .relative = decoded.limits.relative});
    if (!result.has_value()) {
        return std::unexpected(result.error());
    }
    decoded.hybrid_accumulators = std::move(buffers.hybrid_accumulators);
    return decoded;
}

/// Compresses a raw image.
///
/// @param[in] params the parameters, hybrid initial accumulators included.
/// @param[in] raw the raw image.
/// @param[in] format its format.
/// @param[in] limits the periodic error limit values.
/// @return the compressed image, or the error of the library.
inline std::expected<Bytes, ccsds123::Error> compress_image(const ccsds123::Parameters &params,
                                                            std::span<const std::uint8_t> raw,
                                                            const ccsds123::RawFormat &format,
                                                            const Limits &limits) {
    const auto sizes = ccsds123::compression_sizes(params);
    if (!sizes.has_value()) {
        return std::unexpected(sizes.error());
    }
    Bytes compressed(static_cast<std::size_t>((*sizes).compressed_bytes));
    Buffers buffers;
    const ccsds123::Workspace workspace = buffers.workspace((*sizes).workspace);
    const auto size =
        ccsds123::compress(params, raw, format, workspace, compressed,
                           {.absolute = limits.absolute, .relative = limits.relative});
    if (!size.has_value()) {
        return std::unexpected(size.error());
    }
    compressed.resize(*size);
    return compressed;
}

/// Runs the predictor of the compressor over the original image and checks two things that the
/// raw images alone allow: every decompressed sample is the reconstructed sample of the
/// compressor, and it differs from the original one by no more than the error limits allow. The
/// bound is computed here, from the error limits that the caller gives, equations (42) to (45) of
/// the standard; of the predictor it uses only the predicted sample.
class ErrorBoundCheck {
  public:
    /// @param[in] params the parameters of the image.
    /// @param[in] format the format of both raw images.
    /// @param[in] original the raw image that was compressed.
    /// @param[in] decoded the decompressed raw image.
    /// @param[in] limits the periodic error limit values.
    /// @param[out] mapped_indices receives delta_z(t) at index (z, y, x) in BSQ order.
    /// @return an empty string when both hold, else what does not.
    static std::string run(const ccsds123::Parameters &params, const ccsds123::RawFormat &format,
                           std::span<const std::uint8_t> original,
                           std::span<const std::uint8_t> decoded, const Limits &limits,
                           std::vector<std::uint32_t> &mapped_indices) {
        using namespace ccsds123;
        const ImageParams &image = params.image;
        const PredictorMemoryLayout layout = make_predictor_memory_layout(
            image, params.predictor.prediction_bands, params.encoding.order);
        Buffers buffers;
        WorkspaceSizes sizes;
        sizes.representatives = window_size(layout.representatives, layout.nx);
        sizes.central_differences = window_size(layout.central_differences, layout.nx);
        sizes.weights = layout.weight_count;
        sizes.error_limits = layout.error_limit_count;
        const Workspace workspace = buffers.workspace(sizes);
        Predictor<> predictor;
        if (predictor.init(image, params.predictor, params.encoding.order,
                           internal::predictor_memory(workspace)) != Status::Ok) {
            return "the predictor refuses the parameters";
        }
        const SequenceParams sequence =
            make_sequence_params(image, params.predictor, params.encoding);
        const internal::LimitTables tables(
            sequence, {.absolute = limits.absolute, .relative = limits.relative});
        const internal::RawImageSource source(image, format, original);
        const internal::RawImageSource result(image, format, decoded);
        ErrorBoundCheck bound(params);
        mapped_indices.assign(std::size_t{image.nx} * image.ny * image.nz, 0U);
        SequenceCursor cursor(sequence);
        do {
            const Slot &slot = cursor.slot();
            if (slot.kind != SlotKind::MappedIndex) {
                const std::uint32_t value = tables.read(slot);
                bound.set(slot, value);
                if (predictor.set_error_limit(slot.kind, slot.at.z, value) != Status::Ok) {
                    return "the predictor refuses an error limit";
                }
                continue;
            }
            SampleValues values;
            const Sample sample = source.read(slot.at);
            if (predictor.compress(slot.at, sample, values) != Status::Ok) {
                return "the predictor refuses a sample";
            }
            mapped_indices[static_cast<std::size_t>(
                raw_sample_index(image, SampleLayout::Bsq, slot.at))] = values.mapped_index;
            const Sample reconstructed = result.read(slot.at);
            const std::string where = " at z=" + std::to_string(slot.at.z) +
                                      " y=" + std::to_string(slot.at.y) +
                                      " x=" + std::to_string(slot.at.x);
            if (reconstructed != values.reconstructed) {
                return "decompressed " + std::to_string(reconstructed) +
                       ", the compressor reconstructs " + std::to_string(values.reconstructed) +
                       where;
            }
            const std::uint64_t allowed = bound.of(slot.at, values.prediction.predicted);
            const Sample error = sample - reconstructed;
            if (static_cast<std::uint64_t>(error < 0 ? -error : error) > allowed) {
                return "error " + std::to_string(error) + " above the limit " +
                       std::to_string(allowed) + where;
            }
        } while (cursor.advance());
        return {};
    }

  private:
    explicit ErrorBoundCheck(const ccsds123::Parameters &params)
        : fidelity_(params.predictor.fidelity), depth_(params.image.dynamic_range),
          absolute_(params.image.nz), relative_(params.image.nz) {
        using Assignment = ccsds123::ErrorLimitAssignment;
        for (std::uint32_t z = 0; z < params.image.nz; ++z) {
            absolute_[z] = fidelity_.absolute.assignment == Assignment::BandDependent
                               ? params.predictor.bands[z].absolute_error_limit
                               : fidelity_.absolute.constant;
            relative_[z] = fidelity_.relative.assignment == Assignment::BandDependent
                               ? params.predictor.bands[z].relative_error_limit
                               : fidelity_.relative.constant;
        }
    }

    /// Takes a periodic error limit value into force. @req 4.8.2.4
    void set(const ccsds123::Slot &slot, std::uint32_t value) {
        const bool absolute = slot.kind == ccsds123::SlotKind::AbsoluteErrorLimit;
        const bool per_band = (absolute ? fidelity_.absolute : fidelity_.relative).assignment ==
                              ccsds123::ErrorLimitAssignment::BandDependent;
        std::vector<std::uint32_t> &values = absolute ? absolute_ : relative_;
        if (per_band) {
            values[slot.at.z] = value;
        } else {
            std::fill(values.begin(), values.end(), value);
        }
    }

    /// @return the largest error that the limits allow for a sample.
    [[nodiscard]] std::uint64_t of(const ccsds123::Position &at, ccsds123::Sample predicted) const {
        using Method = ccsds123::FidelityMethod;
        if (fidelity_.method == Method::Lossless || (at.y == 0U && at.x == 0U)) {
            return 0U; // the first sample of a band is not quantized, equation (41)
        }
        const auto magnitude = static_cast<std::uint64_t>(predicted < 0 ? -predicted : predicted);
        const std::uint64_t relative = (relative_[at.z] * magnitude) >> depth_;
        if (fidelity_.method == Method::AbsoluteOnly) {
            return absolute_[at.z];
        }
        if (fidelity_.method == Method::RelativeOnly) {
            return relative;
        }
        return std::min<std::uint64_t>(absolute_[at.z], relative);
    }

    ccsds123::FidelityParams fidelity_;
    unsigned depth_;
    std::vector<std::uint32_t> absolute_;
    std::vector<std::uint32_t> relative_;
};

} // namespace verify123

#endif // CCSDS123X0B2_MAIN_VERIFY_SUPPORT_HPP
