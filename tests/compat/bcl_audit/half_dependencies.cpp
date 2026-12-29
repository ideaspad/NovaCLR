#include <novaclr.h>

#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

using Bytes = std::vector<uint8_t>;
constexpr int32_t sentinel = -971993;
struct Entry {
    std::array<int32_t, 6> input{}, oracle{};
    size_t count = 0;
    uint64_t method = 0;
};

void check(bool ok, const char* msg) {
    if (!ok) throw std::runtime_error(msg);
}

Bytes load(const char* path) {
    std::ifstream input(path, std::ios::binary);
    check(input.good(), "file");
    return {std::istreambuf_iterator<char>(input), {}};
}

int main(int argc, char** argv) try {
    check(argc == 5, "arguments");
    std::map<std::string, Entry> cases;
    std::ifstream oracle(argv[4]);
    std::string name;
    int32_t x, y;
    while (oracle >> name >> x >> y) {
        auto& test = cases[name];
        test.input.at(test.count) = x;
        test.oracle.at(test.count++) = y;
    }
    check(cases.size() == 38 && oracle.eof(), "oracle");
    const auto app = load(argv[1]), rt = load(argv[2]), core = load(argv[3]);
    for (bool reverse : {false, true}) {
        for (bool duplicate_core : {false, true}) {
            uint64_t id = 0;
            check(!novaclr_create(NOVACLR_ABI_V1, &id) && id, "context");
            const auto add = [&](const Bytes& bytes) {
                uint64_t image = 0;
                check(!novaclr_load(id, bytes.data(), static_cast<uint32_t>(bytes.size()), &image) && image, "load");
                return image;
            };
            const auto image = add(app);
            for (auto& item : cases) {
                auto& e = item.second;
                e.method = 0;
                check(e.count == 6 && !novaclr_resolve(id, image, "HalfNeighbors", item.first.c_str(),
                                                      "i32(i32)", &e.method) && e.method, "resolve");
            }
            const auto probe = [&](const char* phase) {
                for (const auto& item : cases) {
                    const auto& e = item.second;
                    std::array<int32_t, 6> batch{};
                    batch.fill(sentinel);
                    const auto code = novaclr_invoke_i32_batch(id, e.method, e.input.data(), 1, 6, batch.data());
                    for (size_t i = 0; i < e.count; ++i) {
                        int32_t actual = sentinel;
                        const auto status = novaclr_invoke_i32(id, e.method, &e.input[i], 1, &actual);
                        check(!status || actual == sentinel, "single error published output");
                        check(code == status && actual == batch[i], "batch/single disagree");
                        std::cout << reverse << '\t' << duplicate_core << '\t' << phase << '\t' << item.first
                                  << '\t' << e.input[i] << '\t' << status << '\t' << actual << '\t'
                                  << e.oracle[i] << '\n';
                    }
                }
            };
            probe("missing");
            add(reverse ? core : rt);
            probe(reverse ? "core" : "runtime");
            add(reverse ? rt : core);
            probe("both");
            add(duplicate_core ? core : rt);
            probe(duplicate_core ? "duplicate-core" : "duplicate-runtime");
            check(!novaclr_destroy(id), "destroy");
        }
    }
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
