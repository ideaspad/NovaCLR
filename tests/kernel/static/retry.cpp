// Test fixture only. The runtime's single private provider returns successive
// immutable tables. No production rebind API or C host callback is involved.
#define linked_package accepted_package
#include "accepted.cpp"
#undef linked_package

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace novaclr::aot {
const StaticPackage* alternate_package() noexcept;

namespace {
using Word = std::uint32_t;

void require(bool valid) noexcept {
    if (!valid) {
        std::fputs("invalid alternate package fixture\n", stderr);
        std::exit(EXIT_FAILURE);
    }
}

void check_variant(const StaticPackage& first, const StaticPackage& other) noexcept {
    require(first.image_count == 2 && other.image_count == 2 &&
            first.symbol_count == 5 && other.symbol_count == 5 &&
            first.word_count == other.word_count && first.word_count > 2);
    for (Word i = 0; i < 2; ++i) {
        const auto a = first.images[i];
        const auto b = other.images[i];
        require(a.size == b.size && (std::memcmp(a.data, b.data, a.size) != 0) == (i == 1));
    }
    // Read only the protocol-3 per-method boundaries. Require one changed
    // word, inside the final method's checked IL record and nowhere else.
    const auto read = [&](Word index) {
        require(index < first.word_count);
        return first.words[index];
    };
    require(first.protocol == 3 && read(1) == first.symbol_count);
    Word start = 0;
    Word end = 2;
    for (Word i = 0; i < first.symbol_count; ++i) {
        const auto row = first.symbols[i];
        require(row.method == other.symbols[i].method && row.token == other.symbols[i].token);
        require(read(end) == row.method && read(end + 3) == row.token);
        end += 7;  // Method, owner, image, token, result, read_only_index, vararg.
        end += 1 + read(end);  // Method arguments.
        end += 1 + read(end);  // Parameters.
        start = end + 1;
        end = start + read(end);
        require(end <= first.word_count);
    }
    Word changes = 0;
    for (Word i = 0; i < first.word_count; ++i) {
        if (first.words[i] != other.words[i]) {
            require(i >= start && i < end && first.words[i] == 1 && other.words[i] == 2);
            ++changes;
        }
    }
    require(changes == 1);
}

template<Word Row>
Action observe(std::uint64_t* slots, Word count, Word resume, void* user, Charge charge) noexcept {
    if (resume == 0) {
        std::printf("observed static entry %u\n", Row);
    }
    return accepted_package()->symbols[Row].entry(slots, count, resume, user, charge);
}

struct Fixtures {
    StaticSymbol rows[5]{};
    StaticSymbol duplicate[5]{};
    StaticPackage tables[6]{};

    Fixtures() noexcept {
        const auto& good = *accepted_package();
        const auto& other = *alternate_package();
        check_variant(good, other);
        const MixedEntry entries[] = {observe<0>, observe<1>, observe<2>, observe<3>, observe<4>};
        for (Word i = 0; i < 5; ++i) {
            rows[i] = good.symbols[i];
            rows[i].entry = entries[i];
            duplicate[i] = rows[i];
        }
        duplicate[4] = rows[3];
        for (auto& table : tables) {
            table = good;
            table.symbols = rows;
        }
        tables[0].images = other.images;
        tables[1].words = other.words;
        tables[2].protocol = 2;
        tables[3].selection = Selection::Callees;
        tables[4].symbols = duplicate;
    }
};

}  // namespace

const StaticPackage* linked_package() noexcept {
    static const Fixtures fixtures;
    static Word attempt = 0;
    require(attempt < 6);
    return &fixtures.tables[attempt++];
}

}  // namespace novaclr::aot
