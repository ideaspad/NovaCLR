#include "base/sha256.h"
#include "bcl/net10/corelib.h"
#include "gc/heap.h"
#include "metadata/image.h"
#include "vm/semantics/execute.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr::bcl::net10;
using Bytes = std::vector<uint8_t>;
using Digest = std::array<uint8_t, 32>;
constexpr uint32_t bits = sizeof(void*) * 8;

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::fprintf(stderr, "CoreLib %u-bit rejection test line %d: %s\n", \
                     static_cast<unsigned>(bits), __LINE__, #condition); \
        std::exit(EXIT_FAILURE); \
    } \
} while (false)

Bytes read_file(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff length = file.tellg();
    CHECK(length > 1 && length <= 64 * 1024 * 1024);
    Bytes bytes(static_cast<size_t>(length));
    CHECK(file.seekg(0).read(reinterpret_cast<char*>(bytes.data()), length));
    return bytes;
}

TypeLayout& find(Profile& profile, std::string_view name) {
    for (auto& type : profile.types) {
        if (type.name == name) {
            return type;
        }
    }
    std::fprintf(stderr, "missing required layout\n");
    std::exit(EXIT_FAILURE);
}

void check_empty(const CoreLib& core) {
    CHECK(!core.prepared() && !core.active() && !core.pointer_bits());
    CHECK(!core.find_type("System.Object") && !core.has_span_conversion() && !core.has_span_indexer());
    CHECK(core.digest() == Digest{});
    TypeLayout sentinel;
    sentinel.name = "unchanged";
    CHECK(load_class(core, {}, 0x02000002, sentinel) == Error::Inactive);
    CHECK(sentinel.name == "unchanged");
}

void check_wasm_layout(const CoreLib& core) {
    CHECK(core.prepared() && core.pointer_bits() == 32);
    const auto* ptr = core.find_type("System.IntPtr");
    const auto* os = core.find_type("System.OperatingSystem");
    const auto* span = core.find_type("System.ReadOnlySpan`1");
    CHECK(ptr && ptr->size_bytes == 4 && ptr->alignment_bytes == 4);
    CHECK(os && os->reference_offsets == std::vector<uint32_t>({0, 8, 12}));
    CHECK(span && span->size_bytes == 8 && span->reference_offsets.empty());
    CHECK(core.has_span_conversion() && core.has_span_indexer());
    CHECK(core.has_binding("System.ReadOnlySpan`1", "get_Item", "20011F98C810130008"));
    CHECK(!core.has_binding("System.ReadOnlySpan`1", "get_Item", "20011F991C10130008"));
    const auto* object = core.find_type("System.Object");
    CHECK(object && object->reference_offsets.empty() && object->fields.empty());
    CHECK(object->runtime_header_fields.size() == 1 &&
          object->runtime_header_fields[0].name == "m_pEEType");
}

void check_bad_profiles(const Bytes& bytes, CoreLib& offline) {
    const auto original = offline.digest();
    unsigned rejected = 0;
    const auto reject = [&](Error expected, auto corrupt) {
        auto candidate = wasm32_profile();
        corrupt(candidate);
        CoreLib empty;
        CHECK(empty.prepare_wasm32(bytes.data(), bytes.size(), candidate) == expected);
        check_empty(empty);
        CHECK(offline.prepare_wasm32(bytes.data(), bytes.size(), candidate) == expected);
        CHECK(!offline.active() && offline.digest() == original);
        check_wasm_layout(offline);
        if constexpr (bits == 32) {
            CHECK(empty.activate(bytes.data(), bytes.size(), bits, candidate) == expected);
            check_empty(empty);
        }
        ++rejected;
    };
    reject(Error::Target, [](Profile& p) { find(p, "System.IntPtr").pointer_bits = 64; });
    reject(Error::Identity, [](Profile& p) { find(p, "System.Int32").mvid[3] ^= 1; });
    reject(Error::Identity, [](Profile& p) { find(p, "System.IntPtr").base = "System.Object"; });
    reject(Error::Field, [](Profile& p) { find(p, "System.IntPtr").size_bytes = 8; });
    reject(Error::Field, [](Profile& p) { find(p, "System.Object").runtime_header_fields.clear(); });
    reject(Error::Field, [](Profile& p) { find(p, "System.OperatingSystem").fields.at(1).offset_bytes = 8; });
    reject(Error::Field, [](Profile& p) { find(p, "System.Array").fields.clear();
                                          find(p, "System.Array").runtime_header_fields.clear(); });
    reject(Error::Initializer, [](Profile& p) { find(p, "System.Int32").has_initializer = true; });
    reject(Error::ReferenceMap, [](Profile& p) { find(p, "System.OperatingSystem").reference_offsets[1] = 4; });
    reject(Error::ReferenceMap, [](Profile& p) { find(p, "System.ReadOnlySpan`1").reference_offsets = {0}; });
    reject(Error::ReferenceMap, [](Profile& p) { find(p, "System.Object").reference_offsets = {0}; });
    reject(Error::Binding, [](Profile& p) { p.bindings.pop_back(); });
    reject(Error::Binding, [](Profile& p) { p.bindings.at(0).internal_call = !p.bindings.at(0).internal_call; });
    reject(Error::Binding, [](Profile& p) {
        for (auto& binding : p.bindings) {
            if (binding.name == "get_Item") {
                // Same method name, but the custom modifier comes from the x64 module.
                binding.signature_hex = "20011F991C10130008";
            }
        }
    });
    std::printf("%u wrong Wasm32 profile variants rejected, previous state preserved\n", rejected);
}

