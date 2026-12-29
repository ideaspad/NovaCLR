#include "vm/typed/linked_list_add.h"

#include "metadata/linked_generic.h"

#include <algorithm>
#include <array>
#include <string_view>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;
using Bytes = std::vector<uint8_t>;

void check(bool value, const char* reason) {
    if (!value) throw std::runtime_error(reason);
}

Image read(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    check(stream.good(), "missing input");
    const Bytes bytes{std::istreambuf_iterator<char>(stream), {}};
    return metadata::parse_image(bytes.data(), bytes.size());
}

struct List {
    std::vector<int32_t> data;
    uint32_t count = 0;
    uint32_t capacity = 0;
    uint32_t version = 0;
    uint64_t key = 71;
    uint32_t allocated = 0;
    uint32_t limit = 1u << 20;
    ListAddStorage storage() {
        return {data, count, capacity, version, key, allocated, limit, true};
    }
};

struct Events {
    std::array<std::string_view, 5> entries{};
    size_t count = 0;
    uint32_t calls = 0;
    uint32_t depth = 0;
    uint32_t entered = 0, invoked = 0;
    uint32_t copies = 0, moves = 0, alignments = 0;
};

void compare(const LinkedListAdd& plan, std::istream& oracle) {
    size_t rows = 0, resize = 0;
    List before;
    while (oracle >> before.capacity) {
        int32_t initial, item, final_version;
        uint32_t count, capacity;
        bool same;
        oracle >> before.count >> initial >> item;
        before.version = static_cast<uint32_t>(initial);
        before.allocated = before.capacity + 13;
        before.data.resize(before.capacity);
        for (auto& value : before.data) oracle >> value;
        oracle >> capacity >> count >> final_version >> same;
        std::vector<int32_t> expected(capacity);
        for (auto& value : expected) oracle >> value;
        check(static_cast<bool>(oracle), "truncated oracle");
        auto actual = before;
        Events events;
        interp::Options options;
        options.user = &events;
        options.on_enter = [](void* context, const Method& method, uint32_t depth) noexcept {
            auto& e = *static_cast<Events*>(context);
            if (e.count < e.entries.size()) e.entries[e.count++] = method.name;
            e.depth = std::max(e.depth, depth);
            ++e.entered;
            if (method.type == "System.Array" && method.name == "Copy" && method.parameter_count == 3) ++e.copies;
            if (method.type == "System.SpanHelpers" && method.name == "Memmove") ++e.moves;
            if (method.name == "OpportunisticMisalignment") ++e.alignments;
        };
        options.on_call = [](void* context, const Method&, const ir::Instruction& ins, const Method&) noexcept {
            ++static_cast<Events*>(context)->invoked;
            if (ins.immediate >> 24 == 10) ++static_cast<Events*>(context)->calls;
        };
        const auto result = plan.execute(actual.storage(), item, options);
        if (result.status) throw ir::Error{result.status, result.method->token, result.il_offset, result.reason};
        check(actual.data == expected && actual.count == count && actual.capacity == capacity &&
              actual.version == static_cast<uint32_t>(final_version) && actual.key == (same ? 71u : 0u) &&
              actual.allocated == capacity + 13, "List.Add mismatch");
        const std::vector<std::string> path{"Add", "AddWithResize", "Grow", "GetNewCapacity", "set_Capacity"};
        const bool copied = !same && before.count;
        const auto depth = copied ? (events.alignments ? 7u : 6u) : same ? 1u : 4u;
        check(events.count == (same ? 1u : 5u) && events.depth == depth &&
              events.calls + 1 == events.count && events.entered == events.invoked + 1 &&
              events.copies == (copied ? 1u : 0u) && events.moves == events.copies &&
              std::equal(events.entries.begin(), events.entries.begin() + events.count, path.begin()), "wrong executed method trace");
        resize += !same;
        ++rows;
    }
    check(oracle.eof() && rows && resize && rows > resize, "missing cases");
    std::cout << "PASS oracle rows=" << rows << " growth=" << resize << '\n';
}

