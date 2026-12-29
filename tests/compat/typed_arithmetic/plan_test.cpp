#include "vm/typed/plan.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>

// Use the compat_aot_test oracle as input, but route every method through
// the typed plan. A normal invocation could select the scalar interpreter.
int main(int argc, char* argv[]) try {
    using namespace novaclr;
    if (argc != 3) {
        return 2;
    }
    std::ifstream dll(argv[1], std::ios::binary);
    std::ifstream rows(argv[2]);
    if (!dll || !rows) {
        std::fprintf(stderr, "expected Compatibility.dll and cases.txt\n");
        return 2;
    }
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(dll), {});
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    using Key = std::pair<std::string, std::string>;
    std::map<Key, vm::typed::Plan> plans;
    for (const auto& method : image.methods) {
        if (!plans.emplace(Key{method.type, method.name}, vm::typed::compile(image, method)).second) {
            std::fprintf(stderr, "ambiguous method %s\n", method.name.c_str());
            return 1;
        }
    }

    std::string type, name, expected;
    uint32_t count;
    int32_t args[3], value;
    unsigned total = 0, failures = 0;
    while (rows >> type >> name >> count >> args[0] >> args[1] >> args[2] >> value >> expected) {
        ++total;
        const auto item = plans.find({type, name});
        if (item == plans.end() || count > 3) {
            std::fprintf(stderr, "invalid reference row %u\n", total);
            return 1;
        }
        const auto& plan = item->second;
        try {
            const auto actual = vm::typed::execute(plan, args, count, 1000, 64);
            if (expected != "-" || actual != value) {
                std::fprintf(stderr, "row %u %s.%s expected %s/%d actual %d\n",
                             total, type.c_str(), name.c_str(), expected.c_str(), value, actual);
                return 1;
            }
        } catch (const ir::Error& error) {
            if (error.status != 6 || error.token != plan.entry ||
                !error.reason || expected != error.reason) {
                std::fprintf(stderr, "row %u expected %s\n", total, expected.c_str());
                throw;
            }
            ++failures;
        }
    }
    std::printf("typed execute methods=%zu rows=%u faults=%u\n", plans.size(), total, failures);
    return rows.eof() && plans.size() == 50 && total == 22134 && failures == 5410 ? 0 : 1;
} catch (const novaclr::ir::Error& error) {
    std::fprintf(stderr, "status %d method %x IL %u %s\n",
                 error.status, error.token, error.il_offset, error.reason);
    return 1;
} catch (const novaclr::metadata::ParseError& error) {
    std::fprintf(stderr, "metadata %s offset %zu\n", error.reason, error.offset);
    return 1;
}
