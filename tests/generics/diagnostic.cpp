#include "vm/generics/execute.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <string>

namespace {

namespace meta = novaclr::metadata;
namespace gc = novaclr::gc;
using namespace novaclr::vm::generics;
using Clock = std::chrono::steady_clock;

struct Target {
    uint32_t spec;
    uint32_t method;
};

void check(bool condition) {
    if (!condition) {
        std::fputs("Generic diagnostic failed\n", stderr);
        std::exit(1);
    }
}

long long elapsed(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
}

void measure(const meta::Image& image, Target target, bool reference) {
    gc::Heap heap;
    Session session(image, heap);
    const gc::Ref x = heap.allocate(8);
    const gc::Ref y = heap.allocate(8);
    check(x && y);
    const Value left = reference ? Value{Type::Object, 0, x} : Value{Type::I32, -17, 0};
    const Value right = reference ? Value{Type::Object, 0, y} : Value{Type::I32, 23, 0};
    const std::vector<Value> args[2]{{Value{}, left}, {Value{}, right}};
    const auto start = Clock::now();
    const Result first = session.invoke(target.spec, args[0]);
    const auto cold_ns = elapsed(start);
    check(!first.status && first.method_token == target.method && first.instance && first.steps == 2 &&
          first.value.type == left.type && first.value.scalar == left.scalar &&
          first.value.reference == left.reference && session.instance_count() == 1);
    const auto repeat = Clock::now();
    uint64_t steps = 0;
    uint32_t count = 0;
    for (uint32_t i = 0; i < 65536; ++i) {
        const auto& arguments = args[i & 1];
        const Result result = session.invoke(target.spec, arguments);
        const auto& expected = arguments[1];
        check(!result.status && result.method_token == target.method && result.instance == first.instance &&
              result.value.type == expected.type && result.value.reference == expected.reference &&
              result.value.scalar == expected.scalar);
        steps += result.steps;
        ++count;
    }
    const auto steady_ns = elapsed(repeat);
    check(steps == 131072 && session.instance_count() == 1 && !heap.frame_depth() && !heap.stats().full);
    std::printf("%s %u %u %lld %lld %u %llu\n", reference ? "object" : "i32", target.spec,
                target.method, cold_ns, steady_ns, count, static_cast<unsigned long long>(steps));
}

}  // namespace

int main(int argc, char** argv) {
    check(argc == 4);
    std::ifstream file(argv[1], std::ios::binary);
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    const auto image = meta::parse_image(bytes.data(), bytes.size());
    std::ifstream calls(argv[2]);
    std::map<std::string, Target> targets;
    std::string name;
    Target target{};
    while (calls >> name >> target.spec >> target.method) {
        targets.emplace(name, target);
    }
    const bool object_first = argv[3][0] == '1';
    for (bool reference : {object_first, !object_first}) {
        measure(image, targets.at(reference ? "GenericRef" : "GenericInt"), reference);
    }
    return 0;
}
