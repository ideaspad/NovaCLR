#include "vm/typed/linked_list_item.h"

#include "metadata/linked_generic.h"
#include "vm/typed/list_value.h"
#include "vm/typed/linked_list_add.h"
#include "vm/typed/storage.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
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
    check(plan.writes(), "wrong execution mode");
    Function fn;
    fn.method = &plan.target();
    decode(core, fn);
    uint32_t set_size = UINT32_MAX, set_version = UINT32_MAX, set_data = UINT32_MAX;
    const auto& t = core.tables;
    for (const auto& ins : fn.code) {
        if (ins.op == 0x7d) {
            const auto name = t.string(t.get(10, ins.operand & 0xffffffu, 1));
            if (name == "_size") set_size = ins.il;
            if (name == "_version") set_version = ins.il;
        }
        if (ins.op == 0xa4 && plan.target().name == "set_Item") set_data = ins.il;
        if (ins.op == 0x28 && ins.operand >> 24 == 6 &&
            core.image.methods.at((ins.operand & 0xffffffu) - 1).name == "Copy") set_data = ins.il;
    }
    Plan scope;
    scope.image = &core.image;
    Storage storage(scope);
    Call resize{};
    resize.owner = {Kind::IntList};
    resize.builtin = Builtin::IntList;
    resize.id = static_cast<uint32_t>(ListOp::SetCapacity);
    size_t success = 0, limits = 0;
    for (size_t row = 0; row < 120; ++row) {
        uint32_t count, capacity, version, expected_size, expected_version;
        int32_t index, input;
        check(bool(oracle >> count >> capacity >> index >> input >> version) && count <= capacity &&
              capacity < 1000, "invalid fixture");
        std::vector<int32_t> initial(capacity), expected(capacity);
        for (auto& x : initial) oracle >> x;
        std::string outcome;
        oracle >> outcome >> expected_size >> expected_version;
        for (auto& x : expected) oracle >> x;
        check(bool(oracle) && (outcome == "return" || outcome == "range"), "invalid output");
        const bool ok = outcome == "return";
        if (ok) ++success;
        uint64_t total = 0;
        for (uint64_t trial = 0; trial <= total; ++trial) {
            IntLists lists;
            const auto id = static_cast<uint32_t>(lists.materialize({initial.begin(), initial.begin() + count},
                                                                    true).bits);
            lists.invoke(storage, resize, id, {{Kind::I32, capacity}});
            lists.add_storage(id).version = version;
            const auto* data = lists.items(id).data();
            const auto allocated = lists.add_storage(id).allocated;
            interp::Options options;
            if (trial) options.budget = trial - 1;
            LinkedListItem::Trace trace;
            const auto result = plan.execute_write(lists, id, index, input, options, &trace);
            const bool remove = plan.target().name == "RemoveAt";
            size_t reads = 0, writes = 0, imports = 0, bodies = 0;
            for (size_t i = 0; i < trace.used; ++i) {
                const auto& event = trace.at(i);
                const auto& method = *event.callee;
                if (std::string_view(event.event) == "service") {
                    if (method.name == "WriteUnaligned") ++writes;
                    if (method.name == "ReadUnaligned") ++reads;
                    if (method.name == "MemmoveInternal") {
                        check(!method.il_size && (method.flags & 0x2000), "wrong QCall boundary");
                        ++imports;
                    }
                    check(method.name != "Copy" && method.name != "Memmove", "managed move marked as service");
                } else if (std::string_view(event.event) == "enter" && method.name == "Copy") {
                    ++bodies;
                }
            }
            const bool moved = writes || imports;
            check(lists.items(id).data() == data && lists.items(id).size() == capacity &&
                  lists.add_storage(id).allocated == allocated, "unexpected backing replacement");
            if (!trial) {
                const auto shifted = ok && remove ? count - 1 - static_cast<uint32_t>(index) : 0;
                check(bodies == (shifted ? 1u : 0u) && reads == (shifted ? 2u : 0u) &&
                      writes == (shifted == 1 ? 2u : 0u) && imports == (shifted > 1 ? 1u : 0u),
                      "wrong managed move route");
                total = result.steps;
                check(total && total < 256 && result.status == (ok ? 0 : 6), "wrong method status");
                if (!ok) check(result.method == plan.exception_helper() && plan.parameter() == u"index" &&
                               result.il_offset == 8 && result.image == &plan.image(), "wrong throw");
                check(lists.items(id) == expected && lists.length(id) == static_cast<int32_t>(expected_size) &&
                      lists.version(id) == expected_version, "CLR field or backing mismatch");
            } else {
                check(result.status == 7 && result.steps == options.budget && result.method &&
                      result.image == &plan.image(), "wrong budget failure");
                const bool nested = ok && result.method != &plan.target();
                const auto il = ok && !nested ? result.il_offset : 0u;
                const bool committed = remove ? moved : il > set_data;
                check(lists.items(id) == (committed ? expected : initial) &&
                      lists.length(id) == static_cast<int32_t>(nested || il > set_size ? expected_size : count) &&
                      lists.version(id) == (il > set_version ? expected_version : version),
                      "incomplete instruction published a write");
                ++limits;
            }
        }
    }
    std::cout << "PASS " << plan.target().name << " returns=" << success << " throws=" << 120 - success
              << " budget stops=" << limits << '\n';
}

