#include "vm/typed/linked_span_order.h"
#include "metadata/linked_generic.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;

unsigned checks = 0;
void check(bool yes, const char* message) {
    ++checks;
    if (!yes) throw std::runtime_error(message);
}

template<class Fn>
void reject(Fn action, int expected) {
    try {
        action();
    } catch (const metadata::ParseError& e) {
        check(e.status == expected, "wrong metadata rejection");
        return;
    } catch (const ir::Error& e) {
        check(e.status == expected, "wrong execution rejection");
        return;
    }
    throw std::runtime_error("invalid operation accepted");
}

uint32_t owner(const Module& core) {
    for (const auto& method : core.image.methods)
        if (method.type == "System.MemoryExtensions") return core.owners.at(method.token);
    throw std::runtime_error("missing MemoryExtensions");
}

void run(const Module& core) {
    const auto type = owner(core);
    const Type view{Kind::ReadOnlyNumericSpan, 10};
    const SpanOrderRequest shape{{{Kind::I32}, {view, {Kind::I64}}, false}, 10, false, false, "IndexOf"};
    const LinkedSpanOrder index(core, type, shape);
    check(index.bytes() && index.frame_bytes() && index.root().origin == &core.image, "missing decoded bodies");
    for (const auto tag : {0u, 3u, 11u, 0xffu}) {
        auto invalid = shape;
        invalid.tag = static_cast<uint8_t>(tag);
        reject([&] { LinkedSpanOrder bad(core, type, invalid); }, 5);
    }
    for (const auto name : {"Nonexistent", "SequenceCompareTo", "CreateChecked", "Max", "Sign"}) {
        auto invalid = shape;
        invalid.name = name;
        reject([&] { LinkedSpanOrder bad(core, type, invalid); }, 5);
    }
    reject([&] { LinkedSpanOrder bad(core, 0, shape); }, 5);
    auto changed = shape;
    changed.signature.parameters[1] = Type{Kind::I32};
    reject([&] { LinkedSpanOrder bad(core, type, changed); }, 5);
    changed = shape;
    changed.writable = true;
    reject([&] { LinkedSpanOrder bad(core, type, changed); }, 5);
    changed = shape;
    changed.signature.parameters.pop_back();
    reject([&] { LinkedSpanOrder bad(core, type, changed); }, 5);

    const uint64_t needle = UINT64_C(0xf800000012345678);
    std::array<uint64_t, 35> data{};
    data.fill(UINT64_C(0x12345678));
    data[9] = data[23] = needle;
    std::array<SpanOrderRegion, 2> views{};
    uint32_t reads = 0;
    views[0] = {1, 2, 31, [&](uint32_t i) {
        if (i >= 31) throw std::runtime_error("unbounded read");
        ++reads;
        return data[2 + i];
    }};
    const auto invoke = [&](const LinkedSpanOrder& graph, uint64_t& gas, uint32_t depth) {
        return graph.invoke(views, needle, gas, depth, nullptr);
    };
    uint64_t gas = 100000;
    check(invoke(index, gas, 32) == 7 && reads == 8, "first match or short circuit");
    const auto used = 100000 - gas;
    check(used > 1 && used < 100000, "budget accounting");
    for (const auto budget : {uint64_t{0}, uint64_t{1}, used - 1}) {
        gas = budget;
        reject([&] { invoke(index, gas, 32); }, 7);
        check(!gas, "budget not consumed");
    }
    for (uint32_t depth = 0; depth < 4; ++depth) {
        gas = 100000;
        reject([&] { invoke(index, gas, depth); }, 7);
    }
    gas = used;
    check(invoke(index, gas, 32) == 7 && !gas, "recovery with exact instruction budget");
    gas = 100000;
    changed = shape;
    changed.name = "LastIndexOf";
    check(invoke(LinkedSpanOrder(core, type, changed), gas, 32) == 21, "last match");
    data[9] = 0;
    check(invoke(index, gas, 32) == 21, "stale backing store");
    data[23] = 0;
    check(invoke(index, gas, 32) == -1, "not found");
    views[0].read = {};
    reject([&] { invoke(index, gas, 32); }, 3);
    views[0].count = 0;
    check(invoke(index, gas, 32) == -1, "empty search");
}
}  // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    std::ifstream file(argv[1], std::ios::binary);
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
    const novaclr::vm::typed::Module core(image);
    run(core);
    const auto pos = std::find_if(image.methods.begin(), image.methods.end(), [](const auto& method) {
        return method.type == "System.MemoryExtensions" && method.name == "IndexOf" && method.il_size;
    });
    check(pos != image.methods.end(), "missing original body");
    bytes.at(pos->il_offset) ^= 1;
    const auto edited = novaclr::metadata::parse_image(bytes.data(), bytes.size());
    const novaclr::vm::typed::Module altered(edited);
    reject([&] { run(altered); }, 5);
    std::cout << "PASS " << checks << " signature, budget, depth, bounds, alias, recovery and edited image checks\n";
    return 0;
} catch (const novaclr::metadata::ParseError& e) {
    std::cerr << e.status << " " << e.reason << "\n";
    return 1;
} catch (const novaclr::ir::Error& e) {
    std::cerr << e.status << " " << e.reason << "\n";
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
}
