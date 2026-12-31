#include "verified_batch.h"

#include "base/kernel.h"

#include <algorithm>
#include <set>

namespace novaclr::aot {

bool operator<(const ScalarKey& a, const ScalarKey& b) noexcept {
    return a.image == b.image ? a.token < b.token : a.image < b.image;
}

namespace {

void verify_header(const BatchHeader& expected, const BatchHeader& emitted) {
#if !defined(_WIN64) || !(defined(_M_X64) || defined(__x86_64__)) || defined(_M_ARM64EC)
    throw Failure{Error::Unsupported, "scalar package requires a Windows x64 host"};
#endif
    if (expected.target != win_x64 || emitted.target != win_x64) {
        throw Failure{Error::Unsupported, "unsupported scalar package target"};
    }
    if (expected.protocol != scalar_protocol || emitted.protocol != scalar_protocol) {
        throw Failure{Error::Unsupported, "unsupported scalar package protocol"};
    }
    if (expected.capabilities == Digest{} || expected.capabilities != emitted.capabilities) {
        throw Failure{Error::ResolutionFailed, "scalar package capabilities do not match"};
    }
}

[[noreturn]] void reject(Error code, const char* reason, const ScalarKey& key) {
    throw Failure{code, reason, unknown_offset, unknown_offset, key.token};
}

bool same_key(const ScalarKey& a, const ScalarKey& b) noexcept {
    return a.token == b.token && a.image == b.image;
}

}  // namespace

void VerifiedBatch::publish(const BatchHeader& expected, const std::vector<ScalarBinding>& checked,
    const BatchHeader& emitted, const std::vector<LinkedScalar>& linked) {
    if (!entries_.empty()) {
        throw Failure{Error::WrongState, "scalar package already published"};
    }
    verify_header(expected, emitted);
    if (checked.empty() || checked.size() != linked.size()) {
        throw Failure{Error::ResolutionFailed, "missing or extra scalar package entries"};
    }

    std::map<ScalarKey, const ScalarBinding*> required;
    std::set<std::uint32_t> symbols;
    for (const auto& row : checked) {
        if (row.key.image == Digest{} || (row.key.token >> 24) != 0x06 ||
            (row.key.token & 0x00ffffffu) == 0) {
            reject(Error::BadImage, "invalid scalar MethodDef identity", row.key);
        }
        if (!required.emplace(row.key, &row).second || !symbols.insert(row.symbol).second) {
            reject(Error::BadImage, "duplicate scalar method or symbol", row.key);
        }
    }

    // Compare each linked row against the independent requirements. Checking
    // membership in the complete index handles forward edges and cycles.
    std::map<ScalarKey, ScalarEntry> staged;
    for (const auto& artifact : linked) {
        const auto& row = artifact.binding;
        const auto match = required.find(row.key);
        if (match == required.end() || !artifact.entry) {
            reject(Error::ResolutionFailed, "unbound scalar entry", row.key);
        }
        const auto& source = *match->second;
        if (row.arity != source.arity || row.symbol != source.symbol) {
            reject(Error::BadImage, "scalar signature or symbol mismatch", row.key);
        }
        const auto& edges = row.dependencies;
        if (!std::equal(edges.begin(), edges.end(), source.dependencies.begin(),
                source.dependencies.end(), same_key)) {
            reject(Error::BadImage, "scalar hard dependency mismatch", row.key);
        }
        for (std::size_t i = 0; i < edges.size(); ++i) {
            if (i != 0 && !(edges[i - 1] < edges[i])) {
                reject(Error::BadImage, "noncanonical scalar dependency list", row.key);
            }
            if (required.find(edges[i]) == required.end()) {
                reject(Error::ResolutionFailed, "unresolved scalar hard dependency", row.key);
            }
        }
        if (!staged.emplace(row.key, artifact.entry).second) {
            reject(Error::BadImage, "duplicate linked scalar method", row.key);
        }
    }
    // Equal cardinality plus unique, matched keys proves total coverage.
    entries_.swap(staged);
}

ScalarEntry VerifiedBatch::find(const ScalarKey& key) const noexcept {
    const auto it = entries_.find(key);
    return it == entries_.end() ? nullptr : it->second;
}

}  // namespace novaclr::aot