void depth_and_owners(const LinkedListItem& plan, const Module& core) {
    IntLists lists;
    check(plan.execute_write(lists, 0, 0, 1).status == 3, "zero writer owner");
    const auto packed = static_cast<uint32_t>(lists.materialize({1, 2, 3}, false).bits);
    check(plan.execute_write(lists, packed, 0, 1).status == 3, "packed writer owner");
    const auto id = static_cast<uint32_t>(lists.materialize({1, 2, 3}, true).bits);
    const auto initial = lists.items(id);
    const auto version = lists.version(id);
    check(plan.execute(lists, id, 0).status == 3, "write plan used as reader");
    interp::Options options;
    options.max_depth = 0;
    check(plan.execute_write(lists, id, 0, 7, options).status == 7 &&
          lists.version(id) == version && lists.length(id) == 3 && lists.items(id) == initial,
          "depth zero changed a writer projection");
    if (plan.target().name == "Clear") return;
    for (uint32_t limit = 1; limit < 5; ++limit) {
        options.max_depth = limit;
        const auto result = plan.execute_write(lists, id, -1, 7, options);
        check(result.status == 7 && result.method && result.image == &core.image &&
              lists.version(id) == version && lists.length(id) == 3 && lists.items(id) == initial,
              "interrupted range helper changed list");
    }
    if (plan.target().name != "RemoveAt") return;
    for (uint32_t limit = 1; limit <= 4; ++limit) {
        const auto trial = static_cast<uint32_t>(lists.materialize(initial, true).bits);
        const auto before = lists.version(trial);
        options.max_depth = limit;
        const auto result = plan.execute_write(lists, trial, 0, 9, options);
        check(lists.length(trial) == 2, "interrupted move lost count update");
        if (limit < 4) {
            check(result.status == 7 && result.image == &core.image && result.method &&
                  lists.items(trial) == initial && lists.version(trial) == before,
                  "interrupted move published later stores");
        } else {
            check(!result.status && lists.items(trial) == std::vector<int32_t>({2, 3, 3}) &&
                  lists.version(trial) == before + 1, "exact move depth boundary");
        }
    }
    std::cout << "PASS owner validation, helper depth, move depth and partial stores\n";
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
    const auto& entry = *binding.method;
    const auto changed = [&](size_t offset, uint8_t value) {
        auto bytes = image.bytes;
        check(bytes.at(offset) != value, "ineffective mutation");
        bytes[offset] = value;
        const auto parsed = metadata::parse_image(bytes.data(), bytes.size());
        const Module module(parsed);
        const auto& method = parsed.methods.at((entry.token & 0xffffffu) - 1);
        const LinkedListItem plan(module, {&parsed, &method, binding.arguments});
    };
    Function fn;
    fn.method = &entry;
    decode(core, fn);
    for (const auto& ins : fn.code) {
        const auto at = entry.il_offset + ins.il;
        if (ins.op == 0x37) reject([&] { changed(at, 0x32); }, "signed list guard");
        if (ins.op == 0x58) reject([&] { changed(at, 0x59); }, "wrong list increment");
        if (ins.op == 0x28 && ins.operand >> 24 == 43) {
            const auto& t = core.tables;
            const auto spec = t.blob(t.get(43, ins.operand & 0xffffffu, 1));
            reject([&] { changed(spec.offset + spec.size - 1, 1); }, "wrong query slot");
        }
        if (ins.op == 0x2c) reject([&] { changed(at, 0x2d); }, "wrong layout branch");
        if (ins.op == 0x28 && ins.operand >> 24 == 6 &&
            image.methods.at((ins.operand & 0xffffffu) - 1).name == "Copy")
            reject([&] { changed(at + 1, 0x7e); }, "wrong copy arity");
    }
    if (entry.name != "RemoveAt") return;

    // These metadata mutations use the actual nested methods of this
    // version. No replacement DLL is persisted or used for the oracle.
    const auto& t = core.tables;
    const auto& methods = image.methods;
    const auto find_call = [&](const Method& caller, std::string_view name) -> const Method& {
        Function body;
        body.method = &caller;
        decode(core, body);
        for (const auto& site : body.code) {
            if (site.op != 0x28 || site.operand >> 24 != 6) continue;
            const auto& target = methods.at((site.operand & 0xffffffu) - 1);
            if (target.name == name) return target;
        }
        throw std::runtime_error("missing managed array call");
    };
    const auto& array_copy = find_call(entry, "Copy");
    const auto& move = find_call(array_copy, "Memmove");
    const auto& pinning = find_call(move, "MemmoveInternal");
    const auto& import = find_call(pinning, "MemmoveInternal");
    check(import.il_size == 0 && (import.flags & 0x2000), "missing native buffer call");
    size_t negatives = 0;
    for (const auto* method : {&array_copy, &move, &pinning}) {
        Function body;
        body.method = method;
        decode(core, body);
        bool branch = false, read = false;
        for (const auto& site : body.code) {
            const auto offset = method->il_offset + site.il;
            if (method == &array_copy && site.op == 0x6f) {
                reject([&] { changed(offset, 0x28); }, "array length wrong call opcode");
                ++negatives;
            }
            if (method == &move && site.op == 0x44 && !branch) {
                reject([&] { changed(offset, 0x3f); }, "signed overlap comparison");
                branch = true;
                ++negatives;
            }
            if (method == &move && site.op == 0x28 && site.operand >> 24 == 43 && !read) {
                const auto spec = t.blob(t.get(43, site.operand & 0xffffffu, 1));
                if (image.bytes.at(spec.offset + spec.size - 1) == 8) {
                    reject([&] { changed(spec.offset + spec.size - 1, 9); }, "unsigned word read");
                    read = true;
                    ++negatives;
                }
            }
            if (method == &pinning && site.op == 0x0c && !branch) {
                reject([&] { changed(offset, 0x0a); }, "wrong array pin");
                branch = true;
                ++negatives;
            }
        }
    }
    for (uint32_t row = 1; row <= t.count(28); ++row) {
        if (t.get(28, row, 1) != (((import.token & 0xffffffu) << 1) | 1u)) continue;
        const auto pos = t.offset(28, row, 0);
        reject([&] { changed(pos, static_cast<uint8_t>(image.bytes.at(pos) ^ 1u)); }, "QCall import attributes");
        ++negatives;
    }
    check(negatives == 6, "incomplete nested mutation probes");
}

}  // namespace

