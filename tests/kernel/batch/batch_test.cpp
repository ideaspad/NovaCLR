#include "aot/verified_batch.h"
#include "base/kernel.h"

#include <cstdio>
#include <utility>

namespace {

using namespace novaclr;
using namespace novaclr::aot;

// Synthetic package identities and two statically linked test functions.
// This exercises admission and lookup only, not generator correctness.
constexpr ScalarKey first{{1}, 0x06000001};
constexpr ScalarKey second{{2}, 0x06000001};
constexpr ScalarKey last{{2}, 0x06000002};
constexpr ScalarKey absent{{3}, 0x06000001};
constexpr BatchHeader target{{4}};
unsigned calls = 0;

template<std::uint32_t value>
std::uint32_t constant(const std::uint32_t*, std::uint32_t count, std::uint64_t budget,
    std::uint32_t* result, std::uint64_t* steps, std::uint32_t* offset) noexcept {
    ++calls;
    if (count != 0 || !result || !steps || !offset) {
        return 1;
    }
    *steps = budget < 2 ? budget : 2;
    *offset = budget == 0 ? 0 : 1;
    if (budget < 2) {
        return 2;
    }
    *result = value;
    return 0;
}

struct Package {
    BatchHeader expected = target;
    BatchHeader emitted = target;
    std::vector<ScalarBinding> checked{
        {first, 0, 0, {second}}, {second, 0, 1, {first}}, {last, 0, 2, {first, second}}};
    std::vector<LinkedScalar> linked{
        {{second, 0, 1, {first}}, constant<2>},
        {{first, 0, 0, {second}}, constant<1>},
        {{last, 0, 2, {first, second}}, constant<2>}};

    void publish(VerifiedBatch& batch) const {
        batch.publish(expected, checked, emitted, linked);
    }
};

void check(bool condition, const char* reason) {
    if (!condition) {
        throw reason;
    }
}

template<class Change>
void rejects(const char* reason, Error expected, Change change, std::uint32_t token = 0) {
    Package altered;
    change(altered);
    VerifiedBatch batch;
    try {
        altered.publish(batch);
        throw reason;
    } catch (const Failure& failure) {
        check(failure.code == expected && failure.token == token, reason);
        check(failure.il_offset == unknown_offset && failure.file_offset == unknown_offset, reason);
    }
    check(batch.size() == 0 && !batch.find(first) && !batch.find(second) && !batch.find(last), reason);
    Package{}.publish(batch);
    check(batch.size() == 3 && batch.find(first) == constant<1> && calls == 0, reason);
}

void test_rejected_packages() {
    rejects("missing linked package", Error::ResolutionFailed, [](Package& p) { p.linked.clear(); });
    rejects("empty package", Error::ResolutionFailed, [](Package& p) {
        p.checked.clear();
        p.linked.clear();
    });
    rejects("extra entry", Error::ResolutionFailed, [](Package& p) { p.checked.pop_back(); });
    rejects("unknown target on both sides", Error::Unsupported,
        [](Package& p) { p.expected.target = p.emitted.target = 99; });
    rejects("target mismatch", Error::Unsupported, [](Package& p) { ++p.emitted.target; });
    rejects("protocol mismatch", Error::Unsupported, [](Package& p) { ++p.emitted.protocol; });
    rejects("unknown protocol on both sides", Error::Unsupported,
        [](Package& p) { p.expected.protocol = p.emitted.protocol = 99; });
    rejects("capability mismatch", Error::ResolutionFailed,
        [](Package& p) { ++p.emitted.capabilities.back(); });
    rejects("absent capability digest", Error::ResolutionFailed,
        [](Package& p) { p.expected.capabilities = p.emitted.capabilities = {}; });
    rejects("invalid MethodDef", Error::BadImage,
        [](Package& p) { p.checked.back().key.token = 0x06000000; }, 0x06000000);
    rejects("invalid token table", Error::BadImage,
        [](Package& p) { p.checked.back().key.token = 0x0a000001; }, 0x0a000001);
    rejects("duplicate method", Error::BadImage,
        [](Package& p) { p.checked.back().key = first; }, first.token);
    rejects("duplicate symbol", Error::BadImage,
        [](Package& p) { p.checked.back().symbol = 0; }, last.token);
    rejects("duplicate linked row", Error::BadImage,
        [](Package& p) { p.linked.back() = p.linked.front(); }, second.token);
    rejects("last entry missing", Error::ResolutionFailed,
        [](Package& p) { p.linked.back().entry = nullptr; }, last.token);
    rejects("last image differs", Error::ResolutionFailed,
        [](Package& p) { ++p.linked.back().binding.key.image.back(); }, last.token);
    rejects("last signature differs", Error::BadImage,
        [](Package& p) { ++p.linked.back().binding.arity; }, last.token);
    rejects("last symbol differs", Error::BadImage,
        [](Package& p) { ++p.linked.back().binding.symbol; }, last.token);
    rejects("missing dependency", Error::BadImage,
        [](Package& p) { p.linked.back().binding.dependencies.pop_back(); }, last.token);
    rejects("extra dependency", Error::BadImage,
        [](Package& p) { p.linked.back().binding.dependencies.push_back(last); }, last.token);
    rejects("dependency on another image", Error::BadImage,
        [](Package& p) { p.linked.back().binding.dependencies[1] = absent; }, last.token);
    rejects("unlinked dependency", Error::ResolutionFailed, [](Package& p) {
        p.checked.back().dependencies[1] = p.linked.back().binding.dependencies[1] = absent;
    }, last.token);
    rejects("duplicate dependency", Error::BadImage, [](Package& p) {
        p.checked.back().dependencies[1] = p.linked.back().binding.dependencies[1] = first;
    }, last.token);
    rejects("unstable dependency order", Error::BadImage, [](Package& p) {
        auto& edges = p.checked.back().dependencies;
        std::swap(edges[0], edges[1]);
        p.linked.back().binding.dependencies = edges;
    }, last.token);
}

void test_sealed_table() {
    VerifiedBatch batch;
    Package{}.publish(batch); // All manifest storage has expired before lookup.
    check(batch.size() == 3 && !batch.find(absent), "unexpected lookup result");
    check(batch.find(first) == constant<1> && batch.find(second) == constant<2>, "image alias");
    try {
        Package{}.publish(batch);
        throw "republished a sealed table";
    } catch (const Failure& failure) {
        check(failure.code == Error::WrongState, "wrong second publication error");
    }
    const auto entry = batch.find(last);
    check(entry != nullptr && batch.size() == 3 && calls == 0, "changed published table");
    std::uint32_t result = 0, offset = unknown_offset;
    std::uint64_t steps = 0;
    check(entry(nullptr, 0, 2, &result, &steps, &offset) == 0 && result == 2 && calls == 1,
        "published test function did not run once");
}

}  // namespace

int main() {
    try {
        test_rejected_packages();
        test_sealed_table();
        std::puts("R6.1 scalar static batch admission and recovery passed");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "unexpected batch error: %s\n", failure.reason);
    } catch (const char* reason) {
        std::fprintf(stderr, "batch assertion failed: %s\n", reason);
    }
    return 1;
}