void limits(const LinkedListAdd& plan) {
    const List seed{{77}, 1, 1, UINT32_MAX, 91, 14};
    auto list = seed;
    const auto total = plan.execute(list.storage(), -23);
    check(!total.status && total.steps && list.version == 0 && list.count == 2, "growth baseline");
    bool version_only = false, published = false, pending = false, stored = false;
    for (uint64_t fuel = 0; fuel < total.steps; ++fuel) {
        auto current = seed;
        interp::Options options;
        options.budget = fuel;
        const auto result = plan.execute(current.storage(), -23, options);
        check(result.status == 7 && result.steps == fuel && result.method && result.image &&
              result.il_offset < result.method->il_size, "imprecise list budget");
        check(current.count <= current.capacity && current.capacity == current.data.size() &&
              current.allocated == 13 + current.capacity && current.data[0] == 77 &&
              (current.version == 0 || current.version == UINT32_MAX), "invalid state after budget");
        if (current.capacity == 1) {
            check(current.count == 1 && current.key == 91, "early array publication");
            version_only |= current.version == 0;
        } else {
            check(current.capacity == 2 && !current.key && !current.version, "wrong array publication");
            published |= current.count == 1;
            pending |= current.count == 2 && !current.data[1];
            stored |= current.count == 2 && current.data[1] == -23;
        }
    }
    check(version_only && published && pending && stored, "missing managed write boundary");
    for (uint32_t depth = 0; depth < 6; ++depth) {
        auto current = seed;
        interp::Options options;
        options.max_depth = depth;
        const auto result = plan.execute(current.storage(), -23, options);
        check(result.status == 7 && current.data == seed.data && current.key == 91, "missed depth limit");
    }
    list = seed;
    list.limit = list.allocated;
    const auto failure = plan.execute(list.storage(), -23);
    check(failure.status == 7 && failure.method && failure.method->name == "set_Capacity" &&
          list.version == 0 && list.data == seed.data && list.allocated == seed.allocated &&
          list.key == 91 && list.count == 1, "allocation failure commit boundary");
    ++list.limit;
    check(!plan.execute(list.storage(), -23).status && list.version == 1 &&
          list.data == std::vector<int32_t>({77, -23}), "recovery after allocation failure");
    auto packed = list.storage();
    packed.array_backed = false;
    check(plan.execute(packed, 0).status == 3 && list.version == 1, "packed receiver");
    list.count = 3;
    check(plan.execute(list.storage(), 0).status == 3 && list.version == 1, "invalid prefix");
    std::cout << "PASS instruction limits=" << total.steps << " depth=6 storage failure/recovery\n";
}

template<class F>
void reject(F action, const char* label) {
    try {
        action();
    } catch (const metadata::ParseError& error) {
        check(error.status == 3 || error.status == 5, "wrong metadata failure");
        std::cout << "reject " << label << " status=" << error.status << '\n';
        return;
    } catch (const ir::Error& error) {
        check(error.status == 3 || error.status == 5, "wrong IL failure");
        std::cout << "reject " << label << " status=" << error.status << '\n';
        return;
    }
    throw std::runtime_error(label);
}