int main(int argc, char** argv) try {
    check(argc == 6, "expected oracle.txt, Oracle.dll, CoreLib, Collections, Runtime");
    std::ifstream oracle(argv[1]);
    const auto source = read(argv[2]), implementation = read(argv[3]);
    const auto collections = read(argv[4]), runtime = read(argv[5]);
    const Module caller(source), core(implementation);
    metadata::AssemblyCatalog catalog;
    for (const auto* image : {&source, &implementation, &collections, &runtime}) {
        const metadata::PeView pe(image->bytes);
        catalog.add_view(pe, metadata::Tables(pe));
    }
    for (const auto name : {"set_Item", "RemoveAt", "Clear"}) {
        uint32_t token, target;
        check(bool(oracle >> token >> target), "missing site");
        const auto closed = metadata::close_instance_hierarchy(caller.pe, caller.tables, token,
            core.pe, core.tables, {}, {}, catalog);
        check(closed.method_token == target && closed.target_mvid == implementation.mvid &&
              closed.declaring_arguments.size() == 1 &&
              closed.declaring_arguments.front().kind == metadata::ElementType::I4 &&
              closed.arguments.empty(), "wrong physical closure");
        const auto& method = implementation.methods.at((target & 0xffffffu) - 1);
        const LinkedTarget binding{&implementation, &method, {{8}, {}}};
        check(method.name == name, "wrong mutation target");
        const LinkedListItem plan(core, binding);
        compare(plan, core, oracle);
        depth_and_owners(plan, core);
        mutations(core, binding);
    }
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
