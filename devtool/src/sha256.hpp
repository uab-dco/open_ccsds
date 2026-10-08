// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Small SHA-256 (FIPS 180-4) for tools that name files by the hash of their content. Tool
// code, not library code: the STL is used, and nothing in a project's src/ may depend on it.
#ifndef DCO_SHA256_HPP
#define DCO_SHA256_HPP

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace dco {

namespace internal {

inline constexpr std::array<std::uint32_t, 64> kSha256Round = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U,
    0xab1c5ed5U, 0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU,
    0x9bdc06a7U, 0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU,
    0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
    0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
    0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U, 0xa2bfe8a1U, 0xa81a664bU,
    0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U,
    0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U,
    0xc67178f2U};

/// Processes one 64-byte block.
///
/// @param[in,out] state the eight hash words, updated.
/// @param[in] block exactly 64 bytes.
inline void sha256_block(std::array<std::uint32_t, 8> &state,
                         std::span<const std::uint8_t, 64> block) {
    std::array<std::uint32_t, 64> w{};
    for (std::size_t i = 0; i < 16; ++i) {
        w[i] = (static_cast<std::uint32_t>(block[4 * i]) << 24U) |
               (static_cast<std::uint32_t>(block[4 * i + 1]) << 16U) |
               (static_cast<std::uint32_t>(block[4 * i + 2]) << 8U) |
               static_cast<std::uint32_t>(block[4 * i + 3]);
    }
    for (std::size_t i = 16; i < 64; ++i) {
        const std::uint32_t s0 =
            std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ (w[i - 15] >> 3U);
        const std::uint32_t s1 =
            std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ (w[i - 2] >> 10U);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    std::array<std::uint32_t, 8> v = state;
    for (std::size_t i = 0; i < 64; ++i) {
        const std::uint32_t s1 = std::rotr(v[4], 6) ^ std::rotr(v[4], 11) ^ std::rotr(v[4], 25);
        const std::uint32_t choose = (v[4] & v[5]) ^ (~v[4] & v[6]);
        const std::uint32_t t1 = v[7] + s1 + choose + kSha256Round[i] + w[i];
        const std::uint32_t s0 = std::rotr(v[0], 2) ^ std::rotr(v[0], 13) ^ std::rotr(v[0], 22);
        const std::uint32_t majority = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]);
        const std::uint32_t t2 = s0 + majority;
        v = {t1 + t2, v[0], v[1], v[2], v[3] + t1, v[4], v[5], v[6]};
    }
    for (std::size_t i = 0; i < 8; ++i) {
        state[i] += v[i];
    }
}

/// Hashes the final one or two blocks: the remaining bytes, a 0x80 byte, zeros, and the message
/// length in bits as 64 bits big endian.
///
/// @param[in,out] state the eight hash words, updated.
/// @param[in] rest the bytes left after the whole blocks, fewer than 64.
/// @param[in] total_size the size of the whole message in bytes.
inline void sha256_finish(std::array<std::uint32_t, 8> &state, std::span<const std::uint8_t> rest,
                          std::size_t total_size) {
    std::array<std::uint8_t, 128> tail{};
    std::ranges::copy(rest, tail.begin());
    tail[rest.size()] = 0x80U;
    const std::size_t tail_size = rest.size() < 56 ? 64 : 128;
    const std::uint64_t bit_length = static_cast<std::uint64_t>(total_size) * 8U;
    for (std::size_t i = 0; i < 8; ++i) {
        tail[tail_size - 1 - i] = static_cast<std::uint8_t>(bit_length >> (8U * i));
    }
    sha256_block(state, std::span<const std::uint8_t, 64>(tail.data(), 64));
    if (tail_size == 128) {
        sha256_block(state, std::span<const std::uint8_t, 64>(tail.data() + 64, 64));
    }
}

/// @param[in] state the eight hash words.
/// @return the digest as 64 lowercase hexadecimal characters.
inline std::string sha256_to_hex(const std::array<std::uint32_t, 8> &state) {
    static constexpr std::string_view kDigits = "0123456789abcdef";
    std::string hex;
    for (const std::uint32_t word : state) {
        for (unsigned shift = 32; shift > 0; shift -= 4) {
            hex.push_back(kDigits[(word >> (shift - 4U)) & 0xFU]);
        }
    }
    return hex;
}

} // namespace internal

/// SHA-256 of a byte sequence.
///
/// @param[in] data the bytes to hash; may be empty.
/// @return the digest as 64 lowercase hexadecimal characters.
inline std::string sha256_hex(std::span<const std::uint8_t> data) {
    std::array<std::uint32_t, 8> state = {0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
                                          0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U};
    std::size_t done = 0;
    for (; data.size() - done >= 64; done += 64) {
        internal::sha256_block(state, data.subspan(done).first<64>());
    }
    internal::sha256_finish(state, data.subspan(done), data.size());
    return internal::sha256_to_hex(state);
}

} // namespace dco

#endif // DCO_SHA256_HPP
