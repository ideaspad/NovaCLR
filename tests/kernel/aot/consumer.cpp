#include "aot/verified_batch.h"
#include "base/kernel.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace novaclr::aot {

BatchHeader generated_header();
std::vector<LinkedScalar> generated_entries();

}  // namespace novaclr::aot

namespace {

using namespace novaclr::aot;
using Word = std::uint32_t;
using Path = std::vector<Word>;

void require(bool test, const char* reason) {
    if (!test) {
        throw std::runtime_error(reason);
    }
}

Digest read_digest(std::istream& in) {
    Digest digest{};
    for (auto& byte : digest) {
        Word value = 0;
        require((in >> value) && value < 256, "Bad reference digest");
        byte = static_cast<std::uint8_t>(value);
    }
    return digest;
}

// Hand-derived IL byte offsets from the pinned optimized Roslyn fixtures.
// A compiler change must be reviewed before changing these paths.
Path expected_path(Word index, Word x, Word y) {
    const bool negative = x >= 0x80000000u;
    switch (index) {
        case 1:
            if (negative) return {0, 1, 2, 14, 15};
            if (x > 10) return {0, 1, 2, 4, 5, 7, 11, 13};
            return {0, 1, 2, 4, 5, 7, 9, 10};
        case 2: return {0, 1, 2, 3};
        case 3:
            if (negative) return {0, 1, 2, 4, 5};
            if (y >= 0x80000000u || x > y) return {0, 1, 2, 6, 7, 8, 10, 11};
            return {0, 1, 2, 6, 7, 8, 12, 13};
        case 4: {
            Path path{0, 1, 2, 40, 41, 42};
            require(y <= 34 || y == UINT32_MAX, "Unexpected reference loop count");
            for (Word i = 0; y <= 34 && i < y; ++i) {
                path.insert(path.end(), {4, 5, 6, 8, 9, 10, 12, 13, 18, 19, 21, 22, 23, 25,
                                         26, 27, 28, 30, 31, 32, 33, 34, 36, 37, 38, 39, 40, 41, 42});
            }
            path.insert(path.end(), {44, 45, 46});
            return path;
        }
        case 5:
            if (x > y) return {0, 1, 2, 8, 9, 10, 11, 12, 14, 15, 16, 17};
            return {0, 1, 2, 4, 5, 6, 10, 11, 12, 14, 15, 16, 17};
        case 6: return {0, 1};
        default: throw std::runtime_error("Unknown reference symbol");
    }
}

std::size_t check_case(ScalarEntry entry, Word count, Word index, Word x, Word y, Word expected) {
    constexpr Word sentinel = 0xaabbccddu;
    const Word inputs[]{x, y};
    const Word* args = count ? inputs : nullptr;
    const auto path = expected_path(index, x, y);
    Word result = sentinel;
    Word offset = UINT32_MAX;
    std::uint64_t steps = UINT64_MAX;
    require(entry && count <= 2, "Invalid resolved entry");
    require(entry(args, count + 1, 0, &result, &steps, &offset) == 1 &&
            result == sentinel && steps == UINT64_MAX && offset == UINT32_MAX, "Invalid arity committed");
    if (count) {
        require(entry(nullptr, count, 0, &result, &steps, &offset) == 1 &&
                result == sentinel && steps == UINT64_MAX && offset == UINT32_MAX, "Null arguments committed");
    }
    for (std::size_t limit = 0; limit < path.size(); ++limit) {
        const auto status = entry(args, count, limit, &result, &steps, &offset);
        if (status != 2 || steps != limit || result != sentinel || offset != path[limit]) {
            std::cerr << "symbol=" << index << " inputs=" << x << ',' << y << " limit=" << limit
                      << " observed=" << status << '/' << steps << '/' << offset
                      << " expected IL=" << path[limit] << '\n';
            throw std::runtime_error("Budget or location mismatch");
        }
    }
    for (const std::uint64_t limit : {static_cast<std::uint64_t>(path.size()), UINT64_MAX}) {
        result = ~expected;
        const auto status = entry(args, count, limit, &result, &steps, &offset);
        require(status == 0 && steps == path.size() && offset == path.back() && result == expected,
                "Return, bit pattern or committed instruction count mismatch");
    }
    return path.size();
}

void check_batch(std::istream& in) {
    const BatchHeader target{read_digest(in)};
    std::vector<ScalarBinding> expected;
    for (Word symbol = 1; symbol <= 6; ++symbol) {
        ScalarBinding row{};
        row.key.image = read_digest(in);
        row.symbol = symbol;
        require(static_cast<bool>(in >> row.key.token >> row.arity), "Missing reference binding");
        expected.push_back(row);
    }
    auto linked = generated_entries();
    require(linked.size() == expected.size(), "Wrong generated batch size");
    VerifiedBatch batch;
    ++linked.back().binding.arity;
    try {
        batch.publish(target, expected, generated_header(), linked);
        throw std::runtime_error("Accepted a damaged final binding");
    } catch (const novaclr::Failure& failure) {
        require(failure.code == novaclr::Error::BadImage && !batch.size() &&
                !batch.find(expected.front().key), "Failed batch published entries");
    }
    --linked.back().binding.arity;
    batch.publish(target, expected, generated_header(), linked);
    Word index, x, y, result;
    std::size_t cases = 0;
    std::size_t cuts = 0;
    while (in >> index >> x >> y >> result) {
        require(index > 0 && index <= expected.size(), "Invalid reference index");
        const auto& row = expected[index - 1];
        cuts += check_case(batch.find(row.key), row.arity, index, x, y, result);
        ++cases;
    }
    require(in.eof() && cases == 162, "Missing reference cases");
    std::cout << "Linked scalar AOT passed: entries=" << batch.size()
              << " vectors=" << cases << " budget-cuts=" << cuts << '\n';
}

}  // namespace

int main() {
    try {
        std::ifstream oracle("expected.txt");
        check_batch(oracle);
        return 0;
    } catch (const novaclr::Failure& failure) {
        std::cerr << failure.reason << '\n';
    } catch (const std::exception& failure) {
        std::cerr << failure.what() << '\n';
    }
    return 1;
}
