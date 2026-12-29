#include "bcl/net10/hashing/hash.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <string>
#include <type_traits>

namespace {

using namespace novaclr::bcl::hashing;
using Buffer = std::array<uint8_t, 72>;
static_assert(!std::is_copy_constructible_v<IncrementalHash>);
static_assert(!std::is_move_constructible_v<IncrementalHash>);

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); \
        return false; \
    } \
} while (0)

#if defined(_WIN32) && !defined(NOVACLR_HASHING_NO_PROVIDER)
bool matches(const Buffer& bytes, size_t written, const std::string& expected) {
    constexpr char digits[] = "0123456789ABCDEF";
    CHECK(written <= bytes.size() && written * 2 == expected.size());
    for (size_t i = 0; i < written; ++i) {
        CHECK(digits[bytes[i] >> 4] == expected[2 * i]);
        CHECK(digits[bytes[i] & 15u] == expected[2 * i + 1]);
    }
    for (size_t i = written; i < bytes.size(); ++i) {
        CHECK(bytes[i] == 0xa5);
    }
    return true;
}

bool check_algorithm(std::ifstream& oracle, Algorithm algorithm, const char* name, size_t size) {
    IncrementalHash stream(algorithm);
    CHECK(stream.status() == Status::Success && stream.digest_size() == size);
    const std::array<std::string, 5> messages{{
        "", "abc", "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
        "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmn"
        "hijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu",
        std::string(1000000, 'a')
    }};
    std::string algorithm_name, empty;
    size_t written = 123;
    Buffer out;
    out.fill(0xa5);
    const auto sentinel = out;
    for (size_t i = 0; i < messages.size(); ++i) {
        std::string prefix, digest;
        size_t index, length;
        CHECK(oracle >> algorithm_name >> index >> length >> prefix >> digest);
        CHECK(algorithm_name == name && i == index && length == messages[i].size());
        if (!i) {
            empty = digest;
        }
        const auto* input = length ? reinterpret_cast<const uint8_t*>(messages[i].data()) : nullptr;
        CHECK(hash_data(algorithm, input, length, out.data(), size - 1, written) == Status::DestinationTooSmall);
        CHECK(out == sentinel && written == 0);
        CHECK(hash_data(algorithm, input, length, out.data(), size, written) == Status::Success);
        CHECK(matches(out, written, digest));

        // A new message starts immediately after the preceding reset.
        out = sentinel;
        CHECK(stream.get_current_hash(out.data(), out.size(), written) == Status::Success);
        CHECK(matches(out, written, empty));
        CHECK(stream.append(nullptr, 0) == Status::Success);
        const size_t middle = length / 2;
        CHECK(stream.append(input, middle) == Status::Success);
        CHECK(stream.get_current_hash(out.data(), out.size(), written) == Status::Success);
        CHECK(matches(out, written, prefix));
        CHECK(stream.append(nullptr, 1) == Status::InvalidInput);
        CHECK(stream.append(input, SIZE_MAX) == Status::InvalidInput);
        for (size_t at = middle; at < length;) {
            const size_t chunk = std::min<size_t>(length - at, 127);
            CHECK(stream.append(input + at, chunk) == Status::Success);
            at += chunk;
        }
        out = sentinel;
        CHECK(stream.get_current_hash(out.data(), size - 1, written) == Status::DestinationTooSmall);
        CHECK(written == 0 && out == sentinel);
        CHECK(stream.get_hash_and_reset(out.data(), size - 1, written) == Status::DestinationTooSmall);
        CHECK(written == 0 && out == sentinel);
        CHECK(stream.get_hash_and_reset(nullptr, size, written) == Status::InvalidInput);
        CHECK(stream.get_current_hash(out.data(), SIZE_MAX, written) == Status::InvalidInput);
        CHECK(written == 0 && out == sentinel);
        CHECK(stream.get_current_hash(out.data(), out.size(), written) == Status::Success);
        CHECK(matches(out, written, digest));
        out = sentinel;
        CHECK(stream.get_hash_and_reset(out.data(), out.size(), written) == Status::Success);
        CHECK(matches(out, written, digest));
        out = sentinel;
    }

    std::string disposed;
    CHECK(oracle >> algorithm_name >> disposed);
    CHECK(algorithm_name == name && disposed == "disposed");
    CHECK(stream.append(reinterpret_cast<const uint8_t*>("abc"), 3) == Status::Success);
    stream.dispose();
    stream.dispose();
    CHECK(stream.status() == Status::Disposed);
    CHECK(stream.append(nullptr, 0) == Status::Disposed);
    CHECK(stream.get_hash_and_reset(out.data(), size, written) == Status::Disposed);
    CHECK(stream.get_current_hash(out.data(), size, written) == Status::Disposed);
    CHECK(out == sentinel && written == 0);
    CHECK(hash_data(algorithm, nullptr, 1, out.data(), size, written) == Status::InvalidInput);
    CHECK(hash_data(algorithm, nullptr, 0, nullptr, size, written) == Status::InvalidInput);
    CHECK(hash_data(algorithm, nullptr, 0, nullptr, 0, written) == Status::DestinationTooSmall);
    CHECK(out == sentinel && written == 0);
    return true;
}

bool run(const char* path) {
    std::ifstream oracle(path);
    CHECK(oracle);
    CHECK(check_algorithm(oracle, Algorithm::Sha256, "SHA256", 32));
    CHECK(check_algorithm(oracle, Algorithm::Sha384, "SHA384", 48));
    CHECK(check_algorithm(oracle, Algorithm::Sha512, "SHA512", 64));
    std::string extra;
    CHECK(!(oracle >> extra) && oracle.eof());
    Buffer out{};
    size_t written = 123;
    CHECK(hash_data(static_cast<Algorithm>(-1), nullptr, 0, out.data(), out.size(), written) ==
          Status::UnsupportedAlgorithm);
    CHECK(written == 0 && out == Buffer{});
    std::puts("Windows BCrypt: 15 public SHA-2 vectors and 3 disposal records match Microsoft .NET");
    return true;
}
#else
bool run() {
    for (auto algorithm : {Algorithm::Sha256, Algorithm::Sha384, Algorithm::Sha512}) {
        IncrementalHash hash(algorithm);
        Buffer out{};
        size_t written = 123;
        CHECK(hash.status() == Status::UnsupportedPlatform);
        CHECK(hash.append(nullptr, 0) == Status::UnsupportedPlatform);
        CHECK(hash.get_current_hash(out.data(), out.size(), written) == Status::UnsupportedPlatform);
        CHECK(hash.get_hash_and_reset(out.data(), out.size(), written) == Status::UnsupportedPlatform);
        CHECK(hash_data(algorithm, nullptr, 0, out.data(), out.size(), written) == Status::UnsupportedPlatform);
        CHECK(out == Buffer{} && !written);
    }
    return true;
}
#endif

}  // namespace

#if defined(_WIN32) && !defined(NOVACLR_HASHING_NO_PROVIDER)
int main(int argc, char** argv) {
    return argc == 2 && run(argv[1]) ? 0 : 1;
}
#else
int main() {
    return run() ? 0 : 1;
}
#endif
