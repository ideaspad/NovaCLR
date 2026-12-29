#include "metadata/image.h"
#include "novaclr.h"
#include "vm/typed/frame_map.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace typed = novaclr::vm::typed;
using novaclr::ir::stack::Root;

constexpr const char* entries[] = {
    "ArrayRoot", "ViaAggregate", "InteriorField", "Cleanup", "Catch", "Merge",
    "WeakGone", "WeakLive", "StaticEntry", "ViaSpan", "InteriorJoin", "RefRecursion",
    "ViaFilter", "FilterTrue", "FilterFalse", "FilterThrows", "UnwindInterior", "ReturnInterior",
    "ReturnedOffset", "ReturnedPayload"
};
constexpr std::array<int32_t, 5> inputs = {INT32_MIN, -13, 0, 37, INT32_MAX};

void check(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void check_status(int32_t status, const char* name) {
    if (status) {
        char diagnostic[1024] = {};
        uint32_t needed = 0;
        (void)novaclr_diagnostic(diagnostic, sizeof(diagnostic), &needed);
        std::cerr << name << " ABI status " << status << ' ' << diagnostic << '\n';
        throw std::runtime_error("public invocation failed");
    }
}

typed::Plan compile_entry(const typed::Image& image, const char* name) {
    const typed::Method* entry = nullptr;
    check(novaclr::metadata::resolve_method(image, "FrameRoots", name, "i32(i32)", entry) == 0 && entry,
          "missing test method");
    return typed::compile(image, *entry);
}

const typed::Function& caller(const typed::Plan& plan, Root expected) {
    const auto& fn = plan.methods.at(plan.entry);
    check(fn.frame_map && fn.locals.empty(), "suspended caller should have no local root");
    const auto& map = *fn.frame_map;
    for (uint32_t pc = 0; pc < fn.code.size(); ++pc) {
        const auto& ins = fn.code[pc];
        if (ins.op != 0x28 || plan.methods.at(ins.operand).method->name != "Collect") {
            continue;
        }
        // Collect consumes its argument, leaving only the first argument
        // of the next call on the suspended caller's evaluation stack.
        const auto* point = map.point(pc);
        const auto base = map.layout.stack_begin();
        check(point && point->slots.size() == base + 2, "wrong suspended height");
        const auto& first = point->slots[base];
        check(first.slot.root == expected && point->slots[base + 1].slot.root == Root::None,
              "wrong root in suspended prefix");
        if (expected == Root::Aggregate) {
            check(first.type.kind == typed::Kind::Struct && first.type.token &&
                  first.slot.root_layout == first.type.token, "lost aggregate root layout");
        }
        return fn;
    }
    throw std::runtime_error("missing collection call");
}

void reject_map(typed::Plan copy, std::shared_ptr<const typed::FrameMap> replacement) {
    auto& fn = copy.methods.at(copy.entry);
    fn.frame_map = replacement;
    for (int attempt = 0; attempt < 2; ++attempt) {
        try {
            (void)typed::execute(copy, inputs.data(), 1, 1000000, 64);
            throw std::runtime_error("accepted foreign or missing frame map");
        } catch (const novaclr::ir::Error& error) {
            check(error.status == 3 && error.token == fn.method->token && error.il_offset == 0,
                  "frame map mismatch did not fail at method entry");
        }
    }
}

void test_map_identity(const typed::Image& image, const typed::Image& other) {
    const auto array = compile_entry(image, "ArrayRoot");
    const auto aggregate = compile_entry(image, "ViaAggregate");
    const auto clone = compile_entry(other, "ArrayRoot");
    const auto& original = caller(array, Root::Object);
    const auto& alternate = caller(aggregate, Root::Aggregate);
    const auto& foreign = caller(clone, Root::Object);
    const auto& a = original.frame_map->layout;
    const auto& b = alternate.frame_map->layout;
    check(original.method->token != alternate.method->token &&
          a.argument_count == b.argument_count && a.local_count == b.local_count &&
          a.stack_capacity == b.stack_capacity && a.result.kind == b.result.kind &&
          a.init_locals == b.init_locals && original.code.size() == alternate.code.size(),
          "different method must have same frame dimensions");
    check(original.method->token == foreign.method->token && original.method != foreign.method,
          "expected identical token in a distinct image");
    reject_map(array, nullptr);
    reject_map(array, alternate.frame_map);
    reject_map(array, foreign.frame_map);
    const auto copy = array;
    check(typed::execute(copy, inputs.data(), 1, 1000000, 64) ==
          typed::execute(array, inputs.data(), 1, 1000000, 64), "valid plan copy rejected");
}

void check_filter_stacks(const typed::Plan& plan) {
    for (const auto& item : plan.methods) {
        const auto& fn = item.second;
        if (fn.method->name != "DuringFilter") {
            continue;
        }
        const auto& map = *fn.frame_map;
        const auto base = map.layout.stack_begin();
        bool object = false, interior = false, aggregate = false, active = false;
        for (uint32_t pc = 0; pc < fn.code.size(); ++pc) {
            const auto& ins = fn.code[pc];
            if (ins.op != 0x28) {
                continue;
            }
            const auto& name = plan.methods.at(ins.operand).method->name;
            const auto* state = map.point(pc);
            check(state != nullptr, "missing filter caller map");
            if (name == "ObserveFilter") {
                // After consuming three arguments, the filter still has its own
                // array and an I4. The interrupted call retains just one item.
                check(state->slots.size() == base + 5 &&
                      state->slots[base].type.kind == typed::Kind::Array &&
                      state->slots[base].slot.root == Root::Object &&
                      state->slots[base + 1].slot.root == Root::None, "wrong active filter prefix");
                active = true;
            }
            if (name != "ThrowInside") {
                continue;
            }
            check(state->slots.size() == base + 2 && state->slots.back().slot.root == Root::None,
                  "wrong interrupted call height");
            for (size_t i = 0; i < base; ++i) {
                const auto& variable = state->slots[i];
                check(variable.slot.root == Root::None || variable.type.kind == typed::Kind::WeakTarget,
                      "test accidentally keeps a strong reference in a variable");
            }
            const auto& value = state->slots[base];
            object |= value.type.kind == typed::Kind::Array && value.slot.root == Root::Object;
            interior |= value.type.kind == typed::Kind::ByRef && value.slot.root == Root::Interior;
            aggregate |= value.type.kind == typed::Kind::Struct && value.slot.root == Root::Aggregate &&
                         value.slot.root_layout == value.type.token;
        }
        check(object && interior && aggregate && active, "missing filter root case");
        return;
    }
    throw std::runtime_error("missing caller with a filter");
}

void check_unwind_local(const typed::Plan& plan) {
    for (const auto& item : plan.methods) {
        const auto& fn = item.second;
        if (fn.method->name != "HoldUntilUnwind") {
            continue;
        }
        const auto& map = *fn.frame_map;
        const auto base = map.layout.stack_begin();
        for (uint32_t pc = 0; pc < fn.code.size(); ++pc) {
            const auto& ins = fn.code[pc];
            if (ins.op != 0x28 || plan.methods.at(ins.operand).method->name != "ThrowInside") {
                continue;
            }
            const auto* state = map.point(pc);
            check(state && state->slots.size() == base + 1 &&
                  state->slots.back().slot.root == Root::None, "unexpected throwing call prefix");
            size_t interiors = 0;
            for (size_t i = 0; i < base; ++i) {
                const auto& variable = state->slots[i];
                if (variable.slot.root == Root::None || variable.type.kind == typed::Kind::WeakTarget) {
                    continue;
                }
                check(i >= map.layout.argument_count && variable.type.kind == typed::Kind::ByRef &&
                      variable.slot.root == Root::Interior, "unexpected additional unwind root");
                ++interiors;
            }
            check(interiors == 1, "expected a single interior local at exception search");
            return;
        }
    }
    throw std::runtime_error("missing throwing call with live interior local");
}

void check_returned_root(const typed::Plan& plan, std::string_view caller_name, typed::Kind expected) {
    for (const auto& item : plan.methods) {
        const auto& fn = item.second;
        if (fn.method->name != caller_name) continue;
        const auto& map = *fn.frame_map;
        for (uint32_t pc = 0; pc < fn.code.size(); ++pc) {
            const auto& ins = fn.code[pc];
            if (ins.op != 0x28 || plan.methods.at(ins.operand).method->name != "CheckSibling") continue;
            const auto* point = map.point(pc);
            check(point && point->slots.size() >= map.layout.stack_begin() + 2,
                  "missing collection observer arguments");
            // Exclude the integer and weak witness consumed by CheckSibling.
            // No strong reference other than the returned alias should remain.
            size_t aliases = 0;
            for (size_t i = 0; i + 2 < point->slots.size(); ++i) {
                const auto& value = point->slots[i];
                if (value.slot.root == Root::None || value.type.kind == typed::Kind::WeakTarget) continue;
                check(value.type.kind == expected && value.slot.root == Root::Interior &&
                      value.slot.lifetime == novaclr::ir::stack::Lifetime::External &&
                      value.slot.access == novaclr::ir::stack::Access::Writable,
                      "unexpected owner or lifetime for returned alias");
                ++aliases;
            }
            check(aliases == 1, "expected a single returned interior root");
            return;
        }
    }
    throw std::runtime_error("missing sibling observer");
}

void compare_rows(const typed::Image& image, uint64_t context, uint64_t assembly, std::istream& rows) {
    for (const auto* name : entries) {
        const auto plan = compile_entry(image, name);
        if (std::string_view{name} == "FilterTrue") {
            check_filter_stacks(plan);
        } else if (std::string_view{name} == "UnwindInterior") {
            check_unwind_local(plan);
        } else if (std::string_view{name} == "ReturnedOffset") {
            check_returned_root(plan, "ViaReturnedOffset", typed::Kind::ByRef);
        } else if (std::string_view{name} == "ReturnedPayload") {
            check_returned_root(plan, "ViaReturnedPayload", typed::Kind::StructAddress);
        }
        uint64_t method = 0;
        check_status(novaclr_resolve(context, assembly, "FrameRoots", name, "i32(i32)", &method), name);
        std::array<int32_t, inputs.size()> batch{};
        check_status(novaclr_invoke_i32_batch(context, method, inputs.data(), 1,
                                              static_cast<uint32_t>(inputs.size()), batch.data()), name);
        for (size_t i = 0; i < inputs.size(); ++i) {
            std::string recorded;
            int32_t argument = 0, expected = 0;
            check((rows >> recorded >> argument >> expected) && recorded == name && argument == inputs[i],
                  "incomplete or reordered .NET reference");
            const auto direct = typed::execute(plan, &argument, 1, 1000000, 64);
            int32_t single = 0;
            check_status(novaclr_invoke_i32(context, method, &argument, 1, &single), name);
            if (direct != expected || single != expected || batch[i] != expected) {
                std::cerr << name << '(' << argument << ") expected " << expected << " got "
                          << direct << " typed, " << single << " single, " << batch[i] << " batch\n";
                throw std::runtime_error("frame root behavior differs");
            }
        }
    }
    rows >> std::ws;
    check(rows.eof() && !rows.bad(), "unexpected reference data");
}

}  // namespace

