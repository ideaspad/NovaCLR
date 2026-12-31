// Thin Wasm32 static AOT provider wrapper for tests/kernel/cost/matrix.py.
// Counts compiled entries and resumes to guarantee zero silent interpreter fallback.
#define linked_package bench_original_package
#include "generated.cpp"
#undef linked_package

#include <cstdint>

namespace novaclr::aot {
namespace {

static_assert(sizeof(void*) == 4 && sizeof(MixedEntry) == 4);
static_assert(sizeof(Action) == 24 && sizeof(StaticPackage) == 48);

std::uint32_t g_entries = 0;
std::uint32_t g_resumes = 0;

Action observe(std::uint64_t* slots, std::uint32_t count, std::uint32_t resume,
               void* user, Charge charge) noexcept {
    const auto action = bench_original_package()->symbols[0].entry(slots, count, resume, user, charge);
    if (resume) {
        ++g_resumes;
    } else {
        ++g_entries;
    }
    return action;
}

}  // namespace

extern "C" std::uint32_t bench_static_entries() { return g_entries; }
extern "C" std::uint32_t bench_static_resumes() { return g_resumes; }

const StaticPackage* linked_package() noexcept {
    const auto* original = bench_original_package();
    if (!original || original->target != 2u || original->managed || original->symbol_count == 0u ||
        original->symbol_count > 64u || original->word_count < 3u ||
        original->words[original->word_count - 3u] != 2u ||
        original->words[original->word_count - 2u] != 32u ||
        original->words[original->word_count - 1u] != 64u) {
        return nullptr;
    }
    static StaticPackage view;
    static StaticSymbol symbols[64];
    view = *original;
    for (std::uint32_t i = 0; i < original->symbol_count; ++i) {
        symbols[i] = original->symbols[i];
    }
    symbols[0].entry = observe;
    view.symbols = symbols;
    return &view;
}

}  // namespace novaclr::aot
