#include "checks.h"

#include <cstdint>
#include <iostream>
#include <string>

namespace typed_frames {
namespace {

using typed::Function;
using typed::Kind;
using typed::Module;
using typed::Plan;

// Only the decoded graph is synthetic. Keep the declaring class, literal and
// token from the real image, but do not borrow its signature for a new graph.
struct Graph {
    typed::Method method;
    Function function;

    explicit Graph(const Plan& plan) : method(*plan.methods.at(plan.entry).method),
                                       function(plan.methods.at(plan.entry)) {
        method.signature_size = 0;
        method.local_signature = 0;
        method.max_stack = 2;
        method.init_locals = false;
        function.method = &method;
        function.frame_map.reset();
        function.locals.clear();
        function.code.clear();
    }

    Graph(const Graph&) = delete;
    Graph& operator=(const Graph&) = delete;
};

}  // namespace

void reject(const Module& module, const Plan& plan, const Function& function, uint32_t il, int32_t status) {
    const auto& source = plan.methods.at(function.method->token);
    const auto original = source.frame_map;
    auto published = original;
    std::string first_reason;
    for (int attempt = 0; attempt < 2; ++attempt) {
        try {
            published = typed::verify_frame(module, plan, function);
        } catch (const novaclr::ir::Error& error) {
            if (error.token != function.method->token || error.il_offset != il || error.status != status) {
                throw;
            }
            check(error.reason && *error.reason, "missing first-error reason");
            if (!attempt) {
                first_reason = error.reason;
            }
            check(first_reason == error.reason, "nondeterministic first error");
            check(published == original && source.frame_map == original,
                  "failure replaced a verified map");
            continue;
        }
        throw std::runtime_error("invalid typed graph admitted at IL offset " + std::to_string(il));
    }
}

namespace {

void check_joins(const Module& module, const Plan& plan) {
    Graph graph(plan);
    auto& fn = graph.function;
    const auto literal = plan.literals.begin()->first;
    fn.locals = {{Kind::String}, {Kind::ByRef}};
    graph.method.local_count = 2;
    // Both incoming stacks contain one reference. The join widens null
    // to string and the store proves assignment, regardless of queue order.
    fn.code = {
        instruction(0, 0x02), instruction(1, 0x2d, 0, 4),
        instruction(3, 0x14), instruction(4, 0x2b, 0, 5),
        instruction(6, 0x72, literal), instruction(11, 0x0a),
        instruction(12, 0x06), instruction(13, 0x26), instruction(14, 0x2b, 0, 10),
        instruction(16, 0x00), instruction(17, 0x17), instruction(18, 0x2a)
    };
    const auto map = typed::verify_frame(module, plan, fn);
    const auto& entry = point(*map, 0, 0);
    slot(entry, 1, Kind::String, StackKind::Reference, Root::Object, false);
    slot(entry, 2, Kind::ByRef, StackKind::ByRef, Root::Interior, false);
    slot(point(*map, 5, 1), 3, Kind::String, StackKind::Reference, Root::Object);
    slot(point(*map, 6, 0), 1, Kind::String, StackKind::Reference, Root::Object);
    check(!map->point(9), "unreachable instruction acquired a map");

    // A pop at the join is individually valid on either incoming stack.
    // The verifier must reject mismatched types even at the same height.
    fn.code[2] = instruction(3, 0x17);
    fn.code[5] = instruction(11, 0x26);
    fn.code[6] = instruction(12, 0x16);
    reject(module, plan, fn, 11);
    fn.code[2] = instruction(3, 0x00);
    fn.code[5] = instruction(11, 0x00);
    reject(module, plan, fn, 11);
}

void check_assignment(const Module& module, const Plan& plan) {
    Graph graph(plan);
    auto& fn = graph.function;
    fn.locals = {{Kind::String}};
    graph.method.local_count = 1;
    // The branch to the join skips the only store.
    fn.code = {
        instruction(0, 0x02), instruction(1, 0x2d, 0, 4),
        instruction(3, 0x14), instruction(4, 0x0a),
        instruction(5, 0x06), instruction(6, 0x26), instruction(7, 0x16), instruction(8, 0x2a)
    };
    reject(module, plan, fn, 5);
    graph.method.init_locals = true;
    const auto map = typed::verify_frame(module, plan, fn);
    slot(point(*map, 4, 0), 1, Kind::String, StackKind::Reference, Root::Object);

    // InitLocals makes a null object valid, never a zero managed address.
    fn.locals = {{Kind::ByRef}};
    fn.code = {instruction(0, 0x06), instruction(1, 0x4a), instruction(2, 0x2a)};
    reject(module, plan, fn, 0);
    fn.locals = {{Kind::I32}};
    graph.method.init_locals = false;
    fn.code = {instruction(0, 0x12), instruction(2, 0x4a), instruction(3, 0x2a)};
    reject(module, plan, fn, 2);
}

void check_cleanup_paths(const Module& module, const Plan& plan) {
    Graph graph(plan);
    auto& fn = graph.function;
    fn.locals = {{Kind::String}};
    graph.method.local_count = 1;
    // Two leaves share one finally, but only the first successor can read
    // the string. An exception can also unwind before the first store.
    fn.handlers = {{0, 6, 6, 8, 0}};
    fn.code = {
        instruction(0, 0x02), instruction(1, 0x2d, 0, 5),
        instruction(3, 0x72, plan.literals.begin()->first), instruction(8, 0x0a),
        instruction(9, 0xde, 0, 8), instruction(11, 0xde, 0, 12),
        instruction(13, 0x00), instruction(14, 0xdc),
        instruction(15, 0x06), instruction(16, 0x26), instruction(17, 0x17), instruction(18, 0x2a),
        instruction(19, 0x16), instruction(20, 0x2a)
    };
    const auto map = typed::verify_frame(module, plan, fn);
    slot(point(*map, 4, 0), 1, Kind::String, StackKind::Reference, Root::Object);
    slot(point(*map, 5, 0), 1, Kind::String, StackKind::Reference, Root::Object, false);
    for (uint32_t pc : {6u, 7u}) {
        slot(point(*map, pc, 0), 1, Kind::String, StackKind::Reference, Root::Object, false);
    }
    slot(point(*map, 8, 0), 1, Kind::String, StackKind::Reference, Root::Object);
    slot(point(*map, 12, 0), 1, Kind::String, StackKind::Reference, Root::Object, false);

    fn.code[5].target = 8;
    reject(module, plan, fn, 15);
    fn.code[5].target = 12;
    fn.code[6] = instruction(13, 0x06);
    reject(module, plan, fn, 13);
}

void check_native_merge(const Module& module, const Plan& plan) {
    Graph graph(plan);
    auto& fn = graph.function;
    graph.method.local_count = 0;
    constexpr bool wide = sizeof(void*) == 8;
    constexpr Kind storage = wide ? Kind::I64 : Kind::I32;
    constexpr StackKind fixed = wide ? StackKind::I64 : StackKind::I32;
    constexpr uint32_t convert = wide ? 0x6a : 0x69;
    // Native provenance requires agreement on both incoming paths. Test
    // both orders with a fixed-width integer of exactly the target width.
    fn.code = {
        instruction(0, 0x02), instruction(1, 0x2d, 0, 5),
        instruction(3, 0x02), instruction(4, 0xd3), instruction(5, 0x2b, 0, 7),
        instruction(7, 0x02), instruction(8, 0xe0), instruction(9, 0x69), instruction(10, 0x2a)
    };
    for (unsigned mask = 0; mask < 4; ++mask) {
        fn.code[3].op = (mask & 1) ? 0xd3 : convert;
        fn.code[6].op = (mask & 2) ? 0xe0 : convert;
        const auto map = typed::verify_frame(module, plan, fn);
        slot(point(*map, 4, 1), 1, storage, (mask & 1) ? StackKind::NativeInt : fixed, Root::None);
        slot(point(*map, 7, 1), 1, storage, mask == 3 ? StackKind::NativeInt : fixed, Root::None);
        slot(point(*map, 8, 1), 1, Kind::I32, StackKind::I32, Root::None);
    }
    fn.code[6].op = wide ? 0x69 : 0x6a;
    reject(module, plan, fn, 9);
}

void check_addresses(const Module& module, const Plan& plan) {
    Graph graph(plan);
    auto& fn = graph.function;
    fn.signature = {{Kind::I32}, {{Kind::ByRef}, {Kind::I32}}, false};
    fn.locals = {{Kind::I32}};
    graph.method.parameter_count = 2;
    graph.method.local_count = 1;
    graph.method.init_locals = true;
    // A read is valid on either path. An address that might be local must
    // retain the shorter lifetime at the join and cannot be returned.
    fn.code = {
        instruction(0, 0x03, 1), instruction(1, 0x2d, 0, 4),
        instruction(3, 0x02), instruction(4, 0x2b, 0, 5),
        instruction(6, 0x12), instruction(8, 0x4a), instruction(9, 0x2a)
    };
    const auto read = typed::verify_frame(module, plan, fn);
    address(point(*read, 0, 0), 0, Lifetime::External);
    address(point(*read, 5, 1), 3, Lifetime::Frame);
    fn.code.pop_back();
    fn.code[5] = instruction(8, 0x2a);
    fn.signature.result = {Kind::ByRef};
    reject(module, plan, fn, 8);
    fn.code[4] = instruction(6, 0x0e);
    const auto borrowed = typed::verify_frame(module, plan, fn);
    address(point(*borrowed, 5, 1), 3, Lifetime::External);
    check(borrowed->layout.result.root == Root::Interior &&
          borrowed->layout.result.lifetime == Lifetime::External, "wrong byref return kind");

    // The first pass reaches ret with the borrowed address. The backedge
    // aliases the parameter to a local and forces rechecking the return.
    fn.code = {
        instruction(0, 0x03, 1), instruction(1, 0x2c, 0, 5),
        instruction(3, 0x12), instruction(5, 0x10), instruction(7, 0x2b, 0, 0),
        instruction(9, 0x02), instruction(10, 0x2a)
    };
    reject(module, plan, fn, 10);
    fn.code.back() = instruction(10, 0x4a);
    fn.code.push_back(instruction(11, 0x2a));
    fn.signature.result = {Kind::I32};
    const auto loop = typed::verify_frame(module, plan, fn);
    address(point(*loop, 6, 1), 3, Lifetime::Frame);
}

void check_readonly_join(const Module& module, const Plan& plan) {
    Graph graph(plan);
    auto& fn = graph.function;
    uint32_t element = 0;
    for (const auto& ins : plan.methods.at(plan.entry).code) {
        if (ins.op == 0x8d) {
            element = ins.operand;
            break;
        }
    }
    check(element && plan.types.at(element) == typed::Type{Kind::I32}, "missing int array element");
    fn.signature = {{Kind::I32}, {{Kind::Array}, {Kind::I32}}, false};
    graph.method.parameter_count = 2;
    graph.method.local_count = 0;
    // Ldelema on either branch produces the same interior root. The join
    // must keep the stricter access mode even if the writable path arrived first.
    fn.code = {
        instruction(0, 0x03, 1), instruction(1, 0x2d, 0, 6),
        instruction(3, 0x02), instruction(4, 0x16), instruction(5, 0x8f, element),
        instruction(12, 0x2b, 0, 9),
        instruction(14, 0x02), instruction(15, 0x16), instruction(16, 0x8f, element),
        instruction(23, 0x4a), instruction(24, 0x2a)
    };
    for (uint32_t pc : {4u, 8u}) {
        fn.code[pc].read_only = true;
        const auto read = typed::verify_frame(module, plan, fn);
        const auto& ref = slot(point(*read, 9, 1), 2, Kind::ByRef, StackKind::ByRef, Root::Interior);
        check(ref.slot.access == Access::ReadOnly && ref.slot.lifetime == Lifetime::External,
              "readonly array address weakened at join");
        auto write = fn;
        write.code[9] = instruction(23, 0x16);
        write.code[10] = instruction(24, 0x54);
        write.code.push_back(instruction(25, 0x17));
        write.code.push_back(instruction(26, 0x2a));
        reject(module, plan, write, 24);
        write.code[pc].read_only = false;
        const auto writable = typed::verify_frame(module, plan, write);
        address(point(*writable, 10, 2), 2, Lifetime::External);
        fn.code[pc].read_only = false;
    }
}

void check_closed_scope(const Plan& plan) {
    Plan copy = plan;
    for (auto& pair : copy.methods) {
        auto& fn = pair.second;
        const auto& map = *fn.frame_map;
        check(map.belongs_to(*copy.image, fn), "copied plan lost its verified map");
        if (fn.method->name != "Select") continue;

        const auto& original = plan.methods.at(pair.first);
        const typed::Type integer{Kind::I32};
        check(fn.declaring_arguments.size() == 1 && fn.declaring_arguments.front() == integer &&
              fn.method_arguments.size() == 1 && fn.method_arguments.front() == integer,
              "expected FrameScope<int>.Select<int>");
        const auto& entry = point(map, 0, 0);
        slot(entry, 0, Kind::I32, StackKind::I32, Root::None);
        slot(entry, 1, Kind::I32, StackKind::I32, Root::None);
        // Even with the same machine width, !0 and !!0 independently own
        // the map. Moving the split keeps the flat sequence [I4, I4].
        fn.declaring_arguments.front() = {Kind::F32};
        check(!map.belongs_to(*copy.image, fn), "wrong declaring argument admitted");
        fn.declaring_arguments.front() = integer;
        fn.method_arguments.front() = {Kind::F32};
        check(!map.belongs_to(*copy.image, fn), "wrong method argument admitted");
        fn.method_arguments.clear();
        fn.declaring_arguments.push_back(integer);
        check(!map.belongs_to(*copy.image, fn), "lost separation of !n and !!n");
        check(map.belongs_to(*plan.image, original), "scope mismatch spoiled original plan");
        return;
    }
    throw std::runtime_error("closed Select call was not verified");
}

}  // namespace

void check_flow(const Module& module, const Plan& plan) {
    check(!plan.literals.empty(), "missing string literal");
    check_joins(module, plan);
    check_assignment(module, plan);
    check_cleanup_paths(module, plan);
    check_native_merge(module, plan);
    check_addresses(module, plan);
    check_readonly_join(module, plan);
    check_closed_scope(plan);
    std::cerr << "Typed dataflow verified including twelve repeated graph rejections\n";
}

}  // namespace typed_frames