int main(int argc, char** argv) {
    uint64_t context = 0;
    try {
        check(argc == 3, "expected DLL and .NET output");
        std::ifstream file(argv[1], std::ios::binary);
        const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
        check(!file.bad() && !bytes.empty() && bytes.size() <= UINT32_MAX, "invalid fixture DLL");
        const auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
        test_map_identity(image, novaclr::metadata::parse_image(bytes.data(), bytes.size()));
        std::ifstream rows(argv[2]);
        check(rows.good(), "missing .NET reference");
        uint64_t assembly = 0;
        check_status(novaclr_create(NOVACLR_ABI_V1, &context), "create");
        check_status(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly), "load");
        compare_rows(image, context, assembly, rows);
        check_status(novaclr_destroy(context), "destroy");
        std::cout << std::size(entries) * inputs.size()
                  << " GC cases match typed, single and batch. Three map rejections repeated.\n";
        return 0;
    } catch (const novaclr::metadata::ParseError& error) {
        std::cerr << "metadata status " << error.status << " offset " << error.offset << ' ' << error.reason << '\n';
    } catch (const novaclr::ir::Error& error) {
        std::cerr << "typed status " << error.status << " method " << std::hex << error.token
                  << " IL_" << error.il_offset << ' ' << error.reason << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    if (context) {
        (void)novaclr_destroy(context);
    }
    return 1;
}