void check_inputs(const Bytes& x64, Bytes& wasm, CoreLib& offline, CoreLib& active) {
    const Bytes& own = bits == 64 ? x64 : wasm;
    const Bytes& other = bits == 64 ? wasm : x64;
    const uint32_t wrong_bits = bits == 64 ? 32 : 64;
    CHECK(active.activate(other.data(), other.size(), wrong_bits) == Error::Target);
    CHECK(active.activate(other.data(), other.size(), bits) == Error::Identity);
    CHECK(active.activate(own.data(), own.size(), wrong_bits) == Error::Target);
    CHECK(active.activate(own.data(), own.size() - 1, bits) == Error::Identity);
    check_empty(active);

    CHECK(offline.prepare_wasm32(x64.data(), x64.size()) == Error::Identity);
    CHECK(offline.prepare_wasm32(nullptr, wasm.size()) == Error::Identity);
    CHECK(offline.prepare_wasm32(wasm.data(), wasm.size() - 1) == Error::Identity);
    wasm.back() ^= 1;
    CHECK(offline.prepare_wasm32(wasm.data(), wasm.size()) == Error::Identity);
    wasm.back() ^= 1;
    check_empty(offline);

    CHECK(offline.prepare_wasm32(wasm.data(), wasm.size()) == Error::None);
    CHECK(!offline.active() && offline.digest() == novaclr::base::sha256(wasm.data(), wasm.size()));
    check_wasm_layout(offline);
    check_bad_profiles(wasm, offline);

    CHECK(active.activate(own.data(), own.size()) == Error::None);
    const auto digest = novaclr::base::sha256(own.data(), own.size());
    CHECK(active.active() && active.digest() == digest && active.pointer_bits() == bits);
    if constexpr (bits == 32) {
        check_wasm_layout(active);
    }
    auto bad = bits == 64 ? win_x64_profile() : wasm32_profile();
    bad.bindings.clear();
    CHECK(active.activate(own.data(), own.size(), bits, bad) == Error::Binding);
    CHECK(active.activate(other.data(), other.size()) == Error::Identity);
    CHECK(active.active() && active.has_span_indexer() && active.digest() == digest);
}

void check_execution(const CoreLib& offline, const CoreLib& active, const Bytes& bytes) {
    const auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
    const novaclr::metadata::Method* entry = nullptr;
    CHECK(novaclr::metadata::resolve_method(image, "Arrays", "Select", "i32(i32,i32,i32)", entry) == 0);
    novaclr::gc::Heap heap;
    const auto execute = [&](const CoreLib& core) {
        return novaclr::vm::semantics::execute(core, heap, image, entry->token, {19, 41, 1}, 1000, true);
    };
    const CoreLib empty;
    for (const CoreLib* core : {&empty, &offline}) {
        const auto refused = execute(*core);
        CHECK(refused.status == 5 && refused.reason && std::string_view(refused.reason) == "inactive CoreLib");
        CHECK(!refused.steps && !refused.calls && !refused.allocations && !refused.static_stores);
        CHECK(!heap.frame_depth() && !heap.live_count() && !heap.stats().full);
    }
    const auto result = execute(active);
    CHECK(!result.status && result.value == 41 && result.calls == 2 && result.allocations == 1);
    CHECK(result.indexers == 1 && result.conversions == 1 && result.indirect_loads == 1);
    CHECK(!heap.frame_depth() && heap.collect() && !heap.live_count());
    std::puts("Empty and offline rejected before entry, activated Arrays.Select returned 41");
}

}  // namespace

int main(int argc, char** argv) try {
    CHECK(argc == 3 || argc == 4);
    CoreLib offline;
    CoreLib active;
    auto wasm = read_file(argv[2]);
    check_inputs(read_file(argv[1]), wasm, offline, active);
    if (argc == 4) {
        check_execution(offline, active, read_file(argv[3]));
    } else {
        std::puts("Arrays.Select execution NOT_RUN (no Arrays.dll provided)");
    }
    std::printf("CoreLib %u-bit rejection checks OK\n", static_cast<unsigned>(bits));
    return 0;
} catch (const novaclr::metadata::ParseError& error) {
    std::fprintf(stderr, "metadata failure at %zu: %s\n", error.offset, error.reason);
    return EXIT_FAILURE;
}
