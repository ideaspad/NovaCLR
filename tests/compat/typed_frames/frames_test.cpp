#include "checks.h"

#include "metadata/image.h"

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string_view>
#include <vector>

namespace typed_frames {

using typed::FrameMap;
using typed::Function;
using typed::Kind;
using typed::Plan;

const Function& method(const Plan& plan, std::string_view name) {
    for (const auto& pair : plan.methods) {
        if (pair.second.method->name == name) {
            return pair.second;
        }
    }
    throw std::runtime_error("expected reachable MethodDef missing");
}

uint32_t call_index(const Function& caller, const Function& callee) {
    for (uint32_t pc = 0; pc < caller.code.size(); ++pc) {
        const auto& instruction = caller.code[pc];
        if ((instruction.op == 0x28 || instruction.op == 0x6f) &&
            instruction.operand == callee.method->token) {
            return pc;
        }
    }
    throw std::runtime_error("expected call site missing");
}

namespace {

void check_layout(const Function& function) {
    check(function.frame_map != nullptr, "compile did not publish the verified map");
    const auto& map = *function.frame_map;
    const auto& layout = map.layout;
    check(layout.valid(), "invalid layout");
    const size_t retained = map.storage_bytes();
    check(retained > sizeof(map) && retained <= typed::frame_map_limit,
          "invalid retained map storage charge");
    check(layout.argument_count == function.signature.parameters.size() + size_t{function.signature.instance},
          "wrong argument count including receiver");
    check(layout.local_count == function.locals.size(), "wrong local count");
    check(layout.init_locals == function.method->init_locals, "lost InitLocals bit");
    check(layout.stack_capacity == function.method->max_stack, "lost MaxStack");
    check(layout.returns_void() == (function.signature.result.kind == Kind::Void), "wrong void return");
    point(map, 0, 0);
    for (uint32_t pc = 0; pc < function.code.size(); ++pc) {
        const auto* state = map.point(pc);
        check(state != nullptr, "fixture instruction missing its frame");
        check(state->slots.size() >= layout.stack_begin() && state->slots.size() <= layout.register_count(),
              "live slots exceed frame bounds");
        for (size_t i = 0; i < state->slots.size(); ++i) {
            const auto& value = state->slots[i].slot;
            check(value.valid() && value.kind != StackKind::Void, "invalid live slot");
            if (i >= layout.stack_begin()) {
                check(value.initialized, "unassigned evaluation slot");
            }
        }
    }
    check(!map.point(static_cast<uint32_t>(function.code.size())) && !map.point(UINT32_MAX),
          "out-of-range program counter has a map");
}

void check_arguments(const typed::FramePoint& state, size_t index, Lifetime lifetime) {
    address(state, index, lifetime);
    slot(state, index + 1, Kind::String, StackKind::Reference, Root::Object);
    slot(state, index + 2, Kind::Array, StackKind::Reference, Root::Object);
    slot(state, index + 3, Kind::I64, StackKind::I64, Root::None);
    slot(state, index + 4, Kind::F32, StackKind::Float, Root::None);
    slot(state, index + 5, Kind::F64, StackKind::Float, Root::None);
}

void check_update(const Plan& plan) {
    const auto& run = method(plan, "Run");
    const auto& update = method(plan, "Update");
    const auto& map = *run.frame_map;
    const uint32_t call = call_index(run, update);
    const auto& before = point(map, call, 6);
    slot(before, 0, Kind::I32, StackKind::I32, Root::None);
    slot(before, 1, Kind::I32, StackKind::I32, Root::None);
    slot(before, 2, Kind::Array, StackKind::Reference, Root::Object);
    check_arguments(before, map.layout.stack_begin(), Lifetime::Frame);
    check_arguments(point(*update.frame_map, 0, 0), 0, Lifetime::External);
    check(update.frame_map->layout.returns_void(), "void callee has a result");
    point(map, call + 1, 0);
}

void check_native_api(const Function& api) {
    constexpr Kind width = sizeof(void*) == 8 ? Kind::I64 : Kind::I32;
    struct Result {
        uint32_t opcode;
        size_t height;
        Kind storage;
        StackKind kind;
        const char* message;
    };
    // Project the original declarations, independent of how the call was bound.
    constexpr Result expected[] = {
        {0x73, 1, width, StackKind::NativeInt, "new IntPtr lost native width"},
        {0x28, 1, width, StackKind::NativeInt, "IntPtr.Add lost native width"},
        {0x7e, 2, width, StackKind::NativeInt, "IntPtr.Zero lost native width"},
        {0x28, 1, Kind::NativePair, StackKind::Value, "DivRem lost its value tuple"},
        {0x7b, 1, width, StackKind::NativeInt, "DivRem.Item1 lost native width"},
        {0x28, 1, Kind::I64, StackKind::I64, "IntPtr.ToInt64 must return a fixed-width integer"}
    };
    const auto& map = *api.frame_map;
    size_t seen = 0;
    for (uint32_t pc = 0; pc < api.code.size(); ++pc) {
        const auto op = api.code[pc].op;
        if (op != 0x73 && op != 0x28 && op != 0x7e && op != 0x7b) continue;
        check(seen < std::size(expected) && op == expected[seen].opcode, "unexpected native API sequence");
        const auto& result = expected[seen++];
        const auto& next = point(map, pc + 1, result.height);
        const size_t top = next.slots.size() - 1;
        check(next.slots[top].slot.kind == result.kind, result.message);
        slot(next, top, result.storage, result.kind, Root::None);
    }
    check(seen == std::size(expected), "native API call missing");
}

void check_native(const Plan& plan) {
    check_native_api(method(plan, "NativeApi"));
    const auto& caller = method(plan, "Native");
    const auto& map = *caller.frame_map;
    const Kind storage = sizeof(void*) == 8 ? Kind::I64 : Kind::I32;
    check(map.layout.local_count == 1, "expected the nint local");
    for (uint32_t pc = 0; pc < caller.code.size(); ++pc) {
        slot(*map.point(pc), 1, storage, StackKind::NativeInt, Root::None);
        if (caller.code[pc].op == 0xd3 || caller.code[pc].op == 0x06) {
            slot(point(map, pc + 1, 1), map.layout.stack_begin(), storage, StackKind::NativeInt, Root::None);
        }
    }
    for (const bool native : {true, false}) {
        const auto& callee = method(plan, native ? "Echo" : "KeepWide");
        const auto& body = *callee.frame_map;
        const auto kind = native ? StackKind::NativeInt : StackKind::I64;
        const auto type = native ? storage : Kind::I64;
        check(body.layout.result.kind == kind, "native int and long return types confused");
        slot(point(body, 0, 0), 0, type, kind, Root::None);
        slot(point(body, 1, 1), 1, type, kind, Root::None);
        const auto call = call_index(caller, callee);
        const size_t count = native ? 1 : 2; // KeepWide follows the left operand of xor.
        const size_t top = map.layout.stack_begin() + count - 1;
        slot(point(map, call, count), top, type, kind, Root::None);
        slot(point(map, call + 1, count), top, type, kind, Root::None);
    }
}

void check_native_fields(const typed::Module& module, const Plan& plan) {
    auto fn = method(plan, "NativeField");
    constexpr Kind width = sizeof(void*) == 4 ? Kind::I32 : Kind::I64;
    constexpr uint8_t elements[] = {0x18, 0x19, 0x08, 0x0a, 0x0b}; // nint, nuint, int, long, ulong
    constexpr Kind storage[] = {width, width, Kind::I32, Kind::I64, Kind::I64};
    constexpr StackKind kinds[] = {StackKind::NativeInt, StackKind::NativeInt, StackKind::I32,
                                   StackKind::I64, StackKind::I64};
    uint32_t fields[std::size(elements)]{};
    size_t count = 0;
    for (uint32_t pc = 0; pc < fn.code.size(); ++pc) {
        const auto& ins = fn.code[pc];
        if (ins.op != 0x7b) continue;
        check(count < std::size(fields) && (ins.operand >> 24) == 4, "unexpected native field load");
        const auto signature = module.tables.blob(module.tables.get(4, ins.operand & 0xffffffu, 2));
        check(signature.size == 2 && module.image.bytes.at(signature.offset + 1) == elements[count],
              "unexpected FieldDef element");
        const auto& loaded = *fn.frame_map->point(pc + 1);
        slot(loaded, loaded.slots.size() - 1, storage[count], kinds[count], Root::None);
        fields[count++] = ins.operand;
    }
    check(count == std::size(fields) && fn.locals.at(0).kind == Kind::Struct,
          "missing native struct field or receiver");

    // The C# path loads values. These verifier-only graphs select an address
    // from the same struct and discard it without an indirect instruction.
    fn.frame_map.reset();
    fn.code = {
        instruction(0, 0x02), instruction(1, 0x2d, 0, 5),
        instruction(3, 0x12), instruction(5, 0x7c), instruction(10, 0x2b, 0, 7),
        instruction(12, 0x12), instruction(14, 0x7c), instruction(19, 0x26),
        instruction(20, 0x16), instruction(21, 0x2a)
    };
    for (size_t i = 0; i < count; ++i) {
        for (size_t j = 0; j < count; ++j) {
            fn.code[3].operand = fields[i];
            fn.code[6].operand = fields[j];
            if (i != j) {
                if (storage[i] == storage[j]) reject(module, plan, fn, 19, 5);
                continue;
            }
            const auto map = typed::verify_frame(module, plan, fn);
            const Kind address_kind = storage[i] == Kind::I64 ? Kind::NativeAddress : Kind::ByRef;
            const auto& ref = slot(point(*map, 7, 1), map->layout.stack_begin(),
                                   address_kind, StackKind::ByRef, Root::Interior);
            check(ref.slot.lifetime == Lifetime::Frame && ref.slot.access == Access::Writable,
                  "wrong field address lifetime or access");
        }
    }
    std::cerr << "Verified native field loads and field address joins\n";
}

#if UINTPTR_MAX == UINT32_MAX
// Run and Native both take Int32. Their first locals are Int32 and native
// int respectively. Keep the original signatures when replacing the graph.
void check_i4_origins(const typed::Module& module, const Plan& plan, bool native) {
    auto fn = plan.methods.at(plan.entry);
    fn.frame_map.reset();
    fn.code = {
        instruction(0, 0x02), instruction(1, native ? 0xd3 : 0x69), instruction(2, 0x0a),
        instruction(3, 0x02), instruction(4, 0x2d, 0, 7),
        instruction(6, 0x0f), instruction(8, 0x2b, 0, 8),
        instruction(10, 0x12), instruction(12, 0x26),
        instruction(13, 0x16), instruction(14, 0x2a)
    };
    for (unsigned mask = 0; mask < 4; ++mask) {
        fn.code[5].op = mask & 1 ? 0x12 : 0x0f; // ldloca.s or ldarga.s
        fn.code[7].op = mask & 2 ? 0x12 : 0x0f;
        if (native && (mask == 1 || mask == 2)) {
            // Discard the result. The mismatch must fail at the join itself.
            reject(module, plan, fn, 12, 5);
            continue;
        }
        const auto map = typed::verify_frame(module, plan, fn);
        const auto& merged = point(*map, 8, 1);
        slot(merged, 0, Kind::I32, StackKind::I32, Root::None);
        slot(merged, 1, Kind::I32, native ? StackKind::NativeInt : StackKind::I32, Root::None);
        address(merged, map->layout.stack_begin(), Lifetime::Frame);
    }
    if (native) std::cerr << "Verified 32-bit Int32 and native int address joins\n";
}
#endif

void check_cleanup(const Plan& plan) {
    const auto& function = method(plan, "Cleanup");
    const auto& map = *function.frame_map;
    check(function.handlers.size() == 2, "missing exception regions");
    const auto& caught = function.handlers.front();
    const auto& cleanup = function.handlers.back();
    check(caught.catch_type && !cleanup.catch_type && !cleanup.fault, "unexpected exception regions");
    const auto& error = point(map, caught.handler, 1).slots.back();
    check(error.slot.root == Root::Object && error.slot.kind == StackKind::Reference,
          "catch entry lost the exception root");
    const auto& empty = point(map, cleanup.handler, 0);
    slot(empty, 1, Kind::I32, StackKind::I32, Root::None);
    for (const auto& region : function.handlers) {
        bool collected = false;
        for (uint32_t pc = region.handler; pc < region.handler_end; ++pc) {
            if (is_collection(plan, function.code[pc])) {
                slot(point(map, pc, 0), 2, Kind::Array, StackKind::Reference, Root::Object);
                collected = true;
            }
        }
        check(collected, "missing GC during catch or finally");
    }
}

void check_receiver(const Plan& plan) {
    const auto& caller = method(plan, "Instance");
    const auto& callee = method(plan, "Add");
    const auto& entry = point(*callee.frame_map, 0, 0);
    const auto& receiver = slot(entry, 0, Kind::Object, StackKind::Reference, Root::Object);
    check(receiver.type.token == callee.owner && callee.owner != 0, "receiver lost declaring type");
    slot(entry, 1, Kind::I32, StackKind::I32, Root::None);
    const auto& map = *caller.frame_map;
    const auto& call = point(map, call_index(caller, callee), 2);
    const auto& argument = slot(call, map.layout.stack_begin(), Kind::Object, StackKind::Reference, Root::Object);
    check(receiver.type == argument.type, "receiver identity differs across call");
}

void check_values(const Plan& plan) {
    const auto& caller = method(plan, "Aggregate");
    const auto& create = method(plan, "CreatePayload");
    const auto& collect = method(plan, "Collect");
    const auto& callee = method(plan, "Score");
    const auto& map = *caller.frame_map;
    const auto& args = point(*callee.frame_map, 0, 0);
    const auto nested = call_index(caller, collect);
    const auto consume = call_index(caller, callee);
    check(nested + 1 == consume && map.layout.local_count == 1,
          "expected a single Payload copy held across the collection");
    const auto& result = create.frame_map->layout.result;
    check(result.kind == StackKind::Value && result.root == Root::Aggregate &&
          result.root_layout == args.slots.at(0).type.token, "lost returned aggregate root");
    const auto& returned = point(map, call_index(caller, create) + 1, 1);
    const auto& paused = point(map, nested, 3);
    const auto& call = point(map, consume, 3);
    slot(args, 2, Kind::I32, StackKind::I32, Root::None);
    slot(paused, 1, Kind::Struct, StackKind::Value, Root::None);
    for (size_t i = 0; i < 2; ++i) {
        const auto root = i == 0 ? Root::Aggregate : Root::None;
        const auto& arg = slot(args, i, Kind::Struct, StackKind::Value, root);
        const auto layout = i == 0 ? arg.type.token : 0u;
        check((arg.type.token >> 24) == 2 && arg.slot.root_layout == layout, "wrong struct argument layout");
        const auto same_value = [&](const typed::FramePoint& state, size_t index) {
            const auto& copy = slot(state, index, Kind::Struct, StackKind::Value, root);
            check(arg.type == copy.type && copy.slot.root_layout == layout, "lost struct layout across GC");
        };
        // At CreatePayload's return, Offset is still in the first local.
        same_value(returned, i == 0 ? map.layout.stack_begin() : 1);
        same_value(paused, map.layout.stack_begin() + i);
        same_value(call, map.layout.stack_begin() + i);
    }
}

void check_suspended(const Plan& plan, bool interior) {
    const auto& caller = method(plan, interior ? "Interior" : "Suspended");
    const auto& collect = method(plan, "Collect");
    const auto& read = method(plan, interior ? "InteriorValue" : "Read");
    const auto& map = *caller.frame_map;
    check(!map.layout.local_count, "fixture must not retain another copy through a local");
    const auto nested = call_index(caller, collect);
    const auto consume = call_index(caller, read);
    check(nested + 1 == consume, "first argument must stay live across the collection call");
    for (uint32_t pc : {nested, consume}) {
        const auto& live = point(map, pc, 2);
        if (interior) {
            address(live, map.layout.stack_begin(), Lifetime::External);
        } else {
            slot(live, map.layout.stack_begin(), Kind::Array, StackKind::Reference, Root::Object);
        }
        slot(live, map.layout.stack_begin() + 1, Kind::I32, StackKind::I32, Root::None);
    }
    const auto& args = point(*read.frame_map, 0, 0);
    if (interior) {
        address(args, 0, Lifetime::External);
    } else {
        slot(args, 0, Kind::Array, StackKind::Reference, Root::Object);
    }
    slot(args, 1, Kind::I32, StackKind::I32, Root::None);
    bool collected = false;
    for (const auto& ins : collect.code) {
        if (is_collection(plan, ins)) {
            collected = true;
        }
    }
    check(collected, "fixture lost its explicit GC call");
    if (!interior) {
        const int32_t input = INT32_MAX - 1;
        try {
            (void)typed::execute(plan, &input, 1, 1000000, 64);
            throw std::runtime_error("checked addition unexpectedly succeeded");
        } catch (const novaclr::ir::Error& failure) {
            check(failure.status == 6 && failure.reason &&
                  std::string_view{failure.reason} == "System.OverflowException", "wrong checked exception");
            check(failure.token == read.method->token, "lost throwing method");
            bool found = false;
            for (const auto& ins : read.code) {
                if (ins.op == 0xd6 && ins.il == failure.il_offset) {
                    found = true;
                }
            }
            check(found, "lost checked addition IL offset");
            std::cerr << failure.reason << '\n';
        }
    }
}

void check_varargs(const Plan& plan) {
    const auto& caller = method(plan, "Varargs");
    const auto& fold = method(plan, "Fold");
    const auto& body = *fold.frame_map;
    check(fold.method->calling_convention == 5 && body.layout.argument_count == 1,
          "optional arguments must not be part of the fixed declaration");
    slot(point(body, 0, 0), 0, Kind::I32, StackKind::I32, Root::None);
    bool empty = false;
    bool three = false;
    for (uint32_t pc = 0; pc < caller.code.size(); ++pc) {
        const auto& ins = caller.code[pc];
        if (ins.op != 0x28) continue;
        const auto& call = plan.calls.at(ins.operand);
        check(call.method == fold.method->token && call.id == 1, "wrong vararg declaration");
        const auto total = call.signature.parameters.size();
        const auto& before = point(*caller.frame_map, pc, total);
        for (size_t i = 0; i < total; ++i) {
            slot(before, caller.frame_map->layout.stack_begin() + i, Kind::I32, StackKind::I32, Root::None);
        }
        point(*caller.frame_map, pc + 1, 1);
        empty |= total == 1;
        three |= total == 4;
    }
    check(empty && three, "expected zero and three optional arguments");
    bool collected = false;
    bool extracted = false;
    for (uint32_t pc = 0; pc < fold.code.size(); ++pc) {
        const auto& ins = fold.code[pc];
        if (is_collection(plan, ins)) {
            const auto& state = point(body, pc, 0);
            for (size_t i = body.layout.argument_count; i < body.layout.stack_begin(); ++i) {
                if (state.slots[i].type.kind != Kind::Array) continue;
                check(fold.locals.at(i - body.layout.argument_count).kind == Kind::Array,
                      "optional argument slots shifted verified local indices");
                slot(state, i, Kind::Array, StackKind::Reference, Root::Object);
                collected = true;
            }
        }
        if (ins.op == 0xc2) { // refanyval consumes GetNextArg's typed reference.
            const auto& state = *body.point(pc);
            check(state.slots.size() > body.layout.stack_begin(), "expected typed reference");
            const auto& ref = slot(state, state.slots.size() - 1, Kind::TypedRef, StackKind::ByRef, Root::Interior);
            check(ref.slot.lifetime == Lifetime::Frame, "vararg slot must not escape its frame");
            extracted = true;
        }
    }
    check(collected && extracted, "missing vararg GC root or typed argument read");
}

// The numeric type is part of the pointee contract even when the CLI
// evaluation stack uses I8 for all three declarations.
void check_wide_origins(const typed::Module& module, const Plan& plan) {
    auto fn = method(plan, "Weigh");
    check(fn.signature.parameters.size() == 4, "missing signed/unsigned/native declarations");
    fn.code = {
        instruction(0, 0x16), instruction(1, 0x2d, 0, 4),
        instruction(3, 0x0f, 0), instruction(5, 0x2b, 0, 5),
        instruction(7, 0x0f, 1), instruction(9, 0x4c),
        instruction(10, 0x69), instruction(11, 0x2a)
    };
    const auto map = typed::verify_frame(module, plan, fn);
    const auto& address = slot(point(*map, 5, 1), map->layout.stack_begin(),
                               Kind::NativeAddress, StackKind::ByRef, Root::Interior);
    check(address.slot.lifetime == Lifetime::Frame && address.slot.access == Access::Writable,
          "lost signed argument lifetime");
    fn.code[4].operand = 2;
    reject(module, plan, fn, 9, 5); // ulong
    if constexpr (sizeof(void*) == 8) {
        fn.code[4].operand = 3;
        reject(module, plan, fn, 9, 5); // nint on x64
    }

    fn = method(plan, "WideJoin");
    auto uninitialized = *fn.method;
    uninitialized.init_locals = false;
    fn.method = &uninitialized;
    // Only one local is initialized. Discard at the join so neither arm
    // can fail first on a load through the address.
    fn.code = {
        instruction(0, 0x17), instruction(1, 0x6a), instruction(2, 0x0a),
        instruction(3, 0x02), instruction(4, 0x2d, 0, 7),
        instruction(6, 0x12, 0), instruction(8, 0x2b, 0, 8),
        instruction(10, 0x12, 1), instruction(12, 0x26),
        instruction(13, 0x16), instruction(14, 0x2a)
    };
    reject(module, plan, fn, 12, 5);
    fn.code[2] = instruction(2, 0x0b, 1);
    reject(module, plan, fn, 12, 5);
}

void check_wide_join(const Function& fn, std::string_view name) {
    const auto& map = *fn.frame_map;
    const uint32_t tag = name == "SingleJoin" ? 12u : name == "DoubleJoin" ? 13u : 0u;
    const uint32_t load = tag == 12 ? 0x4e : tag == 13 ? 0x4f : 0x4c;
    const uint32_t store = tag == 12 ? 0x56 : tag == 13 ? 0x57 : 0x55;
    bool read = false, written = false;
    for (uint32_t pc = 0; pc < fn.code.size(); ++pc) {
        const auto op = fn.code[pc].op;
        if (op != load && op != store) continue;
        const auto& state = point(map, pc, 2);
        const size_t first = map.layout.stack_begin();
        const auto& ref = slot(state, first, Kind::NativeAddress, StackKind::ByRef, Root::Interior);
        check(ref.type.token == tag && ref.slot.lifetime == Lifetime::Frame &&
              ref.slot.access == Access::Writable, "incorrect merged numeric address");
        if (op == load) {
            const auto& copy = slot(state, first + 1, Kind::NativeAddress, StackKind::ByRef, Root::Interior);
            check(copy.type == ref.type && copy.slot.lifetime == ref.slot.lifetime &&
                  copy.slot.access == ref.slot.access, "dup changed the selected address");
            read = true;
        } else {
            written = true;
        }
    }
    check(read && written, "missing numeric indirect load or store");
}

void inspect(const typed::Image& image) {
    const typed::Module module(image);
    size_t methods = 0;
    constexpr std::string_view entries[] = {
        "Run", "Native", "Cleanup", "Instance", "Aggregate", "Suspended", "Interior",
        "WideJoin", "UnsignedJoin", "SingleJoin", "DoubleJoin",
        "Sequences", "Adapt", "ContextViews", "SuspendedViews",
#ifdef _WIN32
        "Varargs",
#endif
    };
    for (const auto name : entries) {
        const typed::Method* entry = nullptr;
        check(novaclr::metadata::resolve_method(image, "TypedFrames", name, "i32(i32)", entry) == 0 && entry,
              "missing fixture entry");
        const auto plan = typed::compile(image, *entry);
        for (const auto& pair : plan.methods) {
            check_layout(pair.second);
            ++methods;
        }
        if (name == "Run") {
            check_update(plan);
            check_flow(module, plan);
#if UINTPTR_MAX == UINT32_MAX
            check_i4_origins(module, plan, false);
#endif
        } else if (name == "Native") {
            check_native(plan);
#if UINTPTR_MAX == UINT32_MAX
            check_i4_origins(module, plan, true);
#endif
            check_native_fields(module, plan);
        } else if (name == "WideJoin" || name == "UnsignedJoin" ||
                   name == "SingleJoin" || name == "DoubleJoin") {
            check_wide_join(method(plan, name), name);
            if (name == "WideJoin") check_wide_origins(module, plan);
        } else if (name == "Cleanup") {
            check_cleanup(plan);
        } else if (name == "Instance") {
            check_receiver(plan);
        } else if (name == "Aggregate") {
            check_values(plan);
        } else if (name == "Sequences" || name == "Adapt" || name == "ContextViews" ||
                   name == "SuspendedViews") {
            check_sequences(module, plan);
        } else if (name == "Varargs") {
            check_varargs(plan);
        } else {
            check_suspended(plan, name == "Interior");
        }
        for (const int32_t value : {INT32_MIN, -19, -1, 0, 1, 2, 7, INT32_MAX}) {
            const auto result = typed::execute(plan, &value, 1, 1000000, 64);
            std::cout << name << '\t' << value << '\t' << result << '\n';
        }
    }
    std::cerr << methods << " method frame maps checked across separate entry plans\n";
}

}  // namespace
}  // namespace typed_frames

int main(int argc, char** argv) {
    try {
        typed_frames::check(argc == 2, "expected fixture path");
        std::ifstream file(argv[1], std::ios::binary);
        const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
        typed_frames::check(!file.bad() && !bytes.empty(), "cannot read fixture");
        typed_frames::inspect(novaclr::metadata::parse_image(bytes.data(), bytes.size()));
        return 0;
    } catch (const novaclr::metadata::ParseError& error) {
        std::cerr << "metadata status " << error.status << " offset " << error.offset << ' ' << error.reason << '\n';
    } catch (const novaclr::ir::Error& error) {
        std::cerr << "typed status " << error.status << " method " << std::hex << error.token
                  << " IL_" << error.il_offset << ' ' << error.reason << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
