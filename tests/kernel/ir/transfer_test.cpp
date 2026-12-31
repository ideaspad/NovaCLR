#include "il/transfer.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"

#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

namespace {

using novaclr::Error;
using novaclr::Failure;
using novaclr::il::Code;
using novaclr::il::Decoded;
using novaclr::il::ManagedInput;
using novaclr::il::Transition;
using novaclr::ir::Kind;
using novaclr::ir::ManagedBinding;
using novaclr::ir::ManagedOp;
using novaclr::ir::Op;
using V = novaclr::ir::ValueType;

constexpr V integer{Kind::I32, 1};
constexpr V other_integer{Kind::I32, 2};
constexpr V object{Kind::Ref, 3};
constexpr V node{Kind::Ref, 4};
constexpr V cell{Kind::Value, 5};
constexpr V cells{Kind::Ref, 6};
constexpr V nodes{Kind::Ref, 7};
constexpr V null_object{Kind::Ref, 0};
constexpr V cell_address{Kind::ByRef, 5};
constexpr V node_address{Kind::ByRef, 4};

void check(bool ok, const char* why) {
    if (!ok) {
        std::fprintf(stderr, "transfer: %s\n", why);
        std::exit(1);
    }
}

ManagedInput input() {
    ManagedInput method;
    method.arguments = {integer, node_address};
    method.locals = {cell, node, other_integer};
    method.result = integer;
    method.describe = [](void*, std::uint32_t type) -> V {
        if (type == node.type) {
            return node;
        }
        if (type == cell.type) {
            return cell;
        }
        throw Failure{Error::ResolutionFailed, "Unknown closed type"};
    };
    method.compatible = [](void*, V actual, V expected) {
        return actual.kind == Kind::Ref && actual.type == node.type && expected.type == object.type;
    };
    method.element = [](void*, std::uint32_t type) -> V {
        if (type == nodes.type) {
            return node;
        }
        if (type == cells.type) {
            return cell;
        }
        return {};
    };
    return method;
}

struct Case {
    ManagedInput method = input();

    Transition run(Code code, const std::vector<V>& stack,
                   const ManagedBinding* binding = nullptr, std::uint32_t index = 0) const {
        Decoded ins{};
        ins.il_offset = 19;
        ins.operand = index;
        ins.code = code;
        return novaclr::il::transfer(method, ins, stack, binding, nullptr);
    }

