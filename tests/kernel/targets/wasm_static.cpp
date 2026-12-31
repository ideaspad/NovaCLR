// One generated provider in a single Wasm module. Wrap only its private
// function pointer, leaving generation and the C11 host independent.
#define linked_package original_package
#include "generated.cpp"
#undef linked_package

namespace novaclr::aot {
namespace {

static_assert(sizeof(void*) == 4 && sizeof(MixedEntry) == 4);
static_assert(sizeof(Action) == 24 && sizeof(StaticPackage) == 48);
static_assert(sizeof(StaticImage) == 8 && sizeof(StaticSymbol) == 12);

std::uint32_t entries, resumes, fault;

Action observe(std::uint64_t* slots, std::uint32_t count, std::uint32_t resume,
               void* user, Charge charge) noexcept {
    const auto action = original_package()->symbols[0].entry(slots, count, resume, user, charge);
    if (resume) ++resumes;
    else ++entries;
    return action;
}

}  // namespace

extern "C" void static_fault(std::uint32_t kind) { fault = kind; }
extern "C" std::uint32_t static_entries() { return entries; }
extern "C" std::uint32_t static_resumes() { return resumes; }

const StaticPackage* linked_package() noexcept {
    const auto& source = *original_package();
    if (source.target != 2 || source.managed || source.symbol_count != 1 ||
        source.selection != Selection::Root || source.word_count < 3 ||
        source.words[source.word_count - 3] != 2 || source.words[source.word_count - 2] != 32 ||
        source.words[source.word_count - 1] != 64) {
        return nullptr;
    }
    static StaticPackage view;
    static StaticSymbol symbol;
    view = source;
    symbol = source.symbols[0];
    symbol.entry = observe;
    view.symbols = &symbol;
    if (fault == 1) view.target = 1;             // Windows x64 header
    if (fault == 2) view.word_count -= 3;        // relabeled Windows x64 proof
    if (fault == 3) symbol.entry = nullptr;     // missing native entry
    return &view;
}

}  // namespace novaclr::aot
