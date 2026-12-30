#include "nirqoba/NVE/ProofCrypto.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace nirq::nve::proof {
namespace {

constexpr std::array<std::uint32_t, 64> kSha256RoundConstants = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
};

constexpr std::uint32_t rotr(std::uint32_t x, std::uint32_t n) noexcept {
    return (x >> n) | (x << (32u - n));
}

constexpr std::uint32_t ch(std::uint32_t x, std::uint32_t y, std::uint32_t z) noexcept {
    return (x & y) ^ (~x & z);
}

constexpr std::uint32_t maj(std::uint32_t x, std::uint32_t y, std::uint32_t z) noexcept {
    return (x & y) ^ (x & z) ^ (y & z);
}

constexpr std::uint32_t big_sigma0(std::uint32_t x) noexcept {
    return rotr(x, 2u) ^ rotr(x, 13u) ^ rotr(x, 22u);
}

constexpr std::uint32_t big_sigma1(std::uint32_t x) noexcept {
    return rotr(x, 6u) ^ rotr(x, 11u) ^ rotr(x, 25u);
}

constexpr std::uint32_t small_sigma0(std::uint32_t x) noexcept {
    return rotr(x, 7u) ^ rotr(x, 18u) ^ (x >> 3u);
}

constexpr std::uint32_t small_sigma1(std::uint32_t x) noexcept {
    return rotr(x, 17u) ^ rotr(x, 19u) ^ (x >> 10u);
}

std::uint32_t read_be32(const unsigned char* p) noexcept {
    return (static_cast<std::uint32_t>(p[0]) << 24u) |
           (static_cast<std::uint32_t>(p[1]) << 16u) |
           (static_cast<std::uint32_t>(p[2]) << 8u) |
           static_cast<std::uint32_t>(p[3]);
}

void compress_block(std::array<std::uint32_t, 8>& state, const unsigned char* block) noexcept {
    std::array<std::uint32_t, 64> w{};
    for (std::size_t i = 0; i < 16; ++i) {
        w[i] = read_be32(block + i * 4);
    }
    for (std::size_t i = 16; i < 64; ++i) {
        w[i] = small_sigma1(w[i - 2]) + w[i - 7] + small_sigma0(w[i - 15]) + w[i - 16];
    }

    std::uint32_t a = state[0];
    std::uint32_t b = state[1];
    std::uint32_t c = state[2];
    std::uint32_t d = state[3];
    std::uint32_t e = state[4];
    std::uint32_t f = state[5];
    std::uint32_t g = state[6];
    std::uint32_t h = state[7];

    for (std::size_t i = 0; i < 64; ++i) {
        const std::uint32_t t1 = h + big_sigma1(e) + ch(e, f, g) + kSha256RoundConstants[i] + w[i];
        const std::uint32_t t2 = big_sigma0(a) + maj(a, b, c);
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

} // namespace

Sha256::Sha256()
    : state_{0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
             0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u},
      buffer_{} {}

void Sha256::compress(const unsigned char* block) {
    compress_block(state_, block);
}

void Sha256::update(const void* data, std::size_t length) {
    if (finalized_ || length == 0) return;
    const auto* bytes = static_cast<const unsigned char*>(data);
    if (bytes == nullptr) return;
    total_bytes_ += static_cast<std::uint64_t>(length);
    std::size_t offset = 0;
    if (buffer_len_ != 0) {
        const std::size_t copy = length < (64 - buffer_len_) ? length : (64 - buffer_len_);
        std::memcpy(buffer_.data() + buffer_len_, bytes, copy);
        buffer_len_ += copy;
        offset += copy;
        if (buffer_len_ == 64) {
            compress(buffer_.data());
            buffer_len_ = 0;
        }
    }
    while (offset + 64 <= length) {
        compress(bytes + offset);
        offset += 64;
    }
    if (offset < length) {
        const std::size_t rest = length - offset;
        std::memcpy(buffer_.data(), bytes + offset, rest);
        buffer_len_ = rest;
    }
}

std::string Sha256::hex_digest() {
    if (finalized_) return {};
    finalized_ = true;
    buffer_[buffer_len_] = 0x80u;
    ++buffer_len_;
    if (buffer_len_ > 56) {
        while (buffer_len_ < 64) buffer_[buffer_len_++] = 0u;
        compress(buffer_.data());
        buffer_len_ = 0;
    }
    while (buffer_len_ < 56) buffer_[buffer_len_++] = 0u;
    const std::uint64_t bit_len = total_bytes_ * 8u;
    for (std::size_t i = 0; i < 8; ++i) {
        buffer_[56 + i] = static_cast<unsigned char>((bit_len >> (56u - i * 8u)) & 0xffu);
    }
    compress(buffer_.data());

    static constexpr char kHexDigits[] = "0123456789abcdef";
    std::string out;
    out.resize(64);
    for (std::size_t i = 0; i < 8; ++i) {
        const std::uint32_t word = state_[i];
        out[i * 8 + 0] = kHexDigits[(word >> 28u) & 0x0fu];
        out[i * 8 + 1] = kHexDigits[(word >> 24u) & 0x0fu];
        out[i * 8 + 2] = kHexDigits[(word >> 20u) & 0x0fu];
        out[i * 8 + 3] = kHexDigits[(word >> 16u) & 0x0fu];
        out[i * 8 + 4] = kHexDigits[(word >> 12u) & 0x0fu];
        out[i * 8 + 5] = kHexDigits[(word >> 8u) & 0x0fu];
        out[i * 8 + 6] = kHexDigits[(word >> 4u) & 0x0fu];
        out[i * 8 + 7] = kHexDigits[word & 0x0fu];
    }
    return out;
}

std::string sha256_hex(std::string_view input) {
    Sha256 hasher;
    hasher.update(input);
    return hasher.hex_digest();
}

bool constant_time_equal(std::string_view a, std::string_view b) {
    std::size_t diff = a.size() ^ b.size();
    const std::size_t max_len = a.size() > b.size() ? a.size() : b.size();
    for (std::size_t i = 0; i < max_len; ++i) {
        const unsigned char ca = (i < a.size()) ? static_cast<unsigned char>(a[i]) : 0u;
        const unsigned char cb = (i < b.size()) ? static_cast<unsigned char>(b[i]) : 0u;
        diff |= static_cast<std::size_t>(ca ^ cb);
    }
    return diff == 0;
}

} // namespace nirq::nve::proof