    void reject(Code code, const std::vector<V>& stack, const ManagedBinding* binding = nullptr,
                Error expected = Error::BadImage, std::uint32_t index = 0) const {
        try {
            run(code, stack, binding, index);
        } catch (const Failure& failure) {
            check(failure.code == expected && failure.il_offset == 19, failure.reason);
            return;
        }
        check(false, "invalid transfer accepted");
    }
};

void test_storage_identity() {
    Case test;
    const ManagedBinding array{cell.type, cells, cell, {}};
    const ManagedBinding field{1, cell, node, {}};
    const ManagedBinding value{cell.type, {}, cell, {}};
    const auto create = test.run(Code::Newarr, {integer}, &array);
    const auto slot = test.run(Code::Ldelema, {create.output, integer}, &array);
    const auto field_slot = test.run(Code::Ldflda, {slot.output}, &field);
    const auto read = test.run(Code::LdindRef, {field_slot.output});
    check(create.output.type == cells.type && slot.pop == 2 &&
          slot.output.kind == Kind::ByRef && slot.output.type == cell.type &&
          field_slot.output.kind == Kind::ByRef && field_slot.output.type == node.type &&
          read.output.kind == Kind::Ref && read.output.type == node.type,
          "interior alias changed closed identity");
    check(test.run(Code::Stfld, {cell_address, node}, &field).pop == 2, "typed field store");
    check(test.run(Code::Ldfld, {cell}, &field).output.type == node.type, "read value copy");
    check(test.run(Code::Initobj, {cell_address}, &value).pop == 1, "initobj referent");
    check(test.run(Code::Ldloca, {}).output.type == cell.type, "local address");
    check(test.run(Code::LdelemRef, {nodes, integer}).output.type == node.type, "element type");
    check(test.run(Code::StelemRef, {nodes, integer, null_object}).pop == 3, "null store");
    test.reject(Code::Stfld, {cell, node}, &field);
    test.reject(Code::Stfld, {node_address, node}, &field);
    test.reject(Code::Ldflda, {cell}, &field);
    test.reject(Code::Initobj, {node_address}, &value);
    test.reject(Code::LdindRef, {integer});
    test.reject(Code::LdindRef, {cell_address});
    test.reject(Code::LdindRef, {{Kind::ByRef, 42}}, nullptr, Error::ResolutionFailed);
    test.reject(Code::StindRef, {node_address, object});
    test.reject(Code::LdelemRef, {cells, integer});
    test.reject(Code::Stelem, {cells, integer, {Kind::Value, 12}}, &array);
    test.reject(Code::Ldelema, {nodes, integer}, &array);
    test.reject(Code::Ldlen, {object});
    test.reject(Code::Ldarga, {}, nullptr, Error::Unsupported, 1);
    test.reject(Code::Ldloc, {}, nullptr, Error::BadImage, 3);
    const ManagedBinding borrowed{2, cell, node_address, {}};
    check(test.run(Code::Ldfld, {cell_address}, &borrowed).output.kind == Kind::ByRef,
          "load borrowed field");
    check(test.run(Code::Stfld, {cell_address, node_address}, &borrowed).pop == 2,
          "store borrowed field");
    test.reject(Code::Ldflda, {cell_address}, &borrowed, Error::Unsupported);
    test.reject(Code::Stsfld, {node_address}, &borrowed, Error::Unsupported);
    test.reject(Code::Box, {node_address}, &borrowed);
}

void test_null_arrays() {
    Case test;
    check(test.run(Code::Ldlen, {null_object}).output.kind == Kind::NativeInt, "null length");
    test.reject(Code::LdelemI4, {null_object, integer}, nullptr, Error::Unsupported);
    test.method.primitive = [](void*, std::uint8_t code) -> std::uint32_t {
        if (code == 8) return integer.type;
        if (code == 0x1c) return object.type;
        return 0;
    };
    test.method.describe = [](void*, std::uint32_t id) -> V {
        return id == integer.type ? integer : object;
    };
    const auto load = test.run(Code::LdelemI4, {null_object, integer});
    check(load.output == integer && load.storage == integer && load.pop == 2, "null load suffix");
    const auto store = test.run(Code::StelemI4, {null_object, integer, integer});
    check(store.output.kind == Kind::Void && store.storage == integer && store.pop == 3, "null store suffix");
    const auto ref = test.run(Code::LdelemRef, {null_object, integer});
    check(ref.output == null_object && ref.storage == object, "null reference load");
    check(test.run(Code::StelemRef, {null_object, integer, node}).storage == object, "null reference store");
    test.reject(Code::StelemRef, {null_object, integer, integer});
    test.reject(Code::StelemI4, {null_object, integer, node});
    test.reject(Code::LdelemI4, {null_object, node});
    test.reject(Code::LdelemI8, {null_object, integer}, nullptr, Error::Unsupported);
    test.reject(Code::Ldlen, {node});
    test.reject(Code::StelemI4, {object, integer, integer});
    test.reject(Code::StelemI4, {nodes, integer, integer}, nullptr, Error::Unsupported);
    test.reject(Code::StelemI4, {cell_address, integer, integer});
    test.method.describe = [](void*, std::uint32_t) -> V { return other_integer; };
    test.reject(Code::StelemI4, {null_object, integer, integer});
}

void test_calls_and_returns() {
    Case test;
    const ManagedBinding instance{1, object, integer, {node_address, integer}};
    const ManagedBinding constructor{2, node, node, {integer}};
    const ManagedBinding stat{3, {}, {}, {integer}};
    const ManagedBinding value_instance{4, cell, integer, {}};
    const auto call = test.run(Code::Callvirt, {node, node_address, other_integer}, &instance);
    check(call.op == Op::Managed && call.managed == ManagedOp::CallVirt &&
          call.pop == 3 && call.output.type == integer.type, "instance call with closed byref");
    check(test.run(Code::Newobj, {integer}, &constructor).pop == 1, "implicit constructor receiver");
    check(test.run(Code::Call, {integer}, &stat).output.kind == Kind::Void, "void call");
    test.reject(Code::Callvirt, {integer}, &stat);
    test.reject(Code::Callvirt, {cell_address}, &value_instance, Error::Unsupported);
    check(test.run(Code::Call, {cell_address}, &value_instance).pop == 1, "value receiver");
    test.reject(Code::Callvirt, {node, cell_address, integer}, &instance);
    test.reject(Code::Call, {node_address, integer}, &instance);
    test.reject(Code::Call, {node, integer, node_address}, &instance);
    test.reject(Code::Ret, {integer, integer});
    test.reject(Code::Ret, {});
    test.method.result = object;
    check(test.run(Code::Ret, {node}).managed == ManagedOp::Return, "reference return");
    test.method.result = cell_address;
    test.reject(Code::Ret, {cell_address}, nullptr, Error::Unsupported);
    test.method.result = {};
    test.reject(Code::Ret, {integer});
}

void test_bound_operands() {
    Case test;
    const ManagedBinding string{0x70000001, {}, object, {}};
    const auto load = test.run(Code::Ldstr, {}, &string, string.symbol);
    check(load.managed == ManagedOp::LoadString && load.pop == 0 &&
          load.output.type == object.type, "string binding");
    test.reject(Code::Ldstr, {}, &string, Error::BadImage, 0x70000002);
    Decoded call{};
    call.code = Code::Callvirt;
    call.il_offset = 19;
    call.prefixes.push_back({Code::Constrained, 19, 0x02000001});
    ManagedBinding target{2, object, integer, {}};
    target.constrained_type = cell.type;
    const auto result = novaclr::il::transfer(test.method, call, {cell_address}, &target, nullptr);
    check(result.managed == ManagedOp::CallVirt && result.pop == 1, "constrained call");
    test.reject(Code::Callvirt, {cell_address}, &target);
    try {
        novaclr::il::transfer(test.method, call, {node_address}, &target, nullptr);
    } catch (const Failure& failure) {
        check(failure.code == Error::BadImage && failure.il_offset == 19, failure.reason);
        return;
    }
    check(false, "wrong constrained receiver accepted");
}

void test_numeric_and_control() {
    Case test;
    const V native{Kind::NativeInt, 8};
    check(test.run(Code::ConvU1, {integer}).op == Op::ConvU1, "narrow conversion");
    check(test.run(Code::ConvI4, {native}).op == Op::ConvI4, "truncate native");
    check(test.run(Code::ConvI, {native}).op == Op::Nop, "preserve upper bits");
    const auto sign = test.run(Code::ConvI8, {integer});
    const auto zero = test.run(Code::ConvU8, {integer});
    check(sign.output.kind == Kind::I64 && zero.output.kind == Kind::I64 &&
          sign.op == Op::ConvI && zero.op == Op::ConvU, "i64 signed/unsigned widening");
    const V wide = zero.output;
    check(test.run(Code::ConvI8, {native}).op == Op::Nop &&
          test.run(Code::ConvU8, {wide}).op == Op::Nop &&
          test.run(Code::ConvU, {wide}).op == Op::Nop, "full-width bit preservation");
    check(test.run(Code::Ble, {wide, wide}).op == Op::Ble64 &&
          test.run(Code::Bge, {wide, wide}).op == Op::Bge64 &&
          test.run(Code::Blt, {wide, wide}).op == Op::Blt64 &&
          test.run(Code::Bgt, {wide, wide}).op == Op::Bgt64 &&
          test.run(Code::Cgt, {wide, wide}).op == Op::Cgt64 &&
          test.run(Code::Clt, {wide, wide}).op == Op::Clt64, "signed full-width compare");
    check(test.run(Code::BleUn, {wide, wide}).op == Op::Nop &&
          test.run(Code::Ble, {integer, integer}).op == Op::Nop, "preserve ordinary comparisons");
    test.reject(Code::ConvU8, {node});
    test.reject(Code::ConvI8, {node_address}, nullptr, Error::Unsupported);
    test.reject(Code::Ble, {integer, wide}, nullptr, Error::Unsupported);
    check(test.run(Code::Add, {native, native}).op == Op::Add64, "wide arithmetic");
    const auto complement = test.run(Code::Not, {native});
    check(complement.op == Op::Not64 && complement.output.kind == Kind::NativeInt &&
          test.run(Code::And, {native, complement.output}).op == Op::And64, "native mask");
    check(test.run(Code::Neg, {{Kind::I64, 9}}).op == Op::Neg64, "wide negation");
    test.reject(Code::Not, {node});
    check(test.run(Code::AddOvf, {integer, integer}).managed == ManagedOp::AddOvf,
          "checked addition");
    check(test.run(Code::Beq, {object, null_object}).pop == 2, "object identity");
    test.reject(Code::Cgt, {node, object});
    test.reject(Code::Add, {node, integer});
    test.reject(Code::ConvI, {node_address}, nullptr, Error::Unsupported);
    test.reject(Code::Dup, {});
    test.reject(Code::Pop, {});
    check(test.run(Code::Leave, {node, integer}).clear_stack, "leave discards the stack");
    check(test.run(Code::Throw, {integer, node}).clear_stack, "throw discards older values");
    check(test.run(Code::Endfilter, {integer}).pop == 1, "filter result");
    test.reject(Code::Throw, {integer});
    test.method.exception_type = node.type;
    test.reject(Code::Throw, {object}, nullptr, Error::Unsupported);
    check(test.run(Code::Throw, {null_object}).clear_stack, "throw null preserves throw site");
    test.reject(Code::Rethrow, {integer});
    test.reject(Code::Endfilter, {node});
    test.reject(Code::Endfilter, {integer, integer});
    test.reject(Code::Endfinally, {node});
}

void test_numeric_operations() {
    Case test;
    for (auto code : {Code::Div, Code::DivUn, Code::Rem, Code::RemUn}) {
        test.method.checking_signatures = true;
        const auto shape = test.run(code, {integer, integer});
        check(shape.pop == 2 && shape.output.kind == Kind::I32, "cold arithmetic shape");
        test.reject(code, {integer});
        test.reject(code, {integer, object});
        test.method.checking_signatures = false;
        const auto live = test.run(code, {integer, integer});
        check(live.op == Op::Managed && live.managed == ManagedOp::Numeric &&
              live.numeric != novaclr::ir::Numeric::None && live.numeric == shape.numeric,
              "integer division must have a checked runtime site");
        test.reject(code, {integer});
        test.reject(code, {integer, object});
    }
}

// Hand-assembled methods exercise the complete CIL -> typed IR -> slot
// pipeline. Their argument is unknown to the verifier on purpose.
using Bytes = std::vector<std::uint8_t>;

novaclr::ir::CheckedMethod verify(const Bytes& body) {
    ManagedInput method;
    method.arguments = {integer};
    method.result = integer;
    return novaclr::il::verify({{body.data(), static_cast<std::uint32_t>(body.size())},
                                1, 0, 2, true, true, nullptr, nullptr, &method});
}

void run_scalar(const Bytes& body, std::uint32_t argument, std::uint32_t expected) {
    const auto code = novaclr::interp::encode(verify(body));
    std::vector<std::uint64_t> slots(code.slot_count);
    slots[0] = argument;
    std::uint32_t pc = 0;
    novaclr::interp::Execution state{32};
    const auto ret = novaclr::interp::resume(code, slots.data(), pc, state);
    check(ret.op == Op::Ret && slots.at(ret.x) == expected, "incorrect wide comparison result");
}

void test_wide_execution() {
    // x = -1. Zero extending it produces 4294967295, sign extending it
    // produces -1. A low-32 comparison would see both operands as -1.
    run_scalar({2, 0x6e, 2, 0x6a, 0xfe, 2, 0x2a}, UINT32_MAX, 1); // cgt
    run_scalar({2, 0x6a, 2, 0x6e, 0xfe, 4, 0x2a}, UINT32_MAX, 1); // clt
    run_scalar({2, 0x6e, 2, 0x6a, 0xfe, 3, 0x2a}, UINT32_MAX, 0); // cgt.un
    // Conversion through native unsigned keeps all 64 bits on x64.
    run_scalar({2, 0x6a, 0xe0, 0x6e, 2, 0x6e, 0xfe, 3, 0x2a}, UINT32_MAX, 1);
    // Compare zero-extended x to a positive sign-extended limit.
    const Bytes capacity{2, 0x6e, 0x20, 0xc7, 0xff, 0xff, 0x7f, 0x6a,
                         0x31, 2, 0x16, 0x2a, 0x17, 0x2a};
    run_scalar(capacity, 0x7fffffc7, 1);
    run_scalar(capacity, 0x7fffffc8, 0);
    run_scalar(capacity, 0x80000000, 0);
    run_scalar(capacity, UINT32_MAX, 0);
}

void test_null_array_arm() {
    // ldnull / dup / brtrue. The unused target arm must still check the
    // index and value. The skip arm pops the original null before returning.
    Bytes body{0x14, 0x25, 0x2d, 3, 0x26, 0x2b, 3, 0x16, 0x17, 0x9e, 0x18, 0x2a};
    ManagedInput method;
    method.arguments = {integer};
    method.result = integer;
    method.primitive = [](void*, std::uint8_t code) { return code == 8 ? integer.type : 0u; };
    method.describe = [](void*, std::uint32_t) { return integer; };
    const auto prepare = [&] {
        return novaclr::il::verify({{body.data(), static_cast<std::uint32_t>(body.size())},
                                    1, 0, 3, true, true, nullptr, nullptr, &method});
    };
    (void)prepare();
    for (const auto index : {7, 8}) {
        const auto saved = body[index];
        body[index] = 0x14;
        try {
            (void)prepare();
            check(false, "null test hid invalid array operand");
        } catch (const Failure& failure) {
            check(failure.code == Error::BadImage && failure.il_offset == 9, failure.reason);
        }
        body[index] = saved;
    }
}

void test_null_array_join() {
    // In either predecessor order a typed vector replaces the null type.
    // A plain object still cannot supply an element identity at the join.
    Bytes body{0x02, 0x2d, 3, 0x14, 0x2b, 1, 0x03, 0x16, 0x9a, 0x26, 0x17, 0x2a};
    auto method = input();
    method.arguments = {integer, nodes};
    method.locals.clear();
    method.primitive = [](void*, std::uint8_t code) { return code == 0x1c ? object.type : 0u; };
    method.describe = [](void*, std::uint32_t) { return object; };
    const auto prepare = [&] {
        return novaclr::il::verify({{body.data(), static_cast<std::uint32_t>(body.size())},
                                    2, 0, 2, true, true, nullptr, nullptr, &method});
    };
    for (const bool swap : {false, true}) {
        if (swap) std::swap(body[3], body[6]);
        method.arguments[1] = nodes;
        const auto checked = prepare();
        bool saw_load = false;
        for (const auto& site : checked.sites) {
            if (site.op != ManagedOp::LoadElement) continue;
            check(site.binding.owner == nodes && site.binding.value == node && site.result == node,
                  "typed predecessor lost its declared element");
            saw_load = true;
        }
        check(saw_load, "missing array read after join");
        method.arguments[1] = object;
        try {
            (void)prepare();
            check(false, "null predecessor hid a non-vector operand");
        } catch (const Failure& failure) {
            check(failure.code == Error::BadImage && failure.il_offset == 8, failure.reason);
        }
    }
}

void test_cold_arm_verification() {
    // The constant branch skips 1 / 0. Replacing the divisor with an object
    // must still fail before execution.
    Bytes code{0x17, 0x2d, 4, 0x17, 0x16, 0x5b, 0x2a, 0x18, 0x2a};
    run_scalar(code, 0, 2);
    code[4] = 0x14;
    try {
        verify(code);
    } catch (const Failure& failure) {
        check(failure.code == Error::BadImage && failure.il_offset == 5, failure.reason);
        return;
    }
    check(false, "constant branch hid invalid cold arm");
}

}  // namespace

int main() {
    try {
        test_storage_identity();
        test_null_arrays();
        test_null_array_arm();
        test_null_array_join();
        test_calls_and_returns();
        test_bound_operands();
        test_numeric_and_control();
        test_numeric_operations();
        test_wide_execution();
        test_cold_arm_verification();
        std::puts("Managed CIL transfer OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Unexpected IL %u: %s\n", failure.il_offset, failure.reason);
        return 1;
    }
}
