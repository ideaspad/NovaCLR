#include "bcl/net10/hashing/hash.h"

#if defined(_WIN32) && !defined(NOVACLR_HASHING_NO_PROVIDER)
#define NOVACLR_HASHING_BCRYPT
#include <windows.h>
#include <bcrypt.h>

#include <array>
#include <cstring>
#endif

namespace novaclr::bcl::hashing {

namespace {

Status validate(const IncrementalHash& hash, const uint8_t* destination, size_t capacity) noexcept {
    if (hash.status() != Status::Success) {
        return hash.status();
    }
    if (capacity > INT32_MAX || (!destination && capacity)) {
        return Status::InvalidInput;
    }
    return capacity < hash.digest_size() ? Status::DestinationTooSmall : Status::Success;
}

#ifdef NOVACLR_HASHING_BCRYPT
// Consumes a private hash handle. The provider must outlive this call.
Status finish(BCRYPT_HASH_HANDLE hash, size_t size, uint8_t* destination, size_t& written) noexcept {
    std::array<uint8_t, 64> digest{};
    const auto status = BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(size), 0);
    const auto closed = BCryptDestroyHash(hash);
    if (!BCRYPT_SUCCESS(status) || !BCRYPT_SUCCESS(closed)) {
        return Status::ProviderFailure;
    }
    std::memcpy(destination, digest.data(), size);
    written = size;
    return Status::Success;
}

#endif
}  // namespace

IncrementalHash::IncrementalHash(Algorithm algorithm) noexcept {
#ifdef NOVACLR_HASHING_BCRYPT
    LPCWSTR name;
    switch (algorithm) {
    case Algorithm::Sha256: name = BCRYPT_SHA256_ALGORITHM; size_ = 32; break;
    case Algorithm::Sha384: name = BCRYPT_SHA384_ALGORITHM; size_ = 48; break;
    case Algorithm::Sha512: name = BCRYPT_SHA512_ALGORITHM; size_ = 64; break;
    default: status_ = Status::UnsupportedAlgorithm; return;
    }
    BCRYPT_ALG_HANDLE handle = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&handle, name, nullptr, 0))) {
        status_ = Status::ProviderFailure;
        return;
    }
    provider_ = handle;
    status_ = Status::Success;
#else
    (void)algorithm;
#endif
}

IncrementalHash::~IncrementalHash() {
    dispose();
}

void IncrementalHash::dispose() noexcept {
#ifdef NOVACLR_HASHING_BCRYPT
    if (hash_) {
        BCryptDestroyHash(hash_);
        hash_ = nullptr;
    }
    if (provider_) {
        BCryptCloseAlgorithmProvider(provider_, 0);
        provider_ = nullptr;
    }
#endif
    status_ = Status::Disposed;
}

#ifdef NOVACLR_HASHING_BCRYPT
Status IncrementalHash::fail() noexcept {
    dispose();
    status_ = Status::ProviderFailure;
    return status_;
}

// A null hash represents an empty stream, including after a successful reset.
Status IncrementalHash::ensure_hash() noexcept {
    if (!hash_) {
        BCRYPT_HASH_HANDLE handle = nullptr;
        if (!BCRYPT_SUCCESS(BCryptCreateHash(provider_, &handle, nullptr, 0, nullptr, 0, 0))) {
            return fail();
        }
        hash_ = handle;
    }
    return Status::Success;
}
#endif

Status IncrementalHash::append(const uint8_t* input, size_t length) noexcept {
    if (status_ != Status::Success || !length) {
        return status_;
    }
    // Each operation corresponds to one ReadOnlySpan<byte>.
    if (!input || length > INT32_MAX) {
        return Status::InvalidInput;
    }
#ifdef NOVACLR_HASHING_BCRYPT
    if (ensure_hash() != Status::Success) {
        return status_;
    }
    // BCryptHashData declares its input PUCHAR even though it only reads it.
    const auto result = BCryptHashData(hash_, const_cast<PUCHAR>(input), static_cast<ULONG>(length), 0);
    if (!BCRYPT_SUCCESS(result)) {
        return fail();
    }
#endif
    return status_;
}

Status IncrementalHash::get_current_hash(uint8_t* destination, size_t capacity, size_t& written) const noexcept {
    written = 0;
    const auto valid = validate(*this, destination, capacity);
    if (valid != Status::Success) {
        return valid;
    }
#ifdef NOVACLR_HASHING_BCRYPT
    BCRYPT_HASH_HANDLE snapshot = nullptr;
    const auto result = hash_ ? BCryptDuplicateHash(hash_, &snapshot, nullptr, 0, 0) :
                                BCryptCreateHash(provider_, &snapshot, nullptr, 0, nullptr, 0, 0);
    if (!BCRYPT_SUCCESS(result)) {
        return Status::ProviderFailure;
    }
    return finish(snapshot, size_, destination, written);
#else
    return Status::UnsupportedPlatform;
#endif
}

Status IncrementalHash::get_hash_and_reset(uint8_t* destination, size_t capacity, size_t& written) noexcept {
    written = 0;
    const auto valid = validate(*this, destination, capacity);
    if (valid != Status::Success) {
        return valid;
    }
#ifdef NOVACLR_HASHING_BCRYPT
    if (ensure_hash() != Status::Success) {
        return status_;
    }
    const auto result = finish(hash_, size_, destination, written);
    hash_ = nullptr;
    return result == Status::Success ? result : fail();
#else
    return Status::UnsupportedPlatform;
#endif
}

Status hash_data(Algorithm algorithm, const uint8_t* input, size_t length,
                 uint8_t* destination, size_t capacity, size_t& written) noexcept {
    written = 0;
    IncrementalHash hash(algorithm);
    const auto valid = validate(hash, destination, capacity);
    if (valid != Status::Success) {
        return valid;
    }
    const auto status = hash.append(input, length);
    return status == Status::Success ? hash.get_hash_and_reset(destination, capacity, written) : status;
}

}  // namespace novaclr::bcl::hashing
