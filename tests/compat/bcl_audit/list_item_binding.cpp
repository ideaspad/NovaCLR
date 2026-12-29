#include "vm/typed/linked_list_item.h"

#include "metadata/linked_generic.h"
#include "vm/typed/list_value.h"
#include "vm/typed/storage.h"

#include <algorithm>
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

void compare(const LinkedListItem& plan, const Module& core, std::istream& oracle) {
    Function fn;
    fn.method = &plan.target();
    decode(core, fn);
    const auto call = std::find_if(fn.code.begin(), fn.code.end(), [](const auto& ins) { return ins.op == 0x28; });
    check(call != fn.code.end() && call->operand == plan.exception_helper()->token, "exception helper mismatch");
    // Registered .NET 10.0.14 build. Verify every budget stop against the
    // independently decoded physical path, including both enum switches.
    std::vector<std::pair<uint32_t, uint32_t>> throw_path;
    const auto append = [&](uint32_t token, std::initializer_list<uint32_t> offsets) {
        for (const auto il : offsets) throw_path.emplace_back(token, il);
    };
    append(0x0600a44b, {0, 1, 2, 7, 9});
    append(0x06002452, {0, 2, 3});
    append(0x060024b3, {0, 1});
    append(0x060024bd, {0, 1, 0x20d, 0x212});
    append(0x060024b3, {6, 7});
    append(0x060024be, {0, 1, 0x151});
    append(0x06002151, {0, 5, 10});
    append(0x060024be, {0x156});
    append(0x060024b3, {12, 17});
    append(0x06002452, {8});
    Plan scope;
    scope.image = &core.image;
    Storage storage(scope);
    Call resize{};
    resize.owner = {Kind::IntList};
    resize.builtin = Builtin::IntList;
    resize.id = static_cast<uint32_t>(ListOp::SetCapacity);
    size_t rows = 0, returned = 0, limits = 0;
    uint32_t capacity, count;
    int32_t index;
    while (oracle >> capacity >> count >> index) {
        check(count <= capacity && capacity < 1000, "invalid oracle storage");
        IntLists lists;
        std::vector<int32_t> data(count);
        for (size_t i = 0; i < count; ++i) oracle >> data[i];
        const auto id = static_cast<uint32_t>(lists.materialize(data, true).bits);
        lists.invoke(storage, resize, id, {{Kind::I32, capacity}});
        data.resize(capacity);
        const auto unchanged = [&]() {
            return lists.items(id) == data && lists.length(id) == static_cast<int32_t>(count) && !lists.version(id);
        };
        std::string outcome;
        oracle >> outcome;
        struct Entries {
            std::vector<uint32_t> path;
            size_t calls = 0;
        } entries;
        entries.path.reserve(6);
        interp::Options options;
        options.user = &entries;
        options.on_enter = [](void* p, const Method&, uint32_t depth) noexcept {
            static_cast<Entries*>(p)->path.push_back(depth);
        };
        options.on_call = [](void* p, const Method&, const ir::Instruction&, const Method&) noexcept {
            ++static_cast<Entries*>(p)->calls;
        };
        LinkedListItem::Trace trace;
        const auto result = plan.execute(lists, id, index, options, &trace);
        check(result.steps && unchanged(), "incorrect entry or side effect");
        options = {};
        if (outcome == "return") {
            check(entries.path == std::vector<uint32_t>{1} && !trace.used && !entries.calls, "unexpected call");
            int32_t expected;
            check(bool(oracle >> expected) && !result.status && result.value == expected, "oracle mismatch");
            check(result.steps == fn.code.size() - 1, "expected only the helper call to be skipped");
            ++returned;
        } else {
            check(outcome == "range" && result.status == 6 && result.method == plan.exception_helper() &&
                  result.image == &plan.image() && result.il_offset == 8 &&
                  result.steps == throw_path.size() && result.reason &&
                  std::string_view(result.reason) == "System.ArgumentOutOfRangeException" &&
                  plan.parameter() == u"index" && !plan.message().empty(), "missing physical throw");
            check(entries.path == std::vector<uint32_t>{1, 2, 3, 4, 4, 5} && entries.calls == 5 &&
                  trace.used == 13 && std::string_view(trace.events.at(11).event) == "throw" &&
                  std::string_view(trace.events.at(12).event) == "unwind", "missing list helper trace");
            for (uint32_t depth = 1; depth < 5; ++depth) {
                options.max_depth = depth;
                const auto failed = plan.execute(lists, id, index, options);
                check(failed.status == 7 && failed.method && failed.image == &plan.image(), "call depth");
            }
            options.max_depth = 5;
        }
        for (uint64_t i = 0; i < result.steps; ++i) {
            options.budget = i;
            const auto failed = plan.execute(lists, id, index, options);
            const auto executed = static_cast<size_t>(i);
            const auto skip_call = outcome == "return" && executed >= static_cast<size_t>(call - fn.code.begin());
            const auto stop = outcome == "return"
                ? std::make_pair(plan.target().token, fn.code.at(executed + (skip_call ? 1u : 0u)).il)
                : throw_path.at(executed);
            if (!failed.method || failed.method->token != stop.first || failed.il_offset != stop.second) {
                std::cerr << "stop " << i << " got " << std::hex << failed.il_offset << " want " << stop.second << '\n';
                throw std::runtime_error("wrong physical budget origin");
            }
            check(failed.status == 7 && failed.image == &plan.image() && failed.steps == i && unchanged(),
                  "incorrect budget stop");
            ++limits;
        }
        options.budget = result.steps;
        const auto retry = plan.execute(lists, id, index, options);
        check(retry.status == result.status && retry.value == result.value && retry.steps == result.steps,
              "budget retry changed result");
        ++rows;
    }
    check(rows == 96 && returned && returned < rows, "incomplete corpus");
    IntLists lists;
    const auto valid = static_cast<uint32_t>(lists.materialize({1}, true).bits);
    const auto packed = static_cast<uint32_t>(lists.materialize({1}).bits);
    interp::Options options;
    options.max_depth = 0;
    check(plan.execute(lists, valid, 0, options).status == 7, "depth not checked");
    check(plan.execute(lists, packed, 0).status == 3, "non-array projection");
    check(plan.execute(lists, 0, 0).status == 3, "invalid receiver handle");
    std::cout << "PASS List.get_Item return=" << returned << " managed throws=" << rows - returned
              << " budget stops=" << limits << '\n';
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
    reject([&] { LinkedListItem plan(core, bad); }, "same-width UInt32");
    bad = binding;
    bad.inherited = true;
    reject([&] { LinkedListItem plan(core, bad); }, "inherited target");
    bad = binding;
    auto copy = *binding.method;
    bad.method = &copy;
    reject([&] { LinkedListItem plan(core, bad); }, "copied MethodDef");
    const auto& image = core.image;
    const auto& t = core.tables;
    const auto& entry = *binding.method;
    const LinkedListItem original(core, binding);
    const auto changed = [&](size_t offset, uint8_t value, int selector = 0) {
        auto bytes = image.bytes;
        check(bytes.at(offset) != value, "ineffective metadata mutation");
        bytes[offset] = value;
        const auto parsed = metadata::parse_image(bytes.data(), bytes.size());
        const Module module(parsed);
        const auto& method = parsed.methods.at((entry.token & 0xffffffu) - 1);
        const LinkedListItem plan(module, {&parsed, &method, binding.arguments});
        if (selector) {
            IntLists lists;
            const auto id = static_cast<uint32_t>(lists.materialize({}, true).bits);
            check(plan.execute(lists, id, 0).status == 6, "changed helper should still throw");
            check((plan.parameter() != original.parameter()) == (selector == 1) &&
                  (plan.message() != original.message()) == (selector == 2), "unused IL selector");
        }
    };
    Function fn;
    fn.method = &entry;
    decode(core, fn);
    const auto site = [&](uint32_t opcode) -> const Instruction& {
        const auto it = std::find_if(fn.code.begin(), fn.code.end(), [&](const auto& ins) { return ins.op == opcode; });
        check(it != fn.code.end(), "expected list opcode");
        return *it;
    };
    const auto& branch = site(0x37);
    reject([&] { changed(entry.il_offset + branch.il, 0x32); }, "signed branch");
    reject([&] { changed(entry.il_offset + branch.il + 1, 0); }, "branch to helper");
    reject([&] { changed(entry.il_offset + site(0xa3).il, 0xa4); }, "element store");
    reject([&] { changed(entry.il_offset + site(0x28).il + 1, 0); }, "wrong helper");
    reject([&] { changed(entry.signature_offset + 2, 0x1e); }, "method generic parameter");
    const auto parent = t.get(10, site(0x7b).operand & 0xffffffu, 0);
    const auto spec = t.blob(t.get(27, parent >> 3, 0));
    reject([&] { changed(spec.offset + spec.size - 1, 1); }, "wrong generic owner");
    const auto items = std::find_if(fn.code.rbegin(), fn.code.rend(), [](const auto& ins) { return ins.op == 0x7b; });
    check(items != fn.code.rend(), "missing field reference");
    const auto sig = t.blob(t.get(10, items->operand & 0xffffffu, 2));
    reject([&] { changed(sig.offset + sig.size - 1, 1); }, "wrong array element");
    const auto& helper = *original.exception_helper();
    fn.method = &helper;
    decode(core, fn);
    const auto factory = site(0x28).operand & 0xffffffu;
    const auto name = helper.il_offset + site(0x1f).il + 1;
    const auto resource = helper.il_offset + site(0x17).il;
    reject([&] { changed(name, 0xff); }, "out-of-range argument selector");
    reject([&] { changed(helper.il_offset + site(0x7a).il, 0x2a); }, "missing throw");
    changed(name, 0, 1);
    changed(resource, 0x16, 2);
    fn.method = &image.methods.at(factory - 1);
    decode(core, fn);
    reject([&] { changed(fn.method->il_offset + site(0x73).il, 0x28); }, "constructor called as static");
    std::cout << "PASS changed IL selectors changed parameter and resource independently\n";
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
    check(!linked_list_reader(core, method), "existing reader unexpectedly bound get_Item");
    const LinkedListItem plan(core, binding);
    compare(plan, core, oracle);
    mutations(core, binding);
    return 0;
} catch (const StorageError& e) {
    std::cerr << e.status << " " << e.reason << '\n';
    return 1;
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
