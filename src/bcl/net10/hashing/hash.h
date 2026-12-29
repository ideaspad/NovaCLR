#ifndef NOVACLR_BCL_NET10_HASHING_HASH_H
#define NOVACLR_BCL_NET10_HASHING_HASH_H

#include <cstddef>
#include <cstdint>

namespace novaclr::bcl::hashing {

enum class Algorithm { Sha256, Sha384, Sha512 };
enum class Status {
    Success, UnsupportedPlatform, UnsupportedAlgorithm, InvalidInput,
    DestinationTooSmall, Disposed, ProviderFailure
};

// Internal service for unkeyed byte spans. One caller at a time per instance.
// On failure, output bytes are untouched and written is zero.
class IncrementalHash final {
public:
    explicit IncrementalHash(Algorithm algorithm) noexcept;
    ~IncrementalHash();
    IncrementalHash(const IncrementalHash&) = delete;
    IncrementalHash& operator=(const IncrementalHash&) = delete;

    Status status() const noexcept { return status_; }
    size_t digest_size() const noexcept { return size_; }
    Status append(const uint8_t* input, size_t length) noexcept;
    Status get_current_hash(uint8_t* destination, size_t capacity, size_t& written) const noexcept;
    Status get_hash_and_reset(uint8_t* destination, size_t capacity, size_t& written) noexcept;
    void dispose() noexcept;

private:
#if defined(_WIN32) && !defined(NOVACLR_HASHING_NO_PROVIDER)
    Status fail() noexcept;
    Status ensure_hash() noexcept;
    void* provider_ = nullptr;
    void* hash_ = nullptr;
#endif
    size_t size_ = 0;
    Status status_ = Status::UnsupportedPlatform;
};

Status hash_data(Algorithm algorithm, const uint8_t* input, size_t length,
                 uint8_t* destination, size_t capacity, size_t& written) noexcept;

}  // namespace novaclr::bcl::hashing

#endif
