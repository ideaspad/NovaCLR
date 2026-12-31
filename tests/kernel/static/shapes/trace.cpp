// This file is compiled in a separate test executable. It does not alter the
// offline-generated implementation, its operation charge or its return action.
#define linked_package original_provider
#include "generated.cpp"
#undef linked_package

#include <array>
#include <cstdio>
#include <utility>

namespace novaclr::aot {
namespace {

template<std::size_t I>
Action record(std::uint64_t* slots, std::uint32_t count, std::uint32_t resume,
              void* state, Charge charge) noexcept {
    const auto symbol = original_provider()->symbols[I];
    const auto action = symbol.entry(slots, count, resume, state, charge);
    std::printf("step,%u,%u,%u,%u,%u,%u\n", symbol.method, symbol.token, resume,
                static_cast<unsigned>(action.stop), action.index, action.il_offset);
    return action;
}

template<std::size_t... I>
auto instrument(const StaticSymbol* entries, std::index_sequence<I...>) noexcept {
    return std::array<StaticSymbol, sizeof...(I)>{
        StaticSymbol{entries[I].method, entries[I].token, record<I>}...
    };
}

}  // namespace

const StaticPackage* linked_package() noexcept {
    constexpr std::size_t n = sizeof(symbols) / sizeof(symbols[0]);
    const auto& source = *original_provider();
    if (source.symbol_count != n || source.symbols != symbols) return nullptr;
    static const auto rows = instrument(source.symbols, std::make_index_sequence<n>{});
    static const auto result = [&source] {
        auto copy = source;
        copy.symbols = rows.data();
        return copy;
    }();
    return &result;
}

}  // namespace novaclr::aot