void mutations(const Module& core, const LinkedTarget& binding) {
    auto bad = binding;
    bad.arguments.declaring = {9};
    reject([&] { LinkedListAdd plan(core, bad); }, "same-width UInt32");
    bad = binding;
    bad.inherited = true;
    reject([&] { LinkedListAdd plan(core, bad); }, "inherited target");
    bad = binding;
    auto copy = *binding.method;
    bad.method = &copy;
    reject([&] { LinkedListAdd plan(core, bad); }, "copied MethodDef");
    const auto& image = core.image;
    const auto& t = core.tables;
    const auto& entry = *binding.method;
    const auto owner = core.owners.at(entry.token) & 0xffffffu;
    const auto changed = [&](size_t offset, uint8_t value, bool run = false) {
        auto bytes = image.bytes;
        check(bytes.at(offset) != value, "ineffective metadata mutation");
        bytes[offset] = value;
        const auto parsed = metadata::parse_image(bytes.data(), bytes.size());
        const Module module(parsed);
        const auto& method = parsed.methods.at((entry.token & 0xffffffu) - 1);
        const LinkedListAdd plan(module, {&parsed, &method, binding.arguments});
        if (run) {
            List list;
            check(!plan.execute(list.storage(), 123).status && list.capacity == 5 && list.count == 1 &&
                  list.data.front() == 123, "capacity not derived from IL");
        }
    };
    const auto version = t.get(2, owner, 4) + 2;
    check(t.string(t.get(4, version, 1)) == "_version", "missing field");
    reject([&] { changed(t.offset(4, version, 0), 1); }, "field visibility");
    reject([&] { changed(entry.signature_offset + 3, 0x1e); }, "method generic parameter");
    Function fn;
    fn.method = &entry;
    decode(core, fn);
    const auto call = std::find_if(fn.code.begin(), fn.code.end(), [](const auto& ins) { return ins.op == 0x28; });
    check(call != fn.code.end(), "missing resize call");
    const auto member = call->operand & 0xffffffu;
    const auto sig = t.blob(t.get(10, member, 2));
    reject([&] { changed(sig.offset + 2, 8); }, "wrong call return");
    const auto parent = t.get(10, member, 0);
    const auto spec = t.blob(t.get(27, parent >> 3, 0));
    reject([&] { changed(spec.offset + spec.size - 1, 1); }, "wrong list owner parameter");
    const auto branch = std::find_if(fn.code.begin(), fn.code.end(), [](const auto& ins) { return ins.op == 0x34; });
    check(branch != fn.code.end(), "missing bounds branch");
    reject([&] { changed(entry.il_offset + branch->il + 1, 1); }, "invalid branch stack");
    const auto capacity = std::find_if(image.methods.begin(), image.methods.end(), [&](const Method& method) {
        return method.type == entry.type && method.name == "GetNewCapacity";
    });
    check(capacity != image.methods.end(), "missing capacity dependency");
    fn.method = &*capacity;
    decode(core, fn);
    const auto initial = std::find_if(fn.code.begin(), fn.code.end(), [](const auto& ins) { return ins.op == 0x1a; });
    check(initial != fn.code.end(), "missing initial capacity literal");
    changed(capacity->il_offset + initial->il, 0x1b, true);
    std::cout << "PASS changed initial capacity followed managed IL\n";
}

}  // namespace

int main(int argc, char** argv) try {
    check(argc == 6, "expected oracle.txt, Oracle.dll, CoreLib, Collections, Runtime");
    std::ifstream oracle(argv[1]);
    uint32_t token, target;
    check(bool(oracle >> token >> target), "missing site");
    const auto source = read(argv[2]), implementation = read(argv[3]);
    const auto collections = read(argv[4]), runtime = read(argv[5]);
    const Module caller(source), core(implementation);
    metadata::AssemblyCatalog catalog;
    for (const auto* image : {&source, &implementation, &collections, &runtime}) {
        const metadata::PeView pe(image->bytes);
        catalog.add_view(pe, metadata::Tables(pe));
    }
    const auto closed = metadata::close_instance_hierarchy(caller.pe, caller.tables, token,
        core.pe, core.tables, {}, {}, catalog);
    check(closed.method_token == target && closed.target_mvid == implementation.mvid &&
          closed.declaring_arguments.size() == 1 &&
          closed.declaring_arguments.front().kind == metadata::ElementType::I4 &&
          closed.arguments.empty(), "wrong physical closure");
    const auto& method = implementation.methods.at((target & 0xffffffu) - 1);
    const LinkedTarget binding{&implementation, &method, {{8}, {}}};
    check(!linked_list_reader(core, method), "existing getter accepted Add");
    const LinkedListAdd plan(core, binding);
    compare(plan, oracle);
    limits(plan);
    mutations(core, binding);
    return 0;
} catch (const metadata::ParseError& e) {
    std::cerr << e.status << " at " << e.offset << " " << e.reason << '\n';
    return 1;
} catch (const ir::Error& e) {
    std::cerr << e.status << " at " << std::hex << e.token << " IL_" << e.il_offset << " " << e.reason << '\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
