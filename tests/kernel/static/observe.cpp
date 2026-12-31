// Private, test-only consumer. Rename the provider in this translation unit
// so the wrapper can count actual transfers into its first generated method.
// Neither the C11 host nor the public API receives a native callback.
#define linked_package test_generated_package
#include "generated.cpp"
#undef linked_package

#include <cstdio>

namespace novaclr::aot {
namespace {

Action observed(std::uint64_t* slots, std::uint32_t count, std::uint32_t resume,
                void* user, Charge charge) noexcept {
    const auto action = test_generated_package()->symbols[0].entry(slots, count, resume, user, charge);
    if (resume == 0) {
        std::printf("observed static entry %u\n", test_generated_package()->symbols[0].method);
    }
    return action;
}

}  // namespace

const StaticPackage* linked_package() noexcept {
    static StaticSymbol rows[4096];
    static StaticImage files[64];
    static StaticPackage copy;
    const auto& original = *test_generated_package();
    if (!original.symbol_count || original.symbol_count > 4096 ||
        !original.image_count || original.image_count > 64) {
        return nullptr;
    }
    copy = original;
    for (std::uint32_t i = 0; i < original.symbol_count; ++i) {
        rows[i] = original.symbols[i];
    }
    for (std::uint32_t i = 0; i < original.image_count; ++i) {
        files[i] = original.images[i];
    }
    copy.symbols = rows;
    copy.images = files;
    rows[0].entry = observed;
#if defined(TEST_ACTIVATIONS)
    // This fixture has two different substitutions at one generic caller.
    // First replay the shape without an activation section, then mutate
    // every word independently. Do not execute any of those providers.
    constexpr std::uint32_t fields = 5 + 2 * 3;
    constexpr auto length = fields + 2;
    constexpr auto size = sizeof(words) / sizeof(words[0]);
    static std::uint32_t changed[size];
    static std::uint32_t attempt = 0;
    if (original.word_count != size || size <= length ||
        original.words[size - length] != 0x4e434131u ||
        original.words[size - length + 1] != fields) return nullptr;
    if (attempt == 0) {
        copy.word_count -= length;
    } else if (attempt <= length) {
        for (std::uint32_t i = 0; i < size; ++i) changed[i] = original.words[i];
        changed[size - attempt] ^= 1;
        copy.words = changed;
    }
    ++attempt;
#elif defined(TEST_BAD_SYMBOL)
    rows[original.symbol_count - 1].entry = nullptr;
#elif defined(TEST_BAD_IMAGE)
    --files[original.image_count - 1].size;
#elif defined(TEST_BAD_PROTOCOL)
    ++copy.protocol;
#endif
    return &copy;
}

}  // namespace novaclr::aot
