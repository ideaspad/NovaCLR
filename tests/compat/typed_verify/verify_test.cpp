#include "vm/typed/plan.h"
#include "vm/typed/frame_map.h"
#include "vm/typed/list_value.h"
#include "vm/typed/module_index.h"
#include "vm/typed/linked_scalar.h"
#include "vm/managed_calls.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/async_bind.h"
#include "vm/typed/async_machine.h"
#include "vm/typed/assembly_context.h"
#include "vm/typed/dispatch.h"
#include "vm/typed/dynamic_bind.h"
#include "vm/typed/exception_extra.h"
#include "vm/typed/reflection_property.h"
#include "vm/typed/task_span.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace novaclr::vm::typed;

void check(bool condition) {
    if (!condition) {
        throw std::runtime_error("typed verification assertion failed");
    }
}

Instruction instruction(uint32_t il, uint32_t op, uint32_t operand = 0, uint32_t target = 0) {
    return {il, op, operand, target, {}};
}

void negative(const Module& module, const Plan& plan, const Function& fn, uint32_t il, int32_t status = 3) {
    try {
        verify(module, plan, fn);
    } catch (const novaclr::ir::Error& error) {
        if (error.token == fn.method->token && error.il_offset == il && error.status == status) {
            return;
        }
        throw;
    }
    std::cerr << "accepted invalid IL in " << fn.method->name << " at " << il << '\n';
    check(false);
}

// The lifetime graphs inject a ref parameter into a parameterless MethodDef.
// Check that this mismatch is rejected before testing the synthetic graph
// independently of the original declaration's parameter directions.
void synthetic_byref(const Module& module, const Plan& plan, const Function& fn, Method& method) {
    check(fn.method == &method && method.signature_size && !method.parameter_count);
    try {
        verify(module, plan, fn);
    } catch (const novaclr::ir::Error& error) {
        if (error.token != method.token || error.il_offset || error.status != 3 ||
            std::string_view(error.reason) != "managed reference declaration mismatch") throw;
        method.signature_size = 0;
        return;
    }
    throw std::runtime_error("accepted synthetic byref on a parameterless MethodDef");
}

// Start with a verified method and its real catch type. Replace just the
// control-flow graph so these cases do not depend on compiler optimizations.
void cleanup_cases(const Module& module, const Plan& plan, Function fn) {
    auto method = *fn.method;
    method.init_locals = false;
    fn.method = &method;
    const auto exception = fn.handlers.at(0).catch_type;
    fn.locals = {{Kind::I32}};
    fn.code = {instruction(0, 0xde, 0, 4), instruction(2, 0x17), instruction(3, 0x0a),
               instruction(4, 0xdc), instruction(5, 0x06), instruction(6, 0x2a)};
    fn.handlers = {{0, 1, 1, 4, 0}};
    verify(module, plan, fn); // only the finally assigns local 0
    fn.code[1] = instruction(2, 0xde, 0, 4);
    negative(module, plan, fn, 2);
    fn.code[1] = instruction(2, 0x17);
    fn.code[2].op = 0x00;
    negative(module, plan, fn, 4);
    fn.code[2].op = 0x0a;
    fn.code[3].op = 0xfe1a;
    negative(module, plan, fn, 4);
    fn.code[3].op = 0x2a;
    negative(module, plan, fn, 4);

    // An inner catch resumes the enclosing finally after throwing null.
    fn.handlers = {{1, 3, 3, 5, exception}, {0, 1, 1, 6, 0}};
    fn.code = {instruction(0, 0xde, 0, 6), instruction(2, 0x14), instruction(3, 0x7a),
               instruction(4, 0x26), instruction(5, 0xde, 0, 5), instruction(7, 0xdc),
               instruction(8, 0x16), instruction(9, 0x2a)};
    verify(module, plan, fn);
    fn.code[4].op = 0xfe1a;
    verify(module, plan, fn);
    fn.code[3].op = 0x00;
    negative(module, plan, fn, 5);
    fn.code[3].op = 0x26;
    fn.code[1].op = 0x17;
    negative(module, plan, fn, 3);

    fn.handlers.clear();
    fn.code = {instruction(0, 0xdc)};
    negative(module, plan, fn, 0);
    fn.code[0].op = 0xfe1a;
    negative(module, plan, fn, 0);

    // Leave crosses two cleanups. The inner cleanup changes the byref
    // parameter from caller storage to a frame slot. Its mutation survives
    // both endfinally instructions and must prevent a dangling return.
    method.init_locals = true;
    fn.signature = {{Kind::ByRef}, {{Kind::ByRef}}, false};
    fn.handlers = {{0, 1, 1, 4, 0}, {0, 4, 4, 5, 0}};
    fn.code = {instruction(0, 0xde, 0, 5), instruction(2, 0x12), instruction(4, 0x10),
               instruction(6, 0xdc), instruction(7, 0xdc), instruction(8, 0x02),
               instruction(9, 0x2a)};
    synthetic_byref(module, plan, fn, method);
    negative(module, plan, fn, 9);
    fn.code[1].op = 0x0e;
    verify(module, plan, fn);
}

void span_cases(const Module& module, Function fn) {
    auto method = *fn.method;
    method.init_locals = false;
    method.max_stack = 3;
    fn.method = &method;
    fn.handlers.clear();
    constexpr Type span{Kind::Span};
    constexpr Type i32{Kind::I32};
    constexpr Type array{Kind::Array};
    fn.locals = {span};
    Plan plan;
    plan.calls[1] = {{{}, {array}, true}, span, 1, Builtin::SpanArrayCtor};
    plan.calls[2] = {{span, {i32}, true}, span, 2, Builtin::SpanSlice};
    plan.calls[3] = {{i32, {}, true}, span, 3, Builtin::SpanIsEmpty};
    plan.calls[4] = {{{}, {array, i32, i32}, true}, span, 4, Builtin::SpanArrayCtor};
    fn.code = {instruction(0, 0x12), instruction(2, 0x14), instruction(3, 0x28, 1),
               instruction(8, 0x12), instruction(10, 0x16), instruction(11, 0x28, 2),
               instruction(16, 0x0a), instruction(17, 0x12), instruction(19, 0x28, 3),
               instruction(24, 0x2a)};
    verify(module, plan, fn);
    fn.code[1].op = 0x16;
    negative(module, plan, fn, 3);
    fn.code = {instruction(0, 0x12), instruction(2, 0x28, 3), instruction(7, 0x2a)};
    negative(module, plan, fn, 2);
    fn.code = {instruction(0, 0x14), instruction(1, 0x16), instruction(2, 0x16),
               instruction(3, 0x73, 4), instruction(8, 0x0a), instruction(9, 0x12),
               instruction(11, 0x28, 3), instruction(16, 0x2a)};
    verify(module, plan, fn);
    plan.calls[3].owner = {Kind::ReadOnlySpan};
    negative(module, plan, fn, 11);
}

void address_cases(const Module& module, Plan plan, Function fn) {
    const auto first = plan.fields.begin();
    check(first != plan.fields.end());
    const auto owner = first->second.owner;
    constexpr Type i32{Kind::I32};
    fn.signature.parameters = {{Kind::Object, owner}};
    plan.fields[1] = {i32, owner, false, false};
    plan.fields[2] = {i32, owner, true, false};
    fn.code = {instruction(0, 0x02), instruction(1, 0x7c, 1), instruction(6, 0x7f, 2),
               instruction(11, 0x4a), instruction(12, 0x54), instruction(13, 0x16),
               instruction(14, 0x2a)};
    verify(module, plan, fn);
    plan.fields[1].read_only = true;
    negative(module, plan, fn, 12);
    plan.fields[1].read_only = false;
    fn.code[2].op = 0x7c;
    negative(module, plan, fn, 6);
    fn.code[2].op = 0x7f;
    plan.fields[2].type = {Kind::String};
    negative(module, plan, fn, 6, 5);
}

void virtual_pointer_cases(const Module& module, Plan plan, Function fn) {
    for (size_t index = 0; index < fn.code.size(); ++index) {
        if (fn.code[index].op != 0xfe06) {
            continue;
        }
        const auto il = fn.code[index].il;
        const auto method = fn.code[index].operand;
        fn.code[index].op = 0xfe07;
        fn.code.insert(fn.code.begin() + static_cast<std::ptrdiff_t>(index), instruction(il - 1, 0x25));
        auto metadata = *fn.method;
        metadata.max_stack = 8;
        fn.method = &metadata;
        verify(module, plan, fn);
        plan.calls.at(method).signature.instance = false;
        negative(module, plan, fn, il);
        return;
    }
    throw std::runtime_error("expected function pointer");
}

void numeric_cases(const Module& module, const Plan& plan, Function fn) {
    auto method = *fn.method;
    fn.method = &method;
    method.max_stack = 2;
    fn.code = {instruction(0, 0x21), instruction(9, 0x17), instruction(10, 0x62),
               instruction(11, 0x21), instruction(20, 0xd8), instruction(21, 0x69), instruction(22, 0x2a)};
    verify(module, plan, fn);
    fn.code[1].op = 0x21;
    negative(module, plan, fn, 10);
    fn.code[1].op = 0x17;
    fn.code[3].op = 0x17;
    negative(module, plan, fn, 20);

    fn.code = {instruction(0, 0x22), instruction(5, 0x23), instruction(14, 0x5b),
               instruction(15, 0xc3), instruction(16, 0x23), instruction(25, 0xfe03),
               instruction(27, 0x2a)};
    verify(module, plan, fn);
    fn.code[2].op = 0x60;
    negative(module, plan, fn, 14);
    fn.code[2].op = 0x58;
    fn.code[3].op = 0x82;
    negative(module, plan, fn, 15);

    fn.locals = {{Kind::F64}};
    fn.code = {instruction(0, 0x21), instruction(9, 0x76), instruction(10, 0x0a),
               instruction(11, 0x06), instruction(12, 0x6b), instruction(13, 0xba),
               instruction(14, 0x84), instruction(15, 0x2a)};
    verify(module, plan, fn);
    fn.locals[0] = {Kind::I64};
    negative(module, plan, fn, 10);
    fn.code = {instruction(0, 0x17), instruction(1, 0xc3), instruction(2, 0x2a)};
    negative(module, plan, fn, 1);
    fn.signature.result = {sizeof(void*) == 4 ? Kind::I32 : Kind::I64};
    for (uint32_t op : {0x8au, 0x8bu, 0xd3u, 0xd4u, 0xd5u, 0xe0u}) {
        fn.code[1].op = op;
        verify(module, plan, fn);
    }
}

void wide_instance_cases(const Module& module, Function fn, uint32_t owner);

// These field probes supply their own argument and local projections. The
// borrowed MethodDef identifies the declaring class and diagnostics only.
Method field_probe_method(Method method, uint16_t parameters) {
    method.signature_offset = 0;
    method.signature_size = 0;
    method.parameter_count = parameters;
    method.local_signature = 0;
    method.local_count = 0;
    method.max_stack = 2;
    return method;
}

void wide_static_cases(const Module& module, Function fn) {
    Plan plan;
    fn.locals.clear();
    fn.handlers.clear();
    // Retaining the original zero-argument declaration with a new parameter
    // must still fail before this otherwise valid identity body executes.
    check(fn.method->signature_size && !fn.method->parameter_count);
    const Type width{sizeof(void*) == 4 ? Kind::I32 : Kind::I64};
    fn.signature = {width, {width}, false};
    fn.code = {instruction(0, 0x02), instruction(1, 0x2a)};
    negative(module, plan, fn, 0);

    const auto synthetic = field_probe_method(*fn.method, 1);
    fn.method = &synthetic;
    for (const auto kind : {Kind::I64, Kind::F32, Kind::F64}) {
        const Type type{kind};
        fn.signature = {type, {type}, false};
        auto& field = plan.fields[1];
        field = {type, fn.owner, true, false};
        fn.code = {instruction(0, 0x02), instruction(1, 0x80, 1), instruction(6, 0x7e, 1),
                   instruction(11, 0x2a)};
        verify(module, plan, fn);
        fn.code[1].is_volatile = true;
        fn.code[2].is_volatile = true;
        verify(module, plan, fn);
        fn.code[0].is_volatile = true;
        negative(module, plan, fn, 0);
        fn.code[0].is_volatile = false;
        fn.code[2].is_volatile = false;
        field.read_only = true;
        negative(module, plan, fn, 1);
        field.read_only = false;
        fn.signature.parameters[0] = {kind == Kind::F64 ? Kind::F32 : Kind::F64};
        negative(module, plan, fn, 1);
        fn.signature.parameters[0] = type;
        fn.code[2].op = 0x7f;
        negative(module, plan, fn, 11); // Returning the address itself is invalid.
        fn.code[3] = instruction(11, kind == Kind::I64 ? 0x4c : kind == Kind::F32 ? 0x4e : 0x4f);
        fn.code.push_back(instruction(12, 0x2a));
        verify(module, plan, fn);
        fn.code[3].op = kind == Kind::I64 ? 0x4f : 0x4c;
        negative(module, plan, fn, 11); // ldind must agree with the field type.
        // Language14 is abstract and sealed. It cannot own an instance.
        field.is_static = false;
        fn.code = {instruction(0, 0x14), instruction(1, 0x7b, 1), instruction(6, 0x2a)};
        negative(module, plan, fn, 1, 5);
    }
    for (const auto& method : module.image.methods) {
        if (method.type == "Counter" && method.name == "Next") {
            wide_instance_cases(module, fn, module.owners.at(method.token));
            return;
        }
    }
    check(false);
}

void stack_memory_cases(const Module& module, Function fn) {
    Plan plan;
    auto method = *fn.method;
    fn.method = &method;
    method.max_stack = 4;
    method.init_locals = true;
    fn.locals = {{Kind::I32}};
    fn.code = {instruction(0, 0x1a), instruction(1, 0xfe0f), instruction(3, 0x25),
               instruction(4, 0x17), instruction(5, 0x58), instruction(6, 0x17),
               instruction(7, 0x59), instruction(8, 0x17), instruction(9, 0x54),
               instruction(10, 0x4a), instruction(11, 0x2a)};
    verify(module, plan, fn);
    fn.code[9].op = 0x4b;
    verify(module, plan, fn);
    fn.code[8].op = 0x52;
    fn.code[9].op = 0x47;
    verify(module, plan, fn);
    fn.code[3].op = 0x21;
    negative(module, plan, fn, 5);
    fn.code[3].op = 0x17;
    fn.code[4].op = 0x5a;
    negative(module, plan, fn, 5);
    fn.code[0].op = 0x22;
    negative(module, plan, fn, 1);
    fn.code = {instruction(0, 0x16), instruction(1, 0x16), instruction(2, 0xfe0f)};
    negative(module, plan, fn, 2);
    fn.code = {instruction(0, 0x1a), instruction(1, 0xfe0f), instruction(3, 0x2d, 0, 4),
               instruction(5, 0x00), instruction(6, 0x16), instruction(7, 0x2a)};
    verify(module, plan, fn);
    fn.code[2].op = 0x2c;
    verify(module, plan, fn);
    fn.code[2].op = 0x2a;
    negative(module, plan, fn, 3);
    fn.code[2].op = 0x0a;
    negative(module, plan, fn, 3);
    fn.code[2] = instruction(3, 0x29, 0x11000001);
    negative(module, plan, fn, 3);

    // localloc is allowed in a protected try, never within a handler.
    fn.code = {instruction(0, 0x1a), instruction(1, 0xfe0f), instruction(3, 0x26),
               instruction(4, 0xde, 0, 8), instruction(6, 0x1a), instruction(7, 0x00),
               instruction(8, 0x26), instruction(9, 0xdc), instruction(10, 0x16), instruction(11, 0x2a)};
    fn.handlers = {{0, 4, 4, 8, 0}};
    verify(module, plan, fn);
    fn.code[5].op = 0xfe0f;
    negative(module, plan, fn, 7);
    fn.handlers.clear();

    fn.code = {instruction(0, 0x21), instruction(9, 0xfe0f), instruction(11, 0x25),
               instruction(12, 0x12), instruction(14, 0x21), instruction(23, 0xfe17),
               instruction(30, 0x4a), instruction(31, 0x2a)};
    fn.code[5].is_volatile = true;
    fn.code[5].alignment = 2;
    fn.code[6].alignment = 4;
    verify(module, plan, fn);
    fn.code[3].op = 0x16;
    negative(module, plan, fn, 23);
    fn.code[5].op = 0xfe18;
    fn.code[5].alignment = 1;
    verify(module, plan, fn);
    fn.code[4].op = 0x22;
    negative(module, plan, fn, 23);
    fn.code[4].op = 0x1a;
    fn.code[5].alignment = 3;
    negative(module, plan, fn, 23);
    fn.code[5].alignment = 1;
    fn.code[1].alignment = 1;
    negative(module, plan, fn, 9);

    plan.types[1] = {Kind::I32};
    fn.code = {instruction(0, 0x17), instruction(1, 0x8d, 1), instruction(6, 0x16),
               instruction(7, 0x8f, 1), instruction(12, 0x12), instruction(14, 0x1a),
               instruction(15, 0xfe17), instruction(17, 0x06), instruction(18, 0x2a)};
    verify(module, plan, fn);
    fn.code[3].read_only = true;
    negative(module, plan, fn, 15);
    fn.code[4].op = 0x16;
    fn.code[6].op = 0xfe18;
    negative(module, plan, fn, 15);
    fn.code = {instruction(0, 0x12), instruction(2, 0x17), instruction(3, 0x8d, 1),
               instruction(8, 0x16), instruction(9, 0x8f, 1), instruction(16, 0x1a),
               instruction(17, 0xfe17), instruction(19, 0x06), instruction(20, 0x2a)};
    fn.code[4].read_only = true;
    verify(module, plan, fn); // readonly source, writable destination
}

void typed_reference_cases(const Module& module, Function fn) {
    Plan plan;
    plan.types[1] = {Kind::I32};
    plan.types[2] = {Kind::I64};
    auto method = *fn.method;
    fn.method = &method;
    method.max_stack = 3;
    method.init_locals = true;
    fn.locals = {{Kind::I32}};
    fn.code = {instruction(0, 0x12), instruction(2, 0xc6, 1), instruction(7, 0xfe1d),
               instruction(9, 0x25), instruction(10, 0xfe01), instruction(12, 0x2a)};
    verify(module, plan, fn);
    fn.code[4].op = 0xfe02;
    negative(module, plan, fn, 10);
    fn.code[1].op = 0x00;
    negative(module, plan, fn, 7);
    fn.code[1] = instruction(2, 0xc6, 2);
    negative(module, plan, fn, 2, 5);
    fn.code[1].operand = 1;
    fn.code[0].op = 0x06;
    negative(module, plan, fn, 2);
    fn.code = {instruction(0, 0x12), instruction(2, 0xc6, 1), instruction(7, 0xc2, 1),
               instruction(12, 0x4a), instruction(13, 0x2a)};
    verify(module, plan, fn);
    fn.code[2].operand = 2;
    verify(module, plan, fn); // runtime cast failure
    fn.code[2].operand = 1;
    fn.code[3].op = 0x2a;
    fn.signature.result = {Kind::ByRef};
    negative(module, plan, fn, 12);
    fn.signature.result = {Kind::I32};
    fn.code = {instruction(0, 0x17), instruction(1, 0x8d, 1), instruction(6, 0x16),
               instruction(7, 0x8f, 1), instruction(12, 0xc6, 1), instruction(17, 0xc2, 1),
               instruction(22, 0x17), instruction(23, 0x54), instruction(24, 0x16), instruction(25, 0x2a)};
    verify(module, plan, fn);
    fn.code[3].read_only = true;
    negative(module, plan, fn, 23);
    fn.locals = {{Kind::TypedRef}};
    for (size_t i = 5; i < fn.code.size(); ++i) fn.code[i].il += 2;
    fn.code.insert(fn.code.begin() + 5, {instruction(17, 0x0a), instruction(18, 0x06)});
    negative(module, plan, fn, 25); // Store and reload cannot erase readonly.
    fn.code[3].read_only = false;
    verify(module, plan, fn);
    fn.code = {instruction(0, 0x06), instruction(1, 0x26), instruction(2, 0x16), instruction(3, 0x2a)};
    negative(module, plan, fn, 0); // initlocals is not a valid typed reference.
    fn.code[0].op = 0x12;
    negative(module, plan, fn, 0, 5);
    fn.locals = {{Kind::I32}, {Kind::TypedRef}};
    fn.code = {instruction(0, 0x12), instruction(2, 0xc6, 1), instruction(7, 0x0b, 1),
               instruction(8, 0x07, 1), instruction(9, 0xc2, 1), instruction(14, 0x4a),
               instruction(15, 0x2a)};
    verify(module, plan, fn);
    fn.code[5].op = 0x2a;
    fn.signature.result = {Kind::ByRef};
    negative(module, plan, fn, 14); // Lifetime survives storage too.
    fn.signature.result = {Kind::I32};
    // Addressing the typed-reference slot yields neither the contained
    // typed reference nor a pointer to the referenced Int32.
    fn.code[3] = instruction(8, 0x12, 1);
    fn.code[4] = instruction(10, 0xc2, 1);
    fn.code[5] = instruction(15, 0x4a);
    fn.code[6] = instruction(16, 0x2a);
    negative(module, plan, fn, 10);
    fn.code = {instruction(0, 0x12), instruction(2, 0xc6, 1), instruction(7, 0x0b, 1),
               instruction(8, 0x12, 1), instruction(10, 0x4a), instruction(11, 0x2a)};
    negative(module, plan, fn, 10);
    fn.locals = {{Kind::I32, 0x03}};
    fn.code = {instruction(0, 0x17), instruction(1, 0x0a), instruction(2, 0x06), instruction(3, 0x2a)};
    verify(module, plan, fn);
    fn.code = {instruction(0, 0x12), instruction(2, 0x49), instruction(3, 0x2a)};
    verify(module, plan, fn);
    fn.code[1].op = 0x4a;
    negative(module, plan, fn, 2); // A managed char& cannot read a full Int32.
    plan.types[3] = {Kind::Character};
    fn.code = {instruction(0, 0x17), instruction(1, 0x8d, 3), instruction(6, 0x16),
               instruction(7, 0x8f, 3), instruction(12, 0x17), instruction(13, 0x53),
               instruction(14, 0x16), instruction(15, 0x2a)};
    verify(module, plan, fn);
    fn.code[3].read_only = true;
    negative(module, plan, fn, 13);
    fn.locals = {{Kind::I32, 0x09}};
    fn.code = {instruction(0, 0x15), instruction(1, 0x0a), instruction(2, 0x06), instruction(3, 0x2a)};
    verify(module, plan, fn);
    fn.code = {instruction(0, 0x12), instruction(2, 0x4a), instruction(3, 0x2a)};
    negative(module, plan, fn, 2); // An out uint slot is not int&.
    for (const auto tag : {0x04u, 0x05u}) {
        fn.locals = {{Kind::I32, tag}};
        fn.code = {instruction(0, 0x15), instruction(1, 0x0a), instruction(2, 0x06), instruction(3, 0x2a)};
        verify(module, plan, fn);
        fn.code = {instruction(0, 0x12), instruction(2, 0x47), instruction(3, 0x2a)};
        negative(module, plan, fn, 0, 5); // ByteSpan addresses do not alias narrow locals.
    }
    for (Type type : {Type{Kind::Rune}, Type{Kind::Segment}, Type{Kind::ValueTuple, 8},
                      Type{Kind::RangeValue}, Type{Kind::IndexValue}, Type{Kind::ByteSpan},
                      Type{Kind::ReadOnlyByteSpan}, Type{Kind::Memory}, Type{Kind::ReadOnlyMemory},
                      Type{Kind::CharSpan}, Type{Kind::ReadOnlyCharSpan}, Type{Kind::NullableInt},
                      Type{Kind::CharMemory}, Type{Kind::ReadOnlyCharMemory}, Type{Kind::WriteHandler},
                      Type{Kind::CancelToken}, Type{Kind::StringRuneEnumerator}, Type{Kind::SpanRuneEnumerator},
                      Type{Kind::SpanLineEnumerator}, Type{Kind::SpanSplitEnumerator}, Type{Kind::RangeSpan},
                      Type{Kind::ReadOnlyObjectSpan}, Type{Kind::ReadOnlyStringSpan},
                      Type{Kind::ChunkEnumerator}, Type{Kind::SegmentEnumerator}, Type{Kind::StreamingContext},
                      Type{Kind::TimeSpan}, Type{Kind::NullableBool}, Type{Kind::Decimal},
                      Type{Kind::TaskAwaiter}, Type{Kind::TaskAwaiter, 1}, Type{Kind::TaskAwaiter, 2},
                      Type{Kind::DateTime}, Type{Kind::TaskSpan},
                      Type{Kind::DateOnly}, Type{Kind::TimeOnly}, Type{Kind::GuidValue},
                      Type{Kind::ByteSegment}, Type{Kind::ByteMemory}, Type{Kind::ReadOnlyByteMemory},
                      Type{Kind::TaskSpan, 1}, Type{Kind::TaskAwaiter, 5},
                      Type{Kind::ConfiguredTask}, Type{Kind::ConfiguredAwaiter}, Type{Kind::OSPlatform},
                      Type{Kind::TaskAwaiter, 3}, Type{Kind::TaskAwaiter, 4},
                      Type{Kind::ValueTaskInt}, Type{Kind::IntListEnumerator},
                      Type{Kind::ArgIterator}, Type{Kind::ArgumentHandle}, Type{Kind::SpanEnumerator},
                      Type{Kind::ReadOnlySpanEnumerator}, Type{Kind::MemoryHandle}, Type{Kind::GCHandle},
                      Type{Kind::DelegateEnumerator}, Type{Kind::ValueTuple, 21}}) {
        method.init_locals = false;
        plan.types[3] = type;
        fn.locals = {type};
        fn.code = {instruction(0, 0x12), instruction(2, 0xfe15, 3), instruction(8, 0x06),
                   instruction(9, 0x26), instruction(10, 0x16), instruction(11, 0x2a)};
        verify(module, plan, fn);
        fn.code[1].operand = 1;
        negative(module, plan, fn, 2); // Mismatching initialization type.
        fn.code[1] = instruction(2, 0x26);
        negative(module, plan, fn, 8); // Taking the address did not assign the slot.
    }
    method.init_locals = true;
    // A cursor can be the only owner across a collection. Only the integer
    // list cursor below lacks managed edges, despite sharing a carrier with HashSet<string>.
    for (Type type : {Type{Kind::DelegateEnumerator}, Type{Kind::Memory}, Type{Kind::Segment},
                      Type{Kind::Span}, Type{Kind::TaskAwaiter}, string_hash_iterator, Type{Kind::IntListEnumerator}}) {
        using novaclr::ir::stack::Root;
        fn.locals = {type};
        fn.code = {instruction(0, 0x06), instruction(1, 0x26), instruction(2, 0x16), instruction(3, 0x2a)};
        const auto map = verify_frame(module, plan, fn);
        const auto* live = map->point(1);
        check(live && live->slots.size() == map->layout.stack_begin() + 1);
        const bool owns = type != Type{Kind::IntListEnumerator};
        for (size_t i = map->layout.argument_count; i < live->slots.size(); ++i) {
            const auto& variable = live->slots.at(i);
            check(variable.type == type);
            check(variable.slot.root == (owns ? Root::Aggregate : Root::None));
            check(variable.slot.root_layout == (owns ? (0x80000000u | static_cast<uint32_t>(type.kind)) : 0u));
        }
    }
    // Task<T> can widen to Task, but never to another Task<U>.
    fn.locals = {{Kind::TaskValue, 1}, {Kind::TaskValue}};
    fn.code = {instruction(0, 0x06), instruction(1, 0x0b, 1), instruction(2, 0x16), instruction(3, 0x2a)};
    verify(module, plan, fn);
    fn.locals[1] = {Kind::TaskValue, 2};
    negative(module, plan, fn, 1);
    fn.locals[1] = {Kind::TaskValue, 4};
    negative(module, plan, fn, 1);
    for (const auto tag : {4u, 5u, 6u, 7u}) {
        fn.locals = {{Kind::TaskValue, tag}, {Kind::TaskValue}};
        verify(module, plan, fn);
        fn.locals[1] = {Kind::TaskValue, tag == 4u ? 5u : 4u};
        negative(module, plan, fn, 1);
    }
    fn.locals = {{Kind::TaskValue, 5}, {Kind::TaskValue, 8}};
    negative(module, plan, fn, 0);
    fn.locals = {{Kind::TaskAwaiter, 1}, {Kind::TaskAwaiter, 3}};
    negative(module, plan, fn, 1);
    fn.locals[0] = {Kind::TaskAwaiter, 5};
    negative(module, plan, fn, 1);
    // The non-generic ValueTaskAwaiter is valid, but is distinct from
    // ValueTaskAwaiter<int>. Reject the store at the mismatched destination.
    fn.locals[0] = {Kind::TaskAwaiter, 6};
    negative(module, plan, fn, 1);
    fn.locals[1] = {Kind::TaskAwaiter, 6};
    verify(module, plan, fn);
    for (const auto tag : {7u, 8u, 9u, 10u, 11u, 12u}) {
        fn.locals[0] = {Kind::TaskAwaiter, tag};
        negative(module, plan, fn, 1);
        fn.locals[1] = fn.locals[0];
        verify(module, plan, fn);
    }
    fn.locals[0] = {Kind::TaskAwaiter, 13};
    negative(module, plan, fn, 0);
    for (const auto tag : {1u, 2u, 3u, 4u}) {
        fn.locals = {{Kind::TaskSource, tag}, {Kind::TaskSource}};
        negative(module, plan, fn, 1);
    }
    fn.locals = {{Kind::TaskSource, 5}, {Kind::TaskSource}};
    negative(module, plan, fn, 0);
    fn.locals = {{Kind::AsyncBuilder, 1}, {Kind::AsyncBuilder}};
    negative(module, plan, fn, 1);
    fn.locals = {{Kind::TaskSpan, 1}, {Kind::TaskSpan}};
    negative(module, plan, fn, 1);
    fn.locals = {{Kind::ByteMemory}, {Kind::Memory}};
    negative(module, plan, fn, 1);
    fn.locals = {{Kind::ByteSegment}, {Kind::Segment}};
    negative(module, plan, fn, 1);
    fn.locals = {{Kind::DateOnly}, {Kind::TimeOnly}};
    negative(module, plan, fn, 1);
    fn.locals = {{Kind::NativePair, 12}, {Kind::NativePair, 13}};
    negative(module, plan, fn, 1);
    fn.locals[0] = {Kind::NativePair, 8};
    negative(module, plan, fn, 0, 5); // ValueTuple<int,int> has its own storage.
    {
        auto probe = fn;
        probe.signature = {{Kind::I32}, {{Kind::I32, 2}}, false};
        probe.locals.clear();
        probe.code = {instruction(0, 0x02), instruction(1, 0x2a)};
        verify(module, plan, probe);
        // The I4 stack projection of a Boolean is not an addressable Int32.
        probe.code = {instruction(0, 0x0f), instruction(2, 0x4a), instruction(3, 0x2a)};
        negative(module, plan, probe, 0, 5);
        // Task and Task<int> may cross an internal call, nested generic tasks stay local.
        probe.signature = {{Kind::I32}, {{Kind::TaskValue, 1}}, false};
        probe.code = {instruction(0, 0x02), instruction(1, 0x26), instruction(2, 0x16), instruction(3, 0x2a)};
        verify(module, plan, probe);
        probe.signature.parameters[0] = {Kind::TaskValue};
        verify(module, plan, probe);
        probe.signature.parameters[0] = {Kind::TaskValue, 2};
        negative(module, plan, probe, 0, 5);
        for (const auto type : {Type{Kind::TraceListeners}, Type{Kind::TaskValue, 1}, Type{Kind::TaskAwaiter, 3},
                                Type{Kind::ConfiguredTask}, Type{Kind::ConfiguredAwaiter}, Type{Kind::AsyncBuilder},
                                Type{Kind::TaskSource}, Type{Kind::TaskSource, 1}, Type{Kind::TaskValue},
                                Type{Kind::IntOrdered}, Type{Kind::TaskArray, 1}, Type{Kind::TaskSpan, 1},
                                Type{Kind::ValueTaskInt}, Type{Kind::IntListEnumerator}}) {
            probe.signature = {type, {type}, false};
            probe.code = {instruction(0, 0x02), instruction(1, 0x2a)};
            negative(module, plan, probe, 0, 5);
        }
    }
    fn.locals = {{Kind::TaskArray}, {Kind::TaskValue, 1}};
    plan.types[3] = {Kind::TaskValue, 1};
    fn.code = {instruction(0, 0x17), instruction(1, 0x8d, 3), instruction(6, 0x0a),
               instruction(7, 0x06), instruction(8, 0x16), instruction(9, 0x07, 1),
               instruction(10, 0xa2), instruction(11, 0x06), instruction(12, 0x16),
               instruction(13, 0x9a), instruction(14, 0x0b, 1), instruction(15, 0x16),
               instruction(16, 0x2a)};
    verify(module, plan, fn);
    fn.locals[1] = {Kind::TaskValue, 2};
    negative(module, plan, fn, 10);
    plan.types[3] = {Kind::TaskValue};
    fn.locals = {{Kind::TaskArray, 1}, {Kind::TaskValue}};
    verify(module, plan, fn);
    fn.locals[1] = {Kind::TaskValue, 1};
    negative(module, plan, fn, 14); // A Task[] can hold Task<int> but does not guarantee it on read.
    fn.locals[0] = {Kind::TaskArray};
    negative(module, plan, fn, 6);
    fn.locals[0] = {Kind::TaskArray, 2};
    negative(module, plan, fn, 0);
    fn.locals = {{Kind::IntList}, {Kind::IntEnumerable}};
    fn.code = {instruction(0, 0x06), instruction(1, 0x0b, 1), instruction(2, 0x16), instruction(3, 0x2a)};
    verify(module, plan, fn);
    fn.locals[0] = {Kind::Array};
    verify(module, plan, fn);
    fn.locals[0] = {Kind::StringArray};
    negative(module, plan, fn, 1);
    fn.locals[0] = {Kind::IntOrdered};
    verify(module, plan, fn);
    std::swap(fn.locals[0], fn.locals[1]);
    negative(module, plan, fn, 1);
    fn.locals[1] = {Kind::IntEnumerable};
    fn.locals[0] = {Kind::TaskInline, 1};
    negative(module, plan, fn, 0);
    fn.locals[0] = {Kind::AsyncMachine, 1};
    negative(module, plan, fn, 0);
    // Configured Task and ValueTask each have generic and non-generic forms.
    // A valid source can still fail at stloc when only its token differs.
    for (const auto kind : {Kind::ConfiguredTask, Kind::ConfiguredAwaiter}) {
        for (uint32_t source = 0; source < 5; ++source) {
            for (uint32_t target = 0; target < 5; ++target) {
                fn.locals = {{kind, source}, {kind, target}};
                if (source == target) {
                    verify(module, plan, fn);
                } else {
                    negative(module, plan, fn, 1);
                }
            }
        }
        fn.locals = {{kind, 5}, {kind, 0}};
        negative(module, plan, fn, 0);
    }
    for (const auto kind : {Kind::I64, Kind::U64, Kind::F32, Kind::F64}) {
        plan.types[3] = {kind};
        fn.locals.clear();
        fn.code = {instruction(0, 0x21), instruction(9, 0x8c, 3), instruction(14, 0xa5, 3),
                   instruction(19, 0x26), instruction(20, 0x16), instruction(21, 0x2a)};
        if (kind == Kind::F32) fn.code[0].op = 0x22;
        if (kind == Kind::F64) fn.code[0].op = 0x23;
        verify(module, plan, fn);
        fn.code[2].op = 0x79;
        verify(module, plan, fn);
        fn.code[3] = instruction(19, 0x4a);
        negative(module, plan, fn, 19); // Boxed wide addresses are not Int32 pointers.
        fn.code[3] = instruction(19, 0x26);
        fn.code[2].op = 0xa5;
        fn.code[0].op = 0x16;
        negative(module, plan, fn, 9); // I4 cannot be stored into a wide integer or floating box.
    }
    fn.locals = {{Kind::FieldInfoArray}};
    plan.types[3] = {Kind::FieldInfo};
    fn.code = {instruction(0, 0x17), instruction(1, 0x8d, 3), instruction(6, 0x0a),
               instruction(7, 0x06), instruction(8, 0x16), instruction(9, 0x14),
               instruction(10, 0xa2), instruction(11, 0x06), instruction(12, 0x16),
               instruction(13, 0x9a), instruction(14, 0x26), instruction(15, 0x16),
               instruction(16, 0x2a)};
    verify(module, plan, fn);
    plan.types[3] = {Kind::Delegate};
    negative(module, plan, fn, 6);
    plan.types[3] = {Kind::FieldInfo};
    fn.code[5] = instruction(9, 0x17);
    negative(module, plan, fn, 10);
    for (const auto element : {Kind::String, Kind::Object}) {
        plan.types[3] = {element};
        fn.code[5] = instruction(9, 0x14);
        fn.locals = {{element == Kind::String ? Kind::StringArray : Kind::ObjectArray}};
        verify(module, plan, fn);
        fn.locals[0] = {Kind::Object};
        negative(module, plan, fn, 6); // An invocation-owned array cannot enter an object slot.
    }
    fn.locals = {{Kind::NullableInt}};
    plan.types[3] = {Kind::NullableInt};
    fn.code = {instruction(0, 0x06), instruction(1, 0x8c, 3), instruction(6, 0xa5, 3),
               instruction(11, 0x0a), instruction(12, 0x16), instruction(13, 0x2a)};
    verify(module, plan, fn);
    fn.code[2].operand = 1;
    negative(module, plan, fn, 11);
    fn.locals = {{Kind::I32, 2}};
    fn.code = {instruction(0, 0x12), instruction(2, 0x4a), instruction(3, 0x2a)};
    negative(module, plan, fn, 2); // An out bool slot cannot be read as an int.
    fn.locals = {{Kind::StackPtr}};
    fn.code = {instruction(0, 0x06), instruction(1, 0x4a), instruction(2, 0x2a)};
    negative(module, plan, fn, 0); // Zero initialization never confers a stack allocation.
    fn.code = {instruction(0, 0x1a), instruction(1, 0xfe0f), instruction(3, 0x0a),
               instruction(4, 0x06), instruction(5, 0x4a), instruction(6, 0x2a)};
    verify(module, plan, fn);
    fn.code[1].op = 0x00;
    negative(module, plan, fn, 3);
    plan.types[3] = {Kind::I64};
    fn.locals = {{Kind::LongArray}};
    fn.code = {instruction(0, 0x17), instruction(1, 0x8d, 3), instruction(6, 0x0a),
               instruction(7, 0x06), instruction(8, 0x16), instruction(9, 0x21),
               instruction(18, 0x9f), instruction(19, 0x06), instruction(20, 0x16),
               instruction(21, 0x96), instruction(22, 0x26), instruction(23, 0x16),
               instruction(24, 0x2a)};
    verify(module, plan, fn);
    fn.code[5].op = 0x16;
    negative(module, plan, fn, 18); // stelem.i8 requires an I8 payload.
    fn.code[5].op = 0x21;
    fn.code[9].op = 0x94;
    negative(module, plan, fn, 21); // ldelem.i4 cannot alias an I8 array.
    fn.locals = {{Kind::ValueTuple, 8}};
    fn.signature.result = fn.locals.front();
    fn.code = {instruction(0, 0x06), instruction(1, 0x2a)};
    verify(module, plan, fn);
    fn.signature.result.token = 9;
    negative(module, plan, fn, 1);
    fn.signature.result.token = 22;
    negative(module, plan, fn, 0, 5);
    fn.signature.result = {Kind::I32};
    fn.signature.parameters = fn.locals;
    negative(module, plan, fn, 0, 5);
    fn.signature.parameters.clear();
    plan.types[3] = fn.locals.front();
    fn.locals.push_back({Kind::ITuple});
    fn.code = {instruction(0, 0x06), instruction(1, 0x8c, 3), instruction(6, 0x0b, 1),
               instruction(7, 0x16), instruction(8, 0x2a)};
    verify(module, plan, fn);
    fn.locals[1] = {Kind::Object};
    negative(module, plan, fn, 6); // A projected ITuple is not a general object.
    fn.locals = {{Kind::Rune}};
    plan.types[3] = {Kind::Rune};
    fn.code = {instruction(0, 0x06), instruction(1, 0x8c, 3), instruction(6, 0x75, 3),
               instruction(11, 0xa5, 3), instruction(16, 0x0a), instruction(17, 0x16), instruction(18, 0x2a)};
    verify(module, plan, fn);
    fn.code[3].op = 0x79;
    negative(module, plan, fn, 11, 5); // No writable address into a boxed Rune.
    fn.code[3].op = 0xa5;
    fn.code[3].operand = 1;
    negative(module, plan, fn, 16); // Projected Int32 is never a Rune.
    fn.locals = {{Kind::TimeSpan}};
    plan.types[3] = {Kind::TimeSpan};
    fn.code[3].operand = 3;
    verify(module, plan, fn);
    fn.code[3].op = 0x79;
    negative(module, plan, fn, 11, 5); // unbox.any does not confer write access to the box.
    fn.locals = {{Kind::Uri}};
    fn.code = {instruction(0, 0x12), instruction(2, 0x50), instruction(3, 0x26),
               instruction(4, 0x16), instruction(5, 0x2a)};
    negative(module, plan, fn, 2); // Only a typed URI output can consume this slot address.
    fn.locals = {{Kind::IPAddress}};
    negative(module, plan, fn, 2);
    for (const auto kind : {Kind::IndexValue, Kind::RangeValue, Kind::OSPlatform}) {
        plan.types[3] = {kind};
        fn.locals = {{kind}, {Kind::Object}};
        fn.code = {instruction(0, 0x06), instruction(1, 0x8c, 3), instruction(6, 0x26),
                   instruction(7, 0x16), instruction(8, 0x2a)};
        verify(module, plan, fn);
        fn.code[2] = instruction(6, 0x0b, 1);
        negative(module, plan, fn, 6); // The box can only be consumed by supported equality calls.
    }
    fn.locals.clear();
    fn.code = {instruction(0, 0xfe00), instruction(2, 0x26), instruction(3, 0x16), instruction(4, 0x2a)};
    negative(module, plan, fn, 0); // arglist cannot be used from an ordinary method.
    fn.locals = {{Kind::Decimal}};
    fn.code = {instruction(0, 0x12), instruction(2, 0x4a), instruction(3, 0x2a)};
    negative(module, plan, fn, 2); // A decimal slot cannot be read as an integer lane.
    fn.locals = {{Kind::PinPointer}};
    fn.code = {instruction(0, 0x06), instruction(1, 0x26), instruction(2, 0x16), instruction(3, 0x2a)};
    negative(module, plan, fn, 0); // Default initialization cannot manufacture a pointer.
    fn.locals = {{Kind::BooleanArray}};
    plan.types[3] = {Kind::Boolean};
    fn.code = {instruction(0, 0x17), instruction(1, 0x8d, 3), instruction(6, 0x0a),
               instruction(7, 0x06), instruction(8, 0x16), instruction(9, 0x17),
               instruction(10, 0x9c), instruction(11, 0x06), instruction(12, 0x16),
               instruction(13, 0x91), instruction(14, 0x2a)};
    verify(module, plan, fn);
    fn.locals.front() = {Kind::ByteArray};
    negative(module, plan, fn, 6); // Sharing element opcodes does not make bool[] a byte[].
    fn.locals = {{Kind::CompareInfo}};
    fn.code = {instruction(0, 0x12), instruction(2, 0x4a), instruction(3, 0x2a)};
    negative(module, plan, fn, 2);
    for (const auto kind : {Kind::ComponentEvent, Kind::AssemblyArray, Kind::AssemblyEnumerable}) {
        fn.locals = {{kind}};
        negative(module, plan, fn, 0); // Missing element or event identity.
    }
    fn.locals = {dynamic_detail::expression, dynamic_detail::constant_expression};
    fn.code = {instruction(0, 0x06), instruction(1, 0x07, 1), instruction(2, 0xfe01), instruction(4, 0x2a)};
    verify(module, plan, fn);
    std::swap(fn.locals[0], fn.locals[1]);
    verify(module, plan, fn);
    fn.locals[1] = dynamic_detail::restriction;
    negative(module, plan, fn, 2); // Sharing a handle pool does not make unrelated types comparable.
    fn.locals = {{Kind::RangeArray}};
    plan.types[3] = {Kind::RangeValue};
    fn.code = {instruction(0, 0x17), instruction(1, 0x8d, 3), instruction(6, 0x0a),
               instruction(7, 0x06), instruction(8, 0x16), instruction(9, 0xa3, 3),
               instruction(14, 0x26), instruction(15, 0x16), instruction(16, 0x2a)};
    verify(module, plan, fn);
    fn.code[5].operand = 1;
    negative(module, plan, fn, 9); // An int element load cannot read a Range.
    fn.locals = {{Kind::ReadOnlyStringSpan}};
    fn.code = {instruction(0, 0x12), instruction(2, 0x50), instruction(3, 0x26),
               instruction(4, 0x16), instruction(5, 0x2a)};
    negative(module, plan, fn, 2); // A span slot address is not an element address.
    for (const auto kind : {Kind::CompositeFormat, Kind::InvariantCulture, Kind::RuntimeType,
                            Kind::Formattable, Kind::CompareInfo, Kind::SerializationInfo, Kind::FormatterConverter,
                            Kind::SafeSerializationEvent, Kind::SearchChars, Kind::SearchStrings,
                            Kind::StrongBox, Kind::BooleanList}) {
        fn.locals = {{kind}, {kind}};
        fn.code = {instruction(0, 0x14), instruction(1, 0x0a), instruction(2, 0x06),
                   instruction(3, 0x0b, 1), instruction(4, 0x16), instruction(5, 0x2a)};
        verify(module, plan, fn);
        fn.locals[1] = {Kind::Object};
        negative(module, plan, fn, 3); // No widening to Object.
    }
    for (const auto kind : {Kind::TypedRef, Kind::TypedRefAddress, Kind::TypeHandle, Kind::StackPtr,
                            Kind::RuntimeType, Kind::SpanSplitAddress, Kind::RangeSpanAddress,
                            Kind::StreamingAddress, Kind::ChunkAddress, Kind::SegmentEnumeratorAddress,
                            Kind::CompareInfoAddress, Kind::ArgIteratorAddress, Kind::ArgumentHandleAddress,
                            Kind::LiteralOwner, Kind::DecimalAddress, Kind::TimeSpanAddress, Kind::NullableBoolAddress,
                            Kind::ValueTaskAddress, Kind::TaskAwaiterAddress, Kind::IntListEnumeratorAddress,
                            Kind::DateTimeAddress, Kind::TaskSpanAddress, Kind::TaskElementAddress,
                            Kind::TaskInlineAddress,
                            Kind::AsyncMachineAddress, Kind::AsyncBuilderAddress,
                            Kind::ConfiguredTaskAddress, Kind::ConfiguredAwaiterAddress,
                            Kind::OSPlatformAddress, Kind::BoxedDecimal, Kind::U64, Kind::ByteAddress,
                            Kind::BoxedOSPlatform, Kind::UriAddress,
                            Kind::IPAddressAddress, Kind::GuidAddress, Kind::DateOnlyAddress, Kind::TimeOnlyAddress,
                            Kind::ByteMemoryAddress, Kind::ReadOnlyByteMemoryAddress, Kind::ByteSegmentAddress,
                            Kind::BoxedInterval, Kind::VoidType, Kind::SpanEnumeratorAddress,
                            Kind::ReadOnlySpanEnumeratorAddress, Kind::MemoryHandleAddress, Kind::GCHandleAddress,
                            Kind::ObjectSpanAddress, Kind::StringSpanAddress,
                            Kind::ReadOnlyObjectAddress, Kind::ReadOnlyStringAddress,
                            Kind::NullableAddress, Kind::DelegateEnumeratorAddress, Kind::MemoryAddress,
                            Kind::ReadOnlyMemoryAddress, Kind::CharSpanAddress, Kind::BinarySpan,
                            Kind::BinaryReadOnlySpan, Kind::ReflectionScopeAddress, Kind::InterpolatedAddress,
                            Kind::AppendHandlerAddress, Kind::WriteHandlerAddress, Kind::PrimitiveArray,
                            Kind::CharMemoryAddress, Kind::ReadOnlyCharMemoryAddress,
                            Kind::TextEnumeratorAddress, Kind::CancelAddress}) {
        if (kind == Kind::NullableAddress || kind == Kind::NullableBoolAddress) {
            // An initialized inline nullable can supply a writable local alias.
            // The address itself still needs an assignment, even with initlocals.
            const bool boolean = kind == Kind::NullableBoolAddress;
            fn.locals = {{boolean ? Kind::NullableBool : Kind::NullableInt}, {kind}};
            fn.code = {instruction(0, 0x12), instruction(2, 0x0b, 1), instruction(3, 0x07, 1),
                       instruction(4, 0x26), instruction(5, 0x16), instruction(6, 0x2a)};
            verify(module, plan, fn);
            method.init_locals = false;
            negative(module, plan, fn, 2);
            method.init_locals = true;
            fn.locals[0] = {boolean ? Kind::NullableInt : Kind::NullableBool};
            negative(module, plan, fn, 2);
            fn.locals = {{kind}};
            fn.code = {instruction(0, 0x14), instruction(1, 0x0a), instruction(2, 0x16), instruction(3, 0x2a)};
            negative(module, plan, fn, 1); // Null is not a managed address.
            fn.code = {instruction(0, 0x06), instruction(1, 0x26), instruction(2, 0x16), instruction(3, 0x2a)};
            negative(module, plan, fn, 0);
        } else if (kind == Kind::ByteAddress) {
            fn.locals = {{kind}};
            fn.code = {instruction(0, 0x16), instruction(1, 0x2a)};
            verify(module, plan, fn);
            fn.code = {instruction(0, 0x06), instruction(1, 0x47), instruction(2, 0x2a)};
            negative(module, plan, fn, 0); // A zeroed slot is not a byte reference.
        } else if (kind != Kind::TypedRef && kind != Kind::StackPtr && kind != Kind::RuntimeType) {
            fn.locals = {{kind}};
            negative(module, plan, fn, 0, 5);
        }
        fn.signature.parameters = {{kind}};
        negative(module, plan, fn, 0,
                 (kind == Kind::InterpolatedAddress || kind == Kind::WriteHandlerAddress) ? 3 : 5);
        fn.signature.parameters.clear();
        fn.locals.clear();
        fn.signature.result = {kind};
        negative(module, plan, fn, 0, 5);
        fn.signature.result = {Kind::I32};
    }
}

void indirect_cases(const Module& source, Function fn) {
    // Repurpose one local signature in an isolated image. Only the
    // synthetic function below is verified. No mutated IL is executed.
    auto image = source.image;
    const auto blob = source.tables.blob(source.tables.get(17, 1, 0));
    check(blob.size >= 3 && blob.size < 128 && blob.offset);
    constexpr uint32_t site = 0x11000001;
    image.bytes.at(blob.offset - 1) = 3;
    image.bytes.at(blob.offset) = 0;
    image.bytes.at(blob.offset + 1) = 0;
    image.bytes.at(blob.offset + 2) = 8; // static int32 ()
    const auto token = fn.method->token;
    Plan plan;
    fn.code = {instruction(0, 0xfe06, token), instruction(6, 0x29, site), instruction(11, 0x2a)};
    {
        const Module module(image);
        plan.calls[site].signature = module.standalone(site);
        plan.calls[token].method = token;
        plan.calls[token].signature = module.signature(token);
        verify(module, plan, fn);
        fn.code[1].tail = true;
        verify(module, plan, fn);
        fn.code[1].tail = false;
        fn.code[0].op = 0x16;
        negative(module, plan, fn, 6);
        fn.code[0].op = 0xfe06;
        plan.calls[token].signature.instance = true;
        negative(module, plan, fn, 6, 5);
        plan.calls[token].signature.instance = false;
        plan.calls[token].signature.result = {};
        negative(module, plan, fn, 6);
    }
    // Simulate an overly permissive binder by retaining the I32 plan entry
    // when the target's raw return type changes to U4.
    check(fn.method->signature_size == 3);
    image.bytes.at(fn.method->signature_offset + 2) = 9;
    const Module changed(image);
    plan.calls[token].signature.result = {Kind::I32};
    check(plan.calls[token].signature.result == plan.calls[site].signature.result);
    negative(changed, plan, fn, 6);
}

void tail_cases(const Module& module, Function fn) {
    Plan plan;
    auto method = *fn.method;
    method.max_stack = 2;
    fn.method = &method;
    const auto token = method.token;
    plan.calls[token] = {fn.signature, module.type(fn.owner), token};
    fn.code = {instruction(0, 0x28, token), instruction(7, 0x2a)};
    fn.code[0].tail = true;
    verify(module, plan, fn);
    fn.code[1].op = 0x00;
    negative(module, plan, fn, 0);
    fn.code[1].op = 0x2a;
    fn.code.insert(fn.code.begin(), instruction(0, 0x16));
    fn.code[1].il = 1;
    fn.code[2].il = 8;
    negative(module, plan, fn, 1);
    fn.code[0].op = 0x00;
    plan.calls[token].signature.result = {};
    negative(module, plan, fn, 1);
    plan.calls[token].signature = fn.signature;
    fn.code.push_back(instruction(9, 0x2b, 0, 2));
    verify(module, plan, fn);
    fn.code.back().op = 0x45;
    fn.code.back().targets = {2};
    verify(module, plan, fn);
}

void delegate_array_cases(const Module& module, Function fn) {
    Plan plan;
    auto method = *fn.method;
    method.max_stack = 3;
    fn.method = &method;
    fn.locals = {{Kind::DelegateArray}};
    fn.signature.parameters = {{Kind::Delegate}};
    plan.types[1] = {Kind::Delegate};
    plan.types[2] = {Kind::I32};
    fn.code = {instruction(0, 0x17), instruction(1, 0x8d, 1), instruction(6, 0x0a),
               instruction(7, 0x06), instruction(8, 0x16), instruction(9, 0x02), instruction(10, 0xa2),
               instruction(11, 0x06), instruction(12, 0x16), instruction(13, 0x9a), instruction(14, 0x26),
               instruction(15, 0x06), instruction(16, 0x8e), instruction(17, 0x2a)};
    verify(module, plan, fn);
    fn.code[5].op = 0x14;
    verify(module, plan, fn);
    fn.code[5].op = 0x16;
    negative(module, plan, fn, 10);
    fn.code[5].op = 0x02;
    fn.code[9].op = 0x94;
    negative(module, plan, fn, 13);
    fn.code[9].op = 0x9a;
    fn.code[1].operand = 2;
    negative(module, plan, fn, 6);
    fn.code[1].operand = 1;
    fn.locals[0] = {Kind::Object};
    negative(module, plan, fn, 6);
    fn.locals[0] = {Kind::DelegateArray};
    plan.fields[1] = {{Kind::DelegateArray}, fn.owner, true, false};
    fn.code[2] = instruction(6, 0x80, 1);
    negative(module, plan, fn, 6, 5);
    fn.signature.result = {Kind::DelegateArray};
    negative(module, plan, fn, 0, 5);
}

void stack_span_cases(const Module& module, Function fn) {
    Plan plan;
    auto method = *fn.method;
    method.max_stack = 3;
    method.init_locals = false;
    fn.method = &method;
    const Type span{Kind::Span};
    const Type i32{Kind::I32};
    fn.locals = {span};
    fn.signature.parameters = {i32};
    plan.types[1] = span;
    plan.calls[1] = {{{}, {{Kind::StackPtr}, i32}, true}, span, 1, Builtin::SpanPointerCtor};
    plan.calls[2] = {{{Kind::ByRef}, {i32}, true}, span, 2, Builtin::SpanItem};
    plan.calls[3] = {{span, {i32}, true}, span, 3, Builtin::SpanSlice};
    plan.calls[4] = {{{Kind::ReadOnlySpan}, {span}, false}, span, 4, Builtin::SpanToReadOnlySpan};
    fn.code = {instruction(0, 0x02), instruction(1, 0xe0), instruction(2, 0x1a),
               instruction(3, 0xd9), instruction(4, 0xfe0f), instruction(6, 0x02),
               instruction(7, 0x73, 1), instruction(12, 0x0a), instruction(13, 0x12),
               instruction(15, 0x16), instruction(16, 0x28, 2), instruction(21, 0x4a),
               instruction(22, 0x2a)};
    verify(module, plan, fn);
    fn.code[1].op = 0x6a;
    negative(module, plan, fn, 3); // I8 is not native int.
    fn.code[1].op = 0xe0;
    fn.code[11].op = 0x2a;
    fn.signature.result = {Kind::ByRef};
    negative(module, plan, fn, 21);
    fn.code[10].operand = 3;
    fn.signature.result = span;
    negative(module, plan, fn, 21);
    fn.code[11] = instruction(21, 0x28, 4);
    fn.signature.result = {Kind::ReadOnlySpan};
    negative(module, plan, fn, 22);
    fn.signature.result = span;
    fn.code = {instruction(0, 0x12), instruction(2, 0xfe15, 1), instruction(8, 0x06), instruction(9, 0x2a)};
    verify(module, plan, fn);
    plan.types[1] = {Kind::ReadOnlySpan};
    negative(module, plan, fn, 2);
    fn.signature.result = i32;
    fn.code = {instruction(0, 0x1a), instruction(1, 0xfe0f), instruction(3, 0x02),
               instruction(4, 0xd3), instruction(5, 0x1a), instruction(6, 0x5a),
               instruction(7, 0x58), instruction(8, 0x4a), instruction(9, 0x2a)};
    verify(module, plan, fn);
}

void reference_address_cases(const Module& module, Function fn) {
    Plan plan;
    const Type text{Kind::String};
    plan.types[1] = text;
    plan.types[2] = {Kind::I32};
    auto method = *fn.method;
    method.init_locals = false;
    method.max_stack = 2;
    fn.method = &method;
    fn.signature = {text, {text}, false};
    fn.locals = {text, text};
    fn.code = {instruction(0, 0x12, 1), instruction(2, 0xfe15, 1), instruction(8, 0x07, 1),
               instruction(9, 0x2a)};
    verify(module, plan, fn);
    fn.code[0].operand = 0;
    negative(module, plan, fn, 8); // only the addressed local was assigned
    fn.code[0] = instruction(0, 0x0f);
    fn.code[2] = instruction(8, 0x02);
    verify(module, plan, fn);
    fn.code[1].operand = 2;
    negative(module, plan, fn, 2);
    fn.code[1] = instruction(2, 0x26);
    verify(module, plan, fn);
    for (const auto op : {0x25u, 0x0au, 0x2au}) {
        fn.code[1].op = op;
        negative(module, plan, fn, 2, 5);
    }
    fn.code[0].op = 0x02;
    fn.code[1] = instruction(2, 0xfe15, 1);
    negative(module, plan, fn, 2);
}

void value_cases(const Module& module, Function fn) {
    auto method = *fn.method;
    fn.method = &method;
    method.max_stack = 2;
    method.init_locals = false;
    // Even an unread value slot needs a real layout for its root map. Use
    // the fixture's local value type without assuming a particular row ID.
    const auto value = std::find_if(module.classes.begin(), module.classes.end(), [](const auto& entry) {
        return entry.second.value_type && !entry.second.generic;
    });
    check(value != module.classes.end());
    const Type first{Kind::Struct, value->first};
    const Type second{Kind::Struct, 0x02000000u | (module.tables.count(2) + 1)};
    Plan plan;
    plan.types[first.token] = first;
    plan.types[second.token] = second;
    fn.locals = {second};
    fn.code = {instruction(0, 0x16), instruction(1, 0x2a)};
    negative(module, plan, fn, 0);
    fn.locals.clear();
    fn.code = {instruction(0, 0xfe1c, first.token), instruction(6, 0x2a)};
    verify(module, plan, fn);
    fn.code[0].operand = 1;
    for (const auto kind : {Kind::Boolean, Kind::Character, Kind::I8, Kind::U8, Kind::I16,
                           Kind::U16, Kind::I32, Kind::U32, Kind::I64}) {
        plan.types[1] = {kind};
        verify(module, plan, fn);
    }
    plan.types[1] = {Kind::String};
    negative(module, plan, fn, 0, 5);
    fn.code[0].operand = 2;
    negative(module, plan, fn, 0);
    fn.locals = {first, first};
    fn.code = {instruction(0, 0x12), instruction(2, 0xfe15, first.token),
               instruction(8, 0x12, 1), instruction(10, 0x12), instruction(12, 0x70, first.token),
               instruction(17, 0x07, 1), instruction(18, 0x8c, first.token),
               instruction(23, 0x79, first.token), instruction(28, 0x71, first.token),
               instruction(33, 0x8c, first.token), instruction(38, 0xa5, first.token),
               instruction(43, 0x26), instruction(44, 0x17), instruction(45, 0x2a)};
    verify(module, plan, fn);
    fn.code[1].op = 0x26;
    negative(module, plan, fn, 12);
    fn.code[1].op = 0xfe15;
    fn.locals[1] = second;
    negative(module, plan, fn, 12);
    fn.locals[1] = first;
    fn.code[6].operand = second.token;
    negative(module, plan, fn, 18);
    fn.code[6].operand = first.token;
    fn.code[8].operand = second.token;
    negative(module, plan, fn, 28);
    fn.signature.parameters = {first};
    fn.signature.result = {Kind::StructAddress, first.token};
    fn.code = {instruction(0, 0x12), instruction(2, 0x02), instruction(3, 0x81, first.token),
               instruction(8, 0x12), instruction(10, 0x2a)};
    negative(module, plan, fn, 10);
    fn.code[3] = instruction(8, 0x0f);
    negative(module, plan, fn, 10);
    fn.signature.parameters.push_back(fn.signature.result);
    fn.code[3] = instruction(8, 0x03, 1);
    // A real parameterless declaration cannot supply the new ref argument.
    // Check the mismatch before isolating this two-parameter lifetime graph.
    synthetic_byref(module, plan, fn, method);
    verify(module, plan, fn); // ldarg.1 returns the caller's reference.
    fn.code[3] = instruction(8, 0x12);
    negative(module, plan, fn, 10); // ldloca.s still points into this frame.
    fn.code[3] = instruction(8, 0x0f);
    negative(module, plan, fn, 10); // ldarga.s addresses the by-value copy.
    fn.code[3] = instruction(8, 0x03, 1);
    verify(module, plan, fn);
}

void filter_cases(const Module& module, const Plan& plan, Function fn) {
    auto method = *fn.method;
    fn.method = &method;
    method.init_locals = false;
    method.max_stack = 2;
    fn.locals = {{Kind::I32}};
    fn.handlers = {{0, 2, 7, 9, 0, 2, false}};
    fn.code = {instruction(0, 0x14), instruction(1, 0x7a), instruction(2, 0x26),
               instruction(3, 0x17), instruction(4, 0x0a), instruction(5, 0x17),
               instruction(6, 0xfe11), instruction(8, 0x26), instruction(9, 0xde, 0, 9),
               instruction(11, 0x06), instruction(12, 0x2a)};
    verify(module, plan, fn);
    fn.code[8].op = 0xfe1a;
    verify(module, plan, fn);
    fn.code[8].op = 0xde;
    fn.code[2].op = 0x00;
    negative(module, plan, fn, 6);
    fn.code[2].op = 0x26;
    fn.code[5].op = 0x14;
    negative(module, plan, fn, 6);
    fn.code[5] = instruction(5, 0x2b, 0, 7);
    negative(module, plan, fn, 5);
    fn.code[5].op = 0xfe11;
    negative(module, plan, fn, 5);
    fn.handlers = {{0, 1, 1, 4, 0, UINT32_MAX, true}};
    fn.code = {instruction(0, 0xde, 0, 4), instruction(2, 0x17), instruction(3, 0x0a),
               instruction(4, 0xdc), instruction(5, 0x06), instruction(6, 0x2a)};
    // Only the fault initializes the local. Leave must skip it.
    negative(module, plan, fn, 5);
    method.init_locals = true;
    verify(module, plan, fn);
    fn.code[3] = instruction(4, 0xde, 0, 4);
    negative(module, plan, fn, 4);

    // First filter stores a frame address in a byref argument, then rejects
    // the exception. The next filter accepts it. A return through that path
    // must still see the shorter lifetime.
    fn.signature = {{Kind::ByRef}, {{Kind::ByRef}}, false};
    fn.handlers = {{0, 2, 7, 9, 0, 2, false}, {0, 2, 12, 14, 0, 9, false}};
    fn.code = {instruction(0, 0x14), instruction(1, 0x7a), instruction(2, 0x26),
               instruction(3, 0x12), instruction(5, 0x10), instruction(7, 0x16),
               instruction(8, 0xfe11), instruction(10, 0x26), instruction(11, 0xfe1a),
               instruction(13, 0x26), instruction(14, 0x17), instruction(15, 0xfe11),
               instruction(17, 0x26), instruction(18, 0xde, 0, 14), instruction(20, 0x02),
               instruction(21, 0x2a)};
    synthetic_byref(module, plan, fn, method);
    negative(module, plan, fn, 21);
    fn.code[3].op = 0x0e;
    verify(module, plan, fn);
}

size_t perturb(const Module& module, const Plan& plan) {
    const auto& source = plan.methods.at(plan.entry);
    size_t tests = 0;
    if (source.method->name == "UnboundNameof") {
        numeric_cases(module, plan, source);
        wide_static_cases(module, source);
        stack_memory_cases(module, source);
        typed_reference_cases(module, source);
        indirect_cases(module, source);
        tail_cases(module, source);
        delegate_array_cases(module, source);
        stack_span_cases(module, source);
        reference_address_cases(module, source);
        value_cases(module, source);
        filter_cases(module, plan, source);
        auto fn = source;
        auto method = *source.method;
        fn.method = &method;
        method.init_locals = false;
        fn.locals = {{Kind::I32}};
        fn.code = {instruction(0, 0x06), instruction(1, 0x2a)};
        negative(module, plan, fn, 0);
        method.init_locals = true;
        verify(module, plan, fn);
        fn.signature.result = {Kind::ByRef};
        fn.code = {instruction(0, 0x12), instruction(2, 0x2a)};
        negative(module, plan, fn, 2);
        // A later path shortens the lifetime of the byref in local 1.
        // The already visited load and return must both be rechecked.
        fn.signature.parameters = {{Kind::ByRef}};
        fn.locals.push_back({Kind::ByRef});
        fn.code = {instruction(0, 0x16), instruction(1, 0x2d, 0, 7), instruction(3, 0x12),
                   instruction(5, 0x0b, 1), instruction(6, 0), instruction(7, 0),
                   instruction(8, 0x2b, 0, 9), instruction(10, 0x02), instruction(11, 0x0b, 1),
                   instruction(12, 0x07, 1), instruction(13, 0x2a)};
        synthetic_byref(module, plan, fn, method);
        negative(module, plan, fn, 13);
        fn.code[2].op = 0x0e;
        verify(module, plan, fn);
        fn.signature.parameters.clear();
        fn.signature.result = {Kind::I32};
        method.signature_size = source.method->signature_size;
        // Both paths reach the same pop with equal height and incompatible kinds.
        fn.code = {instruction(0, 0x16), instruction(1, 0x2d, 0, 4), instruction(3, 0x14),
                   instruction(4, 0x2b, 0, 5), instruction(6, 0x16), instruction(7, 0x26),
                   instruction(8, 0x16), instruction(9, 0x2a)};
        negative(module, plan, fn, 7);
        fn.code[4].op = 0x14;
        verify(module, plan, fn);
        // Double arrays are supported. Their element cannot carry an owner
        // token, nor can ldelem.i8 read it just because the widths agree.
        fn.code = {instruction(0, 0x21), instruction(9, 0x69), instruction(10, 0x2a)};
        verify(module, plan, fn);
        auto wide_array = plan;
        wide_array.types[1] = {Kind::F64};
        fn.code = {instruction(0, 0x16), instruction(1, 0x8d, 1), instruction(6, 0x8e),
                   instruction(7, 0x69), instruction(8, 0x2a)};
        verify(module, wide_array, fn);
        wide_array.types[1].token = source.owner;
        negative(module, wide_array, fn, 1, 5);
        wide_array.types[1].token = 0;
        fn.code = {instruction(0, 0x17), instruction(1, 0x8d, 1), instruction(6, 0x16),
                   instruction(7, 0x99), instruction(8, 0x69), instruction(9, 0x2a)};
        verify(module, wide_array, fn);
        fn.code[3].op = 0x96;
        negative(module, wide_array, fn, 7);
        tests += 6;
    }
    if (source.method->name == "SpanReadOnly") {
        for (const auto& pair : plan.methods) {
            auto fn = pair.second;
            if (fn.method->name == "Head") {
                auto& code = fn.code;
                check(code.size() >= 2 && code[code.size() - 2].op == 0x4a);
                const auto il = code.back().il;
                code[code.size() - 2].op = 0x16;
                code.back().op = 0x54;
                negative(module, plan, fn, il);
                ++tests;
            }
        }
    }
    if (source.method->name == "SpanEmpty") {
        cleanup_cases(module, plan, source);
        span_cases(module, source);
        auto fn = source;
        const auto& h = fn.handlers.at(0);
        auto& leave = fn.code.at(h.end - 1);
        const auto saved = leave.target;
        leave.target = h.handler;
        negative(module, plan, fn, leave.il);
        leave.target = saved;
        leave.op = 0x2b;
        negative(module, plan, fn, leave.il);
        leave.op = 0xde;
        auto& start = fn.code.at(h.handler);
        start.op = 0x65;
        negative(module, plan, fn, start.il);
        tests += 3;
    }
    if (source.method->name == "PartialEvent") {
        address_cases(module, plan, source);
        virtual_pointer_cases(module, plan, source);
        auto fn = source;
        for (auto& ins : fn.code) {
            if (ins.op == 0x7b) {
                ins.op = 0x7e;
                negative(module, plan, fn, ins.il);
                ++tests;
                break;
            }
        }
        auto changed = plan;
        uint32_t target = 0;
        for (const auto& ins : source.code) {
            if (ins.op == 0xfe06) {
                target = ins.operand;
                changed.calls.at(target).signature.parameters.push_back({Kind::I32});
            } else if (target && ins.op == 0x73) {
                negative(module, changed, source, ins.il);
                ++tests;
                break;
            }
        }
        for (const auto& pair : plan.methods) {
            auto ctor = pair.second;
            if (ctor.method->name == ".ctor") {
                ctor.code = {instruction(0, 0x2a)};
                negative(module, plan, ctor, 0);
                ++tests;
                break;
            }
        }
    }
    verify(module, plan, source);
    return tests;
}

Image read_image(const char* path) {
    std::ifstream file(path, std::ios::binary);
    check(file.good());
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    return novaclr::metadata::parse_image(bytes.data(), bytes.size());
}

void wide_instance_cases(const Module& module, Function fn, uint32_t owner) {
    const auto method = field_probe_method(*fn.method, 2);
    fn.method = &method;
    fn.locals.clear();
    fn.handlers.clear();
    Plan plan;
    const Type receiver{module.classes.at(owner).value_type ? Kind::StructAddress : Kind::Object, owner};
    for (const auto kind : {Kind::I64, Kind::F32, Kind::F64}) {
        const Type type{kind};
        fn.signature = {type, {receiver, type}, false};
        auto& field = plan.fields[1];
        field = {type, owner, false, false};
        fn.code = {instruction(0, 0x02), instruction(1, 0x03, 1), instruction(2, 0x7d, 1),
                   instruction(7, 0x02), instruction(8, 0x7b, 1), instruction(13, 0x2a)};
        verify(module, plan, fn);
        field.read_only = true;
        negative(module, plan, fn, 2);
        field.read_only = false;
        fn.code[4].op = 0x7c;
        negative(module, plan, fn, 13); // An address cannot be returned as a value.
        fn.code[5] = instruction(13, kind == Kind::I64 ? 0x4c : kind == Kind::F32 ? 0x4e : 0x4f);
        fn.code.push_back(instruction(14, 0x2a));
        verify(module, plan, fn);
        fn.code[5].op = kind == Kind::F64 ? 0x4e : 0x4f;
        negative(module, plan, fn, 13);
        fn.signature.parameters[1] = {Kind::I32};
        negative(module, plan, fn, 2);
        if (receiver.kind == Kind::Object) {
            fn.signature.parameters = {{Kind::String}, type};
            negative(module, plan, fn, 2);
        }
    }
}

void struct_assembly(const char* path) {
    const auto image = read_image(path);
    const Module module(image);
    size_t entries = 0;
    std::set<uint32_t> visited;
    bool address = false;
    bool constructor = false;
    for (const auto& method : image.methods) {
        if ((method.flags & 0x17) != 0x16 || method.type != "StructCases" || method.signature != "i32(i32)") {
            continue;
        }
        const auto plan = compile(image, method);
        if (!entries) {
            bool tested = false;
            for (const auto& row : module.classes) {
                if (row.second.value_type && !row.second.generic) {
                    wide_instance_cases(module, plan.methods.at(method.token), row.first);
                    tested = true;
                    break;
                }
            }
            check(tested);
        }
        for (const auto& row : plan.methods) {
            const auto& fn = row.second;
            visited.insert(row.first);
            constructor |= fn.method->name == ".ctor" && plan.classes.at(fn.owner).value_type;
            for (const auto type : fn.signature.parameters) {
                address |= type.kind == Kind::StructAddress;
            }
        }
        ++entries;
    }
    std::cout << entries << " struct entries, " << visited.size() << " reachable methods\n";
    check(entries >= 13 && address && constructor);
}

void string_assembly(const char* path, const char* runtime_path, const char* core_path) {
    const auto image = read_image(path);
    const auto runtime = read_image(runtime_path);
    const auto core = read_image(core_path);
    const std::vector<const novaclr::metadata::Image*> images{&image, &runtime, &core};
    ModuleIndex index;
    size_t ordinal = 0;
    size_t contains = 0;
    std::set<std::pair<std::string_view, size_t>> ranges;
    const Module module(image);
    std::set<std::pair<Builtin, size_t>> shapes;
    size_t entries = 0;
    for (const auto& method : image.methods) {
        if ((method.flags & 0x17) != 0x16 || method.type != "Dynamic") {
            continue;
        }
        const auto plan = index.compile(image, method, images);
        ++entries;
        for (const auto& pair : plan.calls) {
            const auto& call = pair.second;
            const auto& sig = call.signature;
            bool range = false;
            bool instance = call.builtin == Builtin::StringIndexOfString;
            const auto body = plan.linked_calls.find(pair.first);
            if (body != plan.linked_calls.end()) {
                const auto& fn = body->second->root().function;
                if (fn.method->type != "System.String" || sig.parameters.empty()) continue;
                range = (fn.method->name == "IndexOf" || fn.method->name == "LastIndexOf") &&
                        sig.parameters.size() >= 2 && sig.parameters.front().kind == Kind::I32;
                if (!range && ((fn.method->name != "CompareOrdinal" && fn.method->name != "Contains") ||
                               sig.parameters.front().kind != Kind::String)) continue;
                check(fn.origin == &core && call.builtin == Builtin::None);
                instance = range || fn.method->name == "Contains";
                if (range) {
                    check(sig.parameters.size() <= 3 &&
                          std::all_of(sig.parameters.begin(), sig.parameters.end(),
                                      [](Type t) { return t == Type{Kind::I32}; }));
                    ranges.emplace(fn.method->name, sig.parameters.size());
                } else if (instance) {
                    check(sig.parameters.size() == 1);
                    ++contains;
                } else {
                    check(sig.parameters.size() == 2 && sig.parameters[1].kind == Kind::String);
                    ++ordinal;
                }
            } else {
                if (!instance && call.builtin != Builtin::StringCompareOrdinal &&
                    call.builtin != Builtin::StringCompare) continue;
                check(call.owner.kind == Kind::String);
                if (call.builtin == Builtin::StringCompareOrdinal) check(sig.parameters.size() == 5);
            }
            check(sig.instance == instance && sig.result.kind == Kind::I32 &&
                  !sig.parameters.empty() && sig.parameters.front().kind == (range ? Kind::I32 : Kind::String));
            if (!range) shapes.emplace(call.builtin, sig.parameters.size());

            // Reuse the exact bound overload. Check receiver and parameter
            // categories independently of the fixture's branch structure.
            auto fn = plan.methods.at(method.token);
            // The linked verifier authenticates the opcode and MemberRef
            // against the original method body at this precise IL offset.
            const auto site = std::find_if(fn.code.begin(), fn.code.end(), [&](const Instruction& ins) {
                return ins.op == (instance ? 0x6fu : 0x28u) && ins.operand == pair.first;
            });
            check(site != fn.code.end());
            const Instruction bound = *site;
            fn.code.clear();
            uint32_t il = 0;
            if (instance) {
                fn.code.push_back(instruction(il++, 0x14));
            }
            for (const auto argument : sig.parameters) {
                check(argument.kind == Kind::String || argument.kind == Kind::I32);
                fn.code.push_back(instruction(il++, argument.kind == Kind::String ? 0x14 : 0x16));
            }
            check(il <= bound.il);
            il = bound.il;
            fn.code.push_back(bound);
            fn.code.push_back(instruction(il + 5, 0x2a));
            verify(module, plan, fn);
            const auto operands = sig.parameters.size() + (instance ? 1u : 0u);
            for (size_t i = 0; i < operands; ++i) {
                const auto original = fn.code[i].op;
                fn.code[i].op = original == 0x14 ? 0x16 : 0x14;
                negative(module, plan, fn, il);
                fn.code[i].op = original;
            }
        }
    }
    std::cout << entries << " string entries, " << shapes.size() << " comparison and search overloads\n";
    check(shapes.size() == 8 && ordinal == 1 && contains == 1);
    check(ranges.size() == 4);
    std::cout << ranges.size() << " linked Char range search overloads\n";
}

void number_assembly(const char* path) {
    const auto image = read_image(path);
    size_t entries = 0;
    std::set<uint32_t> visited;
    std::set<Kind> results;
    for (const auto& method : image.methods) {
        if ((method.flags & 0x17) != 0x16 || method.type != "NumberCases") {
            continue;
        }
        const auto plan = compile(image, method);
        for (const auto& row : plan.methods) {
            visited.insert(row.first);
            results.insert(row.second.signature.result.kind);
        }
        ++entries;
    }
    std::cout << entries << " numeric entries, " << visited.size() << " reachable methods\n";
    check(entries >= 31 && results.count(Kind::I64) && results.count(Kind::F32) && results.count(Kind::F64));
}

void boxed_interfaces(const char* path) {
    const auto image = read_image(path);
    const Module module(image);
    size_t entries = 0;
    for (const auto& method : image.methods) {
        if (method.type != "InterfaceCases" || method.name.compare(0, 3, "Box") != 0) {
            continue;
        }
        const auto plan = compile(image, method);
        auto fn = plan.methods.at(method.token);
        uint32_t token = 0;
        uint32_t slot = 0;
        for (const auto& ins : fn.code) {
            if (ins.op == 0x8c) {
                token = ins.operand;
            }
        }
        for (const auto& item : plan.calls) {
            const auto& call = item.second;
            if (call.signature.instance && call.owner.kind == Kind::Object &&
                module.classes.at(call.owner.token).is_interface) {
                slot = item.first;
                break;
            }
        }
        check(token && slot);
        const auto face = plan.calls.at(slot).owner;
        fn.signature = {face, {plan.types.at(token)}, false};
        fn.code = {instruction(0, 0x02), instruction(1, 0x8c, token), instruction(6, 0x2a)};
        verify(module, plan, fn);
        fn.code[1].op = 0x00;
        negative(module, plan, fn, 6); // A raw value is not an interface reference.
        fn.code[1].op = 0x8c;
        bool unrelated = false;
        for (const auto& item : module.classes) {
            if (item.second.is_interface && !item.second.generic &&
                !module.assignable({Kind::Object, item.first}, {Kind::Object, token})) {
                fn.signature.result = {Kind::Object, item.first};
                negative(module, plan, fn, 6);
                unrelated = true;
                break;
            }
        }
        check(unrelated);
        fn.locals = {face};
        fn.signature.result = {Kind::I32};
        fn.code = {instruction(0, 0x02), instruction(1, 0x8c, token), instruction(6, 0x0a),
                   instruction(7, 0x06), instruction(8, 0xfe07, slot), instruction(14, 0x26),
                   instruction(15, 0x16), instruction(16, 0x2a)};
        negative(module, plan, fn, 8, 5);
        ++entries;
    }
    std::cout << entries << " boxed interface calls checked\n";
    check(entries >= 4);
}

void constrained_interfaces(const char* path) {
    const auto image = read_image(path);
    const Module module(image);
    size_t defaults = 0;
    size_t direct = 0;
    for (const auto& method : image.methods) {
        if (method.type != "CounterCases" || (method.flags & 0x17) != 0x16) {
            continue;
        }
        auto plan = compile(image, method);
        auto fn = plan.methods.at(method.token);
        for (auto& ins : fn.code) {
            if (!ins.constraint) {
                continue;
            }
            auto& body = plan.methods.at(ins.implementation);
            if (body.owner == ins.constraint) {
                ++direct;
                continue;
            }
            check(module.classes.at(body.owner).is_interface);
            const auto saved = body;
            body.signature.result = {Kind::F32};
            negative(module, plan, fn, ins.il);
            body = saved;
            body.owner = fn.owner;
            negative(module, plan, fn, ins.il);
            body = saved;
            // Both slots have the same owner and signature. A substitute body
            // from another slot still must be rejected at the original call.
            bool wrong_slot = false;
            for (const auto& other : image.methods) {
                if (other.token != ins.implementation && module.owners.at(other.token) == body.owner) {
                    Function replacement;
                    replacement.method = &other;
                    replacement.owner = body.owner;
                    replacement.signature = module.signature(other.token);
                    check(replacement.signature.parameters == body.signature.parameters &&
                          replacement.signature.result == body.signature.result);
                    ins.implementation = other.token;
                    plan.methods[other.token] = replacement;
                    negative(module, plan, fn, ins.il);
                    wrong_slot = true;
                    break;
                }
            }
            check(wrong_slot);
            ++defaults;
        }
    }
    std::cout << defaults << " constrained defaults, " << direct << " direct struct calls checked\n";
    check(defaults >= 3 && direct >= 2);
}

void constrained_faults(const char* path) {
    const auto image = read_image(path);
    const Module module(image);
    size_t faults = 0;
    size_t resolved = 0;
    for (const auto& method : image.methods) {
        if (method.type != "ConflictCases") {
            continue;
        }
        auto plan = compile(image, method);
        auto fn = plan.methods.at(method.token);
        for (size_t i = 0; i < fn.code.size(); ++i) {
            auto& ins = fn.code[i];
            if (!ins.constraint) {
                continue;
            }
            const auto target = ins.implementation;
            if (method.name == "Working") {
                check(!dispatch_fault(target));
                ++resolved;
            } else {
                const bool ambiguous = method.name.find("Ambiguous") != std::string::npos;
                check(target == (ambiguous ? ambiguous_target : missing_target));
                ++faults;
            }
            ins.implementation = target == ambiguous_target ? missing_target : ambiguous_target;
            negative(module, plan, fn, ins.il);
            ins.implementation = target;
            auto& sig = plan.calls.at(ins.operand).signature;
            const auto saved = sig;
            sig.result = {Kind::F64};
            negative(module, plan, fn, ins.il);
            sig = saved;
            // Neither a pre-recorded fault nor a catch around the call
            // permits an invalid receiver to reach the execution engine.
            check(i >= 2 && fn.code[i - 2].op == 0x12);
            fn.code[i - 2].op = 0x14;
            negative(module, plan, fn, ins.il);
        }
    }
    check(faults == 4 && resolved == 1);
    std::cout << faults << " constrained faults, " << resolved << " resolved slot checked\n";
}

void reference_field_cases(const Module& module, Function fn, uint32_t owner) {
    Plan plan;
    auto method = *fn.method;
    method.max_stack = 2;
    fn.method = &method;
    fn.handlers.clear();
    fn.locals.clear();
    const Type receiver{Kind::StructAddress, owner};
    const Type value{Kind::Struct, owner};
    const Type object{Kind::Object};
    auto& field = plan.fields[1];
    for (const auto kind : {Kind::Object, Kind::Delegate, Kind::String, Kind::Array}) {
        const Type type{kind};
        field = {type, owner, false, false};
        fn.signature = {type, {receiver, type}, false};
        fn.code = {instruction(0, 0x02), instruction(1, 0x03, 1), instruction(2, 0x7d, 1),
                   instruction(7, 0x02), instruction(8, 0x7b, 1), instruction(13, 0x2a)};
        verify(module, plan, fn);
        fn.code[1].op = 0x14;
        verify(module, plan, fn);
        // A synthetic field without a metadata FieldDef must still be
        // rejected at ldflda, before any use as a managed address.
        fn.code[4].op = 0x7c;
        negative(module, plan, fn, 8, 5);
        fn.code[4].op = 0x7b;
        field.read_only = true;
        negative(module, plan, fn, 2);
        field.read_only = false;
        fn.code[1].op = 0x16;
        negative(module, plan, fn, 2);
    }
    plan.types[1] = value;
    plan.types[2] = {Kind::I32};
    field = {object, owner, false, false};
    fn.signature = {{}, {receiver, value}, false};
    fn.locals = {object};
    fn.code = {instruction(0, 0x03, 1), instruction(1, 0x8c, 1), instruction(6, 0x0a),
               instruction(7, 0x02), instruction(8, 0x06), instruction(9, 0x7d, 1), instruction(14, 0x2a)};
    negative(module, plan, fn, 9, 5);
    fn.signature.parameters[1] = {Kind::I32};
    fn.code[1].operand = 2;
    verify(module, plan, fn);
    fn.signature.parameters[1] = {Kind::Exception};
    fn.code[1].op = 0x00;
    negative(module, plan, fn, 9, 5);
    // At a merge the Object path must not erase the other path's origin.
    fn.signature.parameters.push_back(object);
    fn.code = {instruction(0, 0x16), instruction(1, 0x2d, 0, 4), instruction(3, 0x03, 1),
               instruction(4, 0x2b, 0, 5), instruction(6, 0x04, 2), instruction(7, 0x0a),
               instruction(8, 0x02), instruction(9, 0x06), instruction(10, 0x7d, 1), instruction(15, 0x2a)};
    negative(module, plan, fn, 10, 5);
}

void struct_array_cases(const Module& module, Function fn, uint32_t owner) {
    // Entry and Other have identical layouts. Their arrays still have
    // distinct identities, including at merges and element addresses.
    uint32_t other = 0;
    for (const auto& row : module.classes) {
        if (row.first != owner && row.second.value_type &&
            module.tables.string(module.tables.get(2, row.first & 0xffffffu, 1)) == "Other") {
            other = row.first;
        }
    }
    check(other != 0);
    auto method = *fn.method;
    method.max_stack = 3;
    fn.method = &method;
    fn.handlers.clear();
    const Type element{Kind::Struct, owner};
    const Type address{Kind::StructAddress, owner};
    const Type items{Kind::StructArray, owner};
    const Type foreign{Kind::StructArray, other};
    Plan plan;
    plan.types[owner] = element;
    plan.types[other] = {Kind::Struct, other};
    fn.signature = {element, {element}, false};
    fn.locals = {items};
    fn.code = {instruction(0, 0x17), instruction(1, 0x8d, owner), instruction(6, 0x0a),
               instruction(7, 0x06), instruction(8, 0x16), instruction(9, 0x02),
               instruction(10, 0xa4, owner), instruction(15, 0x06), instruction(16, 0x16),
               instruction(17, 0xa3, owner), instruction(22, 0x2a)};
    verify(module, plan, fn);
    fn.code[1].operand = other;
    negative(module, plan, fn, 6);
    fn.code[1].operand = owner;
    fn.code[6].operand = other;
    negative(module, plan, fn, 10);
    fn.code[6].operand = owner;
    fn.code[9].operand = other;
    negative(module, plan, fn, 17);
    for (const auto op : {0x94u, 0x9au}) {
        fn.code[9].op = op;
        negative(module, plan, fn, 17);
    }
    fn.signature = {items, {items, foreign}, false};
    fn.code = {instruction(0, 0x16), instruction(1, 0x2d, 0, 4), instruction(3, 0x14),
               instruction(4, 0x2b, 0, 5), instruction(6, 0x02), instruction(7, 0x2a)};
    verify(module, plan, fn);
    fn.code[2] = instruction(3, 0x03, 1);
    negative(module, plan, fn, 7);
    fn.code = {instruction(0, 0x02), instruction(1, 0x2a)};
    fn.signature.result = {Kind::Object};
    negative(module, plan, fn, 1);
    fn.signature.result = {Kind::I32};
    fn.code = {instruction(0, 0x02), instruction(1, 0x8e), instruction(2, 0x2a)};
    verify(module, plan, fn);
    fn.signature = {{}, {items}, false};
    plan.fields[1] = {items, owner, true, false};
    fn.code = {instruction(0, 0x02), instruction(1, 0x80, 1), instruction(6, 0x2a)};
    negative(module, plan, fn, 1, 5);
    plan.fields[1].is_static = false;
    fn.code[1].op = 0x7d;
    negative(module, plan, fn, 1, 5);
    fn.code = {instruction(0, 0x02), instruction(1, 0x16), instruction(2, 0x8f, owner),
               instruction(7, 0xfe15, owner), instruction(13, 0x2a)};
    verify(module, plan, fn);
    fn.code[2].read_only = true;
    negative(module, plan, fn, 7);
    fn.code[3].op = 0x71;
    fn.signature.result = element;
    verify(module, plan, fn);
    fn.code[2].read_only = false;
    fn.code[2].operand = other;
    negative(module, plan, fn, 2);
    fn.code[2].operand = owner;
    fn.code[3].op = 0x2a;
    // A writable array element can outlive the producer, as can its
    // interior field. A readonly alias cannot be returned as writable.
    fn.signature.result = address;
    verify(module, plan, fn);
    fn.code[2].read_only = true;
    negative(module, plan, fn, 7);
    plan.fields[1] = {{Kind::I32}, owner, false, false};
    fn.signature.result = {Kind::ByRef};
    fn.code[3] = instruction(7, 0x7c, 1);
    negative(module, plan, fn, 13);
    fn.code[2].read_only = false;
    verify(module, plan, fn);
    fn.signature.parameters[0] = {Kind::StructArray, fn.owner};
    negative(module, plan, fn, 0);

    // Identically typed addresses backed by a local must stay in the frame.
    method.init_locals = true;
    fn.signature = {address, {items}, false};
    fn.locals = {element};
    fn.code = {instruction(0, 0x12), instruction(2, 0x2a)};
    negative(module, plan, fn, 2);
    fn.signature.result = {Kind::ByRef};
    fn.code = {instruction(0, 0x12), instruction(2, 0x7c, 1), instruction(7, 0x2a)};
    negative(module, plan, fn, 7);
}

void reference_address_cases(const Module& module, Function fn, uint32_t token) {
    Plan plan;
    auto method = *fn.method;
    method.max_stack = 2;
    fn.method = &method;
    fn.handlers.clear();
    fn.locals.clear();
    const auto field = module.field(token);
    check(field.type == Type{Kind::String});
    plan.fields[token] = field;
    const Type receiver{Kind::StructAddress, field.owner};
    fn.signature = {field.type, {receiver}, false};
    fn.code = {instruction(0, 0x02), instruction(1, 0x7c, token),
               instruction(6, 0x50), instruction(7, 0x2a)};
    verify(module, plan, fn);
    fn.code[2].op = 0x4a; // ldind.i4 cannot reinterpret the reference slot.
    negative(module, plan, fn, 6);
    fn.code[2].op = 0x50;
    plan.fields[token].read_only = true;
    negative(module, plan, fn, 1);
    plan.fields[token] = field;

    fn.signature = {{}, {{Kind::StructArray, field.owner}}, false};
    plan.types[field.owner] = {Kind::Struct, field.owner};
    fn.code = {instruction(0, 0x02), instruction(1, 0x16), instruction(2, 0x8f, field.owner),
               instruction(7, 0x7c, token), instruction(12, 0x14), instruction(13, 0x51),
               instruction(14, 0x2a)};
    verify(module, plan, fn);
    fn.code[2].read_only = true;
    negative(module, plan, fn, 13);
    fn.code[2].read_only = false;
    fn.code[4].op = 0x16;
    negative(module, plan, fn, 13);

    // A string field and an array field are both references but do not
    // provide interchangeable storage. Drop the result to isolate the join.
    uint32_t items = 0;
    for (const auto& entry : module.owners) {
        if ((entry.first >> 24) == 4 && entry.second == field.owner &&
            module.field(entry.first).type.kind == Kind::Array) {
            items = entry.first;
            break;
        }
    }
    check(items != 0);
    plan.fields[items] = module.field(items);
    fn.signature = {{}, {receiver}, false};
    fn.code = {instruction(0, 0x16), instruction(1, 0x2d, 0, 5), instruction(3, 0x02),
               instruction(4, 0x7c, token), instruction(9, 0x2b, 0, 7), instruction(11, 0x02),
               instruction(12, 0x7c, token), instruction(17, 0x26), instruction(18, 0x2a)};
    verify(module, plan, fn);
    fn.code[6].operand = items;
    negative(module, plan, fn, 17);
}

void reference_assembly(const char* path) {
    const auto image = read_image(path);
    const Module module(image);
    size_t entries = 0;
    std::set<Kind> fields;
    for (const auto& method : image.methods) {
        if (method.type != "RefCases" || (method.flags & 0x17) != 0x16) {
            continue;
        }
        const auto plan = compile(image, method);
        ++entries;
        for (const auto& item : plan.fields) {
            const auto& field = item.second;
            if (module.classes.at(field.owner).value_type) {
                if (fields.empty()) {
                    reference_field_cases(module, plan.methods.at(method.token), field.owner);
                    struct_array_cases(module, plan.methods.at(method.token), field.owner);
                }
                if (field.type.kind == Kind::String && !fields.count(Kind::String)) {
                    reference_address_cases(module, plan.methods.at(method.token), item.first);
                }
                fields.insert(field.type.kind);
            }
        }
    }
    check(entries >= 12 && fields.count(Kind::Object) && fields.count(Kind::Array) &&
          fields.count(Kind::String) && fields.count(Kind::Struct));
    std::cout << entries << " struct reference entries checked\n";
}

void closed_method_cases(const Module& module, Plan plan) {
    const auto& fn = plan.methods.at(plan.entry);
    for (const auto& ins : fn.code) {
        if (ins.op != 0x28 || !plan.calls.at(ins.operand).specialization) {
            continue;
        }
        auto& call = plan.calls.at(ins.operand);
        auto& body = plan.methods.at(call.specialization);
        body.signature.result = {Kind::F64};
        negative(module, plan, fn, ins.il);
        body.signature = call.signature;
        call.specialization = fn.method->token;
        negative(module, plan, fn, ins.il);
        return;
    }
    check(false);
}

void stack_assembly(const char* path) {
    const auto image = read_image(path);
    size_t entries = 0;
    for (const auto& method : image.methods) {
        if (method.type == "StackCases" && (method.flags & 0x17) == 0x16) {
            compile(image, method);
            ++entries;
        }
    }
    std::cout << entries << " stackalloc entries checked\n";
    check(entries >= 6);
}

void pointer_cases(const Module& module, Plan plan) {
    auto fn = plan.methods.at(plan.entry);
    auto method = *fn.method;
    method.max_stack = 3;
    fn.method = &method;
    fn.locals = {{Kind::FunctionLocal}};
    std::set<uint32_t> targets;
    uint32_t site = 0;
    for (const auto& ins : fn.code) {
        if (ins.op == 0xfe06) targets.insert(ins.operand);
        if (ins.op == 0x29) site = ins.operand;
    }
    check(targets.size() == 2 && site != 0);
    const auto first = *targets.begin();
    const auto second = *targets.rbegin();
    fn.code = {instruction(0, 0x02), instruction(1, 0x02), instruction(2, 0x2d, 0, 5),
               instruction(4, 0xfe06, first), instruction(10, 0x2b, 0, 6),
               instruction(12, 0xfe06, second), instruction(18, 0x29, site), instruction(23, 0x2a)};
    verify(module, plan, fn);
    fn.code[6].tail = true;
    verify(module, plan, fn);
    plan.calls.at(first).signature.result = {};
    negative(module, plan, fn, 18);
    plan.calls.at(first).signature.result = {Kind::I32};
    fn.code = {instruction(0, 0x02), instruction(1, 0x06), instruction(2, 0x29, site), instruction(7, 0x2a)};
    for (const bool init : {false, true}) {
        method.init_locals = init;
        negative(module, plan, fn, 1);
    }
    fn.code = {instruction(0, 0xfe06, first), instruction(6, 0x0a), instruction(7, 0x02),
               instruction(8, 0x06), instruction(9, 0x29, site), instruction(14, 0x2a)};
    verify(module, plan, fn);
    fn.locals.front().token = UINT32_MAX;
    negative(module, plan, fn, 6);
    fn.locals.front().token = 0;
    plan.calls.at(site).signature.parameters.clear();
    negative(module, plan, fn, 9);
    plan.calls.at(site).signature.parameters = {{Kind::I32}};
    fn.code[0].op = 0x16;
    negative(module, plan, fn, 6);
    fn.code[0].op = 0xfe06;
    plan.calls.at(first).signature.instance = true;
    negative(module, plan, fn, 6, 5);
    plan.calls.at(first).signature.instance = false;
    plan.calls.at(first).signature.parameters.clear();
    negative(module, plan, fn, 6);
}

void array_and_pointer_assemblies(const char* arrays, const char* pointers) {
    const auto image = read_image(arrays);
    size_t entries = 0;
    std::set<uint32_t> operations;
    for (const auto& method : image.methods) {
        if (method.type == "ArrayCases" && (method.flags & 0x17) == 0x16) {
            const auto plan = compile(image, method);
            ++entries;
            for (const auto& item : plan.methods) {
                for (const auto& ins : item.second.code) {
                    if ((ins.op == 0x8d || ins.op == 0x8f || ins.op == 0xa3 || ins.op == 0xa4) &&
                        plan.types.at(ins.operand).kind == Kind::Struct) {
                        operations.insert(ins.op);
                    }
                }
            }
        }
    }
    check(entries >= 14 && operations.size() == 4);
    const auto pointer_image = read_image(pointers);
    const Module module(pointer_image);
    size_t calls = 0;
    bool select = false;
    for (const auto& method : pointer_image.methods) {
        if (method.type == "PointerCases" && (method.flags & 0x17) == 0x16) {
            const auto plan = compile(pointer_image, method);
            if (method.name == "Select") {
                pointer_cases(module, plan);
                select = true;
            }
            ++calls;
        }
    }
    check(calls >= 4 && select);
    std::cout << entries << " struct array entries, " << calls << " function pointer entries checked\n";
}

void rejected_pointers(const char* path) {
    const auto image = read_image(path);
    const std::map<std::string_view, uint32_t> offsets{
        {"WrongTarget", 10}, {"ZeroInit", 5}, {"MaybeAssigned", 15},
        {"WrongCall", 14}, {"WrongSource", 5}, {"Unmanaged", 0}};
    size_t rejected = 0;
    for (const auto& method : image.methods) {
        const auto expected = offsets.find(method.name);
        if (expected == offsets.end()) {
            continue;
        }
        try {
            compile(image, method);
        } catch (const novaclr::ir::Error& e) {
            if (e.token != method.token || e.il_offset != expected->second ||
                e.status != (method.name == "Unmanaged" ? 5 : 3)) {
                throw;
            }
            ++rejected;
        }
    }
    check(rejected == offsets.size());
    std::cout << rejected << " invalid function pointer methods rejected\n";
}

void static_delegates(const char* path) {
    const auto image = read_image(path);
    const Module module(image);
    size_t entries = 0;
    for (const auto& method : image.methods) {
        if (method.type != "Cases" || (method.name != "OpenStatic" && method.name != "ClosedStatic" &&
            method.name != "NullStatic" && method.name != "ObjectStatic")) {
            continue;
        }
        auto plan = compile(image, method);
        ++entries;
        if (method.name != "ClosedStatic") {
            continue;
        }
        auto fn = plan.methods.at(plan.entry);
        uint32_t method_token = 0;
        uint32_t constructor = 0;
        for (const auto& item : plan.calls) {
            if (item.second.builtin == Builtin::DelegateCtor) {
                constructor = item.first;
            } else if (item.second.builtin == Builtin::None &&
                       image.methods.at((item.second.method & 0xffffffu) - 1).name == "Bound") {
                method_token = item.first;
            }
        }
        check(method_token && constructor);
        auto& target = plan.calls.at(method_token).signature;
        const auto saved = target;
        fn.code = {instruction(0, 0x14), instruction(1, 0xfe06, method_token),
                   instruction(7, 0x73, constructor), instruction(12, 0x26),
                   instruction(13, 0x16), instruction(14, 0x2a)};
        verify(module, plan, fn); // null is the captured first parameter
        target.parameters.at(0) = {Kind::I32};
        negative(module, plan, fn, 7, 5);
        target = saved;
        target.parameters.at(1) = {Kind::F64};
        negative(module, plan, fn, 7);
        target = saved;
        fn.code[0].op = 0x02;
        fn.signature.parameters[0] = {Kind::Object};
        negative(module, plan, fn, 7);
    }
    check(entries == 4);
    std::cout << entries << " static delegate entries checked\n";
}

void generic_owners(const char* path) {
    const auto image = read_image(path);
    const Module module(image);
    size_t entries = 0;
    size_t classes = 0;
    size_t methods = 0;
    for (const auto& method : image.methods) {
        if (method.type != "OwnerCases" || (method.flags & 0x17) != 0x16) {
            continue;
        }
        auto plan = compile(image, method);
        ++entries;
        const auto& entry = plan.methods.at(plan.entry);
        // A non-generic caller can also reach a generic method indirectly.
        // Exercise and New close a method on a non-generic exception type.
        bool tested = false;
        for (const auto& row : plan.methods) {
            const auto& fn = row.second;
            for (const auto& ins : fn.code) {
                if (ins.op != 0x28 || !plan.calls.at(ins.operand).specialization) continue;
                auto& call = plan.calls.at(ins.operand);
                const auto& body = plan.methods.at(call.specialization);
                if (module.classes.at(body.owner).generic) {
                    check(body.owner_instance && !body.declaring_arguments.empty());
                    check(call.owner == Type{Kind::Object, body.owner});
                    ++classes;
                } else {
                    check(!body.owner_instance && body.declaring_arguments.empty() && !body.method_arguments.empty());
                    check(call.owner == module.type(body.owner));
                    ++methods;
                }
                check(body.owner != entry.owner);
                call.owner = {Kind::Object, entry.owner};
                negative(module, plan, fn, ins.il);
                tested = true;
                break;
            }
            if (tested) break;
        }
        check(tested);
    }
    check(classes >= 18 && methods >= 3 && classes + methods == entries);
    std::cout << classes << " closed class entries, " << methods << " method-only closures checked\n";
}

void readonly_static_cases(const Module& module, Plan plan) {
    for (auto& item : plan.fields) {
        auto& field = item.second;
        if (!field.owner_instance || !field.read_only) {
            continue;
        }
        auto& owner = plan.closed_owners.at(field.owner_instance);
        const auto& init = plan.methods.at(owner.initializer);
        const auto& entry = plan.methods.at(plan.entry);
        const auto code = std::find_if(init.code.begin(), init.code.end(), [&](const Instruction& ins) {
            return ins.op == 0x80 && ins.operand == item.first;
        });
        check(code != init.code.end() && init.method->name == ".cctor");
        const auto saved = field;
        field.read_only = false;
        negative(module, plan, init, code->il);
        field = saved;
        field.definition = 0;
        negative(module, plan, init, code->il);
        field = saved;
        field.owner_instance = 0;
        negative(module, plan, init, code->il);
        field = saved;

        // Keep the same TypeDef and MethodDef but give the field a distinct
        // closed owner. Its own initializer is valid, the original is not.
        const uint32_t new_owner = static_cast<uint32_t>(plan.closed_owners.size() + 1);
        const uint32_t new_method = 0xfffffff0u;
        auto& second = plan.closed_owners[new_owner];
        second = owner;
        second.identity.at(1) = static_cast<uint64_t>(Kind::String) << 32;
        check(second.identity != owner.identity);
        second.initializer = new_method;
        auto& other_init = plan.methods[new_method];
        other_init = init;
        other_init.owner_instance = new_owner;
        field.owner_instance = new_owner;
        negative(module, plan, init, code->il);
        verify(module, plan, other_init);
        field = saved;
        const auto original_init = owner.initializer;
        owner.initializer = new_method;
        negative(module, plan, init, 0);
        owner.initializer = original_init;

        // Readonly storage supports a load through its address, never a
        // store through that address, even from the declaring initializer.
        auto fn = entry;
        auto method = *entry.method;
        method.max_stack = 2;
        fn.method = &method;
        fn.code = {instruction(0, 0x7f, item.first), instruction(5, 0x4a), instruction(6, 0x2a)};
        verify(module, plan, fn);
        fn.code = {instruction(0, 0x7f, item.first), instruction(5, 0x17), instruction(6, 0x54),
                   instruction(7, 0x16), instruction(8, 0x2a)};
        negative(module, plan, fn, 6);
        fn.code = {instruction(0, 0x17), instruction(1, 0x80, item.first),
                   instruction(6, 0x16), instruction(7, 0x2a)};
        negative(module, plan, fn, 1);
        return;
    }
    check(false);
}

void generic_statics(const char* path) {
    const auto image = read_image(path);
    const Module module(image);
    size_t entries = 0;
    bool readonly_checked = false;
    for (const auto& method : image.methods) {
        if (method.type != "StaticCases" || (method.flags & 0x17) != 0x16) {
            continue;
        }
        const auto plan = compile(image, method);
        ++entries;
        if (method.name == "RecText") {
            // Closed fields and specialized calls have independent key spaces.
            // An unrelated call at the same synthetic key cannot change a field load.
            auto overlap = plan;
            bool exercised = false;
            for (const auto& item : plan.methods) {
                for (const auto& ins : item.second.code) {
                    if (ins.op != 0x7e || (ins.operand >> 24) != 0xff) continue;
                    overlap.calls.emplace(ins.operand, Call{});
                    verify(module, overlap, item.second);
                    exercised = true;
                }
            }
            check(exercised);
        }
        if (method.name == "RecWord") {
            readonly_static_cases(module, plan);
            readonly_checked = true;
        }
    }
    check(entries >= 19 && readonly_checked);
    std::cout << entries << " closed static field entries checked\n";
}

// Both targets have the same declaring type, arity, calling convention and
// projected I32 signature. The raw MethodDef return types still differ.
void callback_results(const Module& module, const Plan& plan) {
    const auto& fn = plan.methods.at(plan.entry);
    std::map<std::string_view, uint32_t> targets;
    for (const auto& ins : fn.code) {
        if (ins.op != 0xfe06) continue;
        const auto& target = plan.calls.at(ins.operand);
        const auto& name = module.image.methods.at((target.method & 0xffffffu) - 1).name;
        if (name == "Match" || name == "Convert") targets.emplace(name, ins.operand);
    }
    check(targets.size() == 2);
    for (const auto& entry : targets) {
        auto bad = fn;
        const auto load = std::find_if(bad.code.begin(), bad.code.end(), [&](const Instruction& ins) {
            return ins.op == 0xfe06 && ins.operand == entry.second;
        });
        check(load != bad.code.end() && load + 1 != bad.code.end() && (load + 1)->op == 0x73);
        load->operand = targets.at(entry.first == "Match" ? "Convert" : "Match");
        negative(module, plan, bad, (load + 1)->il);
    }
}

// Keep the original call tokens, including the TypeRefs used to identify
// exception and attribute types. Mutate the verified IL or one binding only.
void builtin_cases(const Module& module, const Plan& plan, std::set<Builtin>& checked,
                   std::set<Builtin>& handles) {
    for (const auto& item : plan.methods) {
        auto fn = item.second;
        std::set<uint32_t> checked_machines;
        std::set<uint32_t> checked_details;
        for (auto& ins : fn.code) {
            if (ins.op == 0xd0 && plan.literal_types.count(ins.operand) &&
                std::count_if(fn.code.begin(), fn.code.end(), [&](const Instruction& i) {
                    return i.op == 0xd0 && i.operand == ins.operand;
                }) == 1) {
                auto altered = plan;
                altered.literal_types.erase(ins.operand);
                negative(module, altered, fn, ins.il);
                altered = plan;
                auto& identity = altered.literal_type_names.at(ins.operand);
                std::get<0>(identity).push_back('_');
                negative(module, altered, fn, ins.il);
                std::get<0>(identity).pop_back();
                std::get<1>(identity) = !std::get<1>(identity);
                negative(module, altered, fn, ins.il);
                std::get<1>(identity) = !std::get<1>(identity);
                std::get<2>(identity) = !std::get<2>(identity);
                negative(module, altered, fn, ins.il);
                // Isolate the token in case the same type also occurs in box or unbox.any.
                altered = plan;
                altered.types.at(ins.operand) = {Kind::NullableInt};
                auto probe = fn;
                probe.handlers.clear();
                probe.code = {instruction(0, 0xd0, ins.operand), instruction(5, 0x26),
                              instruction(6, 0x16), instruction(7, 0x2a)};
                negative(module, altered, probe, 0);
            }
            // Removing one prepared signature may affect multiple loads.
            // Isolate a unique occurrence so the failing IL is unambiguous.
            if (ins.op == 0xd0 && plan.delegate_signatures.count(ins.operand) &&
                std::count_if(fn.code.begin(), fn.code.end(), [&](const Instruction& i) {
                    return i.op == 0xd0 && i.operand == ins.operand;
                }) == 1) {
                auto bad = plan;
                bad.delegate_signatures.erase(ins.operand);
                negative(module, bad, fn, ins.il);
            }
            if (ins.op == 0x7c && plan.calls.count(ins.operand) &&
                plan.calls.at(ins.operand).builtin == Builtin::ValueTupleField) {
                // Even a writable Rest projection cannot initialize the entire containing slot.
                const auto& field = plan.calls.at(ins.operand);
                auto bad = plan;
                bad.types[1] = field.signature.result;
                auto probe = fn;
                auto method = *fn.method;
                method.init_locals = true;
                method.max_stack = 1;
                probe.method = &method;
                probe.handlers.clear();
                probe.locals = {field.owner};
                probe.signature = {{Kind::I32}, {}, false};
                probe.code = {instruction(0, 0x12), instruction(2, 0x7c, ins.operand),
                              instruction(7, 0xfe15, 1), instruction(13, 0x16), instruction(14, 0x2a)};
                negative(module, bad, probe, 7);
            }
            // Altering a shared field token also changes any earlier ldflda
            // or stfld. Check the first access, not just the first read.
            if (ins.op >= 0x7b && ins.op <= 0x7d && (ins.operand >> 24) == 4 &&
                plan.calls.count(ins.operand) && plan.calls.at(ins.operand).builtin == Builtin::AsyncField) {
                if (checked.insert(Builtin::AsyncField).second) {
                    auto altered = plan;
                    altered.calls.at(ins.operand).id ^= 1;
                    negative(module, altered, fn, ins.il);
                }
                continue;
            }
            if (ins.op >= 0x7b && ins.op <= 0x7f && (ins.operand >> 24) == 0x0a &&
                plan.calls.count(ins.operand)) {
                const auto field = plan.calls.at(ins.operand).builtin;
                if ((field == Builtin::DateField || field == Builtin::TimeField ||
                     field == Builtin::GuidField) && ins.op == 0x7f) {
                    auto bad = plan;
                    bad.types[1] = plan.calls.at(ins.operand).signature.result;
                    auto probe = fn;
                    probe.handlers.clear();
                    probe.code = {instruction(0, 0x7f, ins.operand), instruction(5, 0xfe15, 1),
                                  instruction(11, 0x16), instruction(12, 0x2a)};
                    negative(module, bad, probe, 5);
                }
                if (checked.insert(field).second) {
                    auto bad = plan;
                    bad.calls.at(ins.operand).id ^= 1;
                    negative(module, bad, fn, ins.il);
                }
                continue;
            }
            if (ins.op != 0x28 && ins.op != 0x6f && ins.op != 0x73) continue;
            const auto& call = plan.calls.at(ins.operand);
            const auto op = call.builtin;
            const bool member_name = op == Builtin::ExceptionExtra &&
                call.id == static_cast<uint32_t>(ExceptionOp::MethodName);
            if ((op == Builtin::FieldDetails || op == Builtin::TypeProperty || member_name) &&
                checked_details.insert(ins.operand).second) {
                auto bad = plan;
                bad.calls.at(ins.operand).owner = {Kind::Object};
                negative(module, bad, fn, ins.il);
                bad = plan;
                auto& args = bad.calls.at(ins.operand).signature.parameters;
                if (args.empty()) args.push_back({Kind::Object});
                else args.clear();
                negative(module, bad, fn, ins.il);

                // An ordinary object local carries no reflection identity.
                auto probe = fn;
                auto method = *fn.method;
                method.init_locals = true;
                method.max_stack = 2;
                probe.method = &method;
                probe.handlers.clear();
                probe.locals = {{Kind::Object}};
                probe.signature = {{Kind::I32}, {}, false};
                probe.code = {instruction(0, 0x06)};
                // The wrong Object occupies argument zero for a static Type
                // operation, or the receiver for an instance getter.
                if (call.signature.parameters.size() + call.signature.instance > 1) {
                    probe.code.push_back(instruction(1, 0x14));
                }
                probe.code.push_back(instruction(2, ins.op, ins.operand));
                probe.code.push_back(instruction(7, 0x26));
                probe.code.push_back(instruction(8, 0x16));
                probe.code.push_back(instruction(9, 0x2a));
                negative(module, plan, probe, 2);
                if (member_name && ins.op == 0x6f) {
                    probe.locals = {{Kind::RuntimeType}};
                    verify(module, plan, probe);
                    probe.code.at(1).op = 0x28;
                    negative(module, plan, probe, 2); // No direct call to a shared abstract getter.
                }
            }
            if (op == Builtin::AsyncOperation && (call.id == static_cast<uint32_t>(AsyncOp::Start) ||
                call.id == static_cast<uint32_t>(AsyncOp::AwaitUnsafeOnCompleted))) {
                const auto machine = call.signature.parameters.back().token;
                if (checked_machines.insert(machine).second) {
                    auto altered = plan;
                    altered.async_targets.erase(machine);
                    negative(module, altered, fn, ins.il);
                    altered = plan;
                    altered.calls.at(ins.operand).owner.token ^= 1;
                    negative(module, altered, fn, ins.il); // Task and Task<int> builders cannot be interchanged.
                    if (call.id == static_cast<uint32_t>(AsyncOp::AwaitUnsafeOnCompleted)) {
                        altered = plan;
                        auto& awaiter = altered.calls.at(ins.operand).signature.parameters.front();
                        awaiter = {Kind::TaskAwaiterAddress, awaiter.token == 1 ? 2u : 1u};
                        negative(module, altered, fn, ins.il);
                    }
                }
                auto invalid = fn;
                invalid.code.at(static_cast<size_t>(&ins - fn.code.data())).op = 0x6f;
                negative(module, plan, invalid, ins.il);
                if (call.id == static_cast<uint32_t>(AsyncOp::Start)) {
                    // Both addresses have the correct type but refer to different machines.
                    const auto builder = std::find_if(plan.calls.begin(), plan.calls.end(), [&](const auto& member) {
                        return member.second.builtin == Builtin::AsyncField &&
                               member.second.owner == Type{Kind::AsyncMachine, machine} &&
                               member.second.id == static_cast<uint32_t>(AsyncField::Builder);
                    });
                    check(builder != plan.calls.end());
                    auto method = *fn.method;
                    method.init_locals = true;
                    method.max_stack = 2;
                    invalid.method = &method;
                    invalid.handlers.clear();
                    invalid.locals.assign(2, Type{Kind::AsyncMachine, machine});
                    invalid.code = {instruction(0, 0x12), instruction(2, 0x7c, builder->first),
                                    instruction(7, 0x12, 1), instruction(9, 0x28, ins.operand),
                                    instruction(14, 0x14), instruction(15, 0x2a)};
                    negative(module, plan, invalid, 9);
                }
            }
            if (op == Builtin::Binary && call.signature.result == Type{Kind::ByteAddress}) {
                auto probe = fn;
                auto method = *fn.method;
                method.init_locals = true;
                method.max_stack = 2;
                probe.method = &method;
                probe.handlers.clear();
                // Span.Item receives an address and index. Static MemoryMarshal
                // calls receive the array or span value directly and have no owner.
                const bool instance = call.signature.instance;
                check(call.signature.parameters.size() == 1);
                const auto source = instance ? call.owner : call.signature.parameters.front();
                check(source == Type{Kind::ByteSpan} || source == Type{Kind::ReadOnlyByteSpan} ||
                      (!instance && source == Type{Kind::ByteArray}));
                probe.locals = {source};
                probe.signature = {{Kind::I32}, {}, false};
                probe.code.clear();
                if (instance) {
                    probe.code.push_back(instruction(0, 0x12));
                    probe.code.push_back(instruction(2, 0x16));
                } else {
                    probe.code.push_back(instruction(0, 0x06));
                }
                const uint32_t call_il = instance ? 3 : 1;
                probe.code.push_back(instruction(call_il, 0x28, ins.operand));
                probe.code.push_back(instruction(call_il + 5, 0x47));
                probe.code.push_back(instruction(call_il + 6, 0x2a));
                verify(module, plan, probe);
                probe.code[probe.code.size() - 2].op = 0x16;
                probe.code.back().op = 0x52;
                probe.code.push_back(instruction(call_il + 7, 0x16));
                probe.code.push_back(instruction(call_il + 8, 0x2a));
                if (source.kind == Kind::ReadOnlyByteSpan) negative(module, plan, probe, call_il + 6, 5);
                else verify(module, plan, probe);
            }
            if (op == Builtin::TaskSpan && call.id == static_cast<uint32_t>(TaskSpanOp::Item)) {
                // Reuse the actual Item MemberRef. Its element is readable but not writable.
                auto probe = fn;
                auto method = *fn.method;
                method.init_locals = true;
                method.max_stack = 2;
                probe.method = &method;
                probe.handlers.clear();
                probe.locals = {call.owner};
                probe.signature = {{Kind::I32}, {}, false};
                probe.code = {instruction(0, 0x12), instruction(2, 0x16), instruction(3, 0x28, ins.operand),
                              instruction(8, 0x50), instruction(9, 0x26), instruction(10, 0x16), instruction(11, 0x2a)};
                verify(module, plan, probe);
                probe.code[3] = instruction(8, 0x14);
                probe.code[4] = instruction(9, 0x51);
                negative(module, plan, probe, 9, 5);
            }
            if (op == Builtin::TraceDispatch && call.id == static_cast<uint32_t>(ExceptionOp::TraceAdd)) {
                // The plan is keyed by the MemberRef; invalidate only its first use.
                const auto earlier = std::find_if(fn.code.data(), &ins, [&](const Instruction& prior) {
                    return (prior.op == 0x28 || prior.op == 0x6f) && prior.operand == ins.operand;
                });
                if (earlier == &ins) {
                    auto bad = plan;
                    bad.overrides.erase(ins.operand);
                    negative(module, bad, fn, ins.il);
                }
            }
            if (op == Builtin::TraceListenerCtor || op == Builtin::CustomConstantCtor) {
                auto probe = fn;
                probe.code.at(static_cast<size_t>(&ins - fn.code.data())).op = 0x73;
                negative(module, plan, probe, ins.il);
            }
            if (op == Builtin::DelegateFamily) {
                auto probe = fn;
                probe.code.at(static_cast<size_t>(&ins - fn.code.data())).op = 0x28;
                negative(module, plan, probe, ins.il, 5);
            }
            if (op == Builtin::Dynamic && call.id == DynamicObjects::cache_target) {
                auto probe = fn;
                probe.code.at(static_cast<size_t>(&ins - fn.code.data())).op = 0x6f;
                negative(module, plan, probe, ins.il);
            }
            if (op == Builtin::Observer && !checked.count(op)) {
                auto altered = plan;
                altered.overrides.erase(ins.operand);
                negative(module, altered, fn, ins.il);
                auto probe = fn;
                probe.code.at(static_cast<size_t>(&ins - fn.code.data())).op = 0x28;
                negative(module, plan, probe, ins.il);
            }
            if (op == Builtin::None && ins.op == 0x28 && (call.method >> 24) == 6 &&
                module.image.methods.at((call.method & 0xffffffu) - 1).calling_convention == 5) {
                // Both empty MethodDef calls and MemberRef sites carry an exact
                // fixed-parameter boundary. No optional argument is an ldarg slot.
                auto altered = plan;
                altered.calls.at(ins.operand).id ^= 1;
                negative(module, altered, fn, ins.il);
                auto probe = plan.methods.at(call.method);
                probe.handlers.clear();
                probe.code = {instruction(0, 0x0e, call.id), instruction(2, 0x2a)};
                negative(module, plan, probe, 0);
                if (call.id < call.signature.parameters.size()) {
                    altered = plan;
                    altered.calls.at(ins.operand).signature.parameters.back() = {Kind::I64};
                    negative(module, altered, fn, ins.il);
                }
            }
            // A snapshot of loaded assemblies permits indexed reads only.
            if (op == Builtin::AssemblyContext && call.signature.result.kind == Kind::AssemblyContext &&
                runtime_type(module, call.signature.result.token & 0xffffffu, "Assembly", "System.Reflection")) {
                auto probe = fn;
                auto method = *fn.method;
                method.init_locals = true;
                method.max_stack = 3;
                probe.method = &method;
                probe.handlers.clear();
                probe.locals = {{Kind::AssemblyArray, call.signature.result.token}};
                probe.signature = {{Kind::I32}, {}, false};
                probe.code = {instruction(0, 0x06), instruction(1, 0x16), instruction(2, 0x9a),
                              instruction(3, 0x26), instruction(4, 0x16), instruction(5, 0x2a)};
                verify(module, plan, probe);
                probe.code[2].op = 0x14;
                probe.code[3].op = 0xa2;
                negative(module, plan, probe, 3, 5);
            }
            if (op == Builtin::StringExtra && call.signature.result == Type{Kind::CharAddress}) {
                auto probe = fn;
                auto method = *fn.method;
                method.max_stack = 2;
                probe.method = &method;
                probe.handlers.clear();
                probe.locals.clear();
                probe.signature = {{Kind::I32}, {{Kind::String}}, false};
                probe.code = {instruction(0, 0x02), instruction(1, 0x6f, ins.operand), instruction(6, 0x17),
                              instruction(7, 0x53), instruction(8, 0x16), instruction(9, 0x2a)};
                negative(module, plan, probe, 7); // GetPinnableReference cannot mutate a String.
            }
            if (op == Builtin::TupleDeconstruct && fn.method->name == "DeconstructArray") {
                auto bad = fn;
                const auto output = std::find_if(bad.code.begin(), bad.code.end(),
                    [](const Instruction& i) { return i.op == 0x8f; });
                check(output != bad.code.end());
                output->read_only = true;
                negative(module, plan, bad, ins.il, 5);
            }
            // Nested tuples and type handles need a second check, distinct
            // from the simpler overloads of each builtin in this assembly.
            if (!handles.count(op)) {
                const auto& args = call.signature.parameters;
                const bool rest = call.owner == Type{Kind::Tuple, 8};
                const bool consumes = (rest && op == Builtin::TupleCtor) ||
                    ((op == Builtin::AttributeCtor || op == Builtin::ArrayExtension) &&
                     !args.empty() && args.front().kind == Kind::RuntimeType);
                const bool produces = (rest && op == Builtin::TupleItem && call.id == 7) ||
                    (op == Builtin::AttributeGet && call.signature.result.kind == Kind::RuntimeType);
                if (consumes || produces) {
                    auto bad = plan;
                    auto& sig = bad.calls.at(ins.operand).signature;
                    Type& slot = produces ? sig.result : rest ? sig.parameters.back() : sig.parameters.front();
                    check(slot == (rest ? Type{Kind::Tuple, 1} : Type{Kind::RuntimeType}));
                    slot = rest ? Type{Kind::Tuple, 2} : Type{Kind::Object};
                    negative(module, bad, fn, ins.il);
                    handles.insert(op);
                }
            }
            if (checked.count(op)) continue;
            const auto original = ins;
            switch (op) {
            case Builtin::ObjectEquals:
            case Builtin::DelegateHashCode:
                ins.op = 0x28;
                negative(module, plan, fn, ins.il, 5);
                break;
            case Builtin::ObjectMemberwiseClone: {
                // The call remains in the correct class but loses its typed
                // receiver. A bare System.Object cannot exercise protected access.
                auto bad = fn;
                bad.signature.parameters = {{Kind::Object}};
                bad.code = {instruction(0, 0x03, 1), instruction(1, 0x28, ins.operand),
                            instruction(6, 0x2a)};
                negative(module, plan, bad, 1);
                bad = plan.methods.at(plan.entry);
                bad.signature.parameters = {{Kind::Object, fn.owner}};
                bad.code = {instruction(0, 0x02), instruction(1, 0x28, ins.operand),
                            instruction(6, 0x26), instruction(7, 0x16), instruction(8, 0x2a)};
                negative(module, plan, bad, 1);
                break;
            }
            case Builtin::ObjectCtor:
                if (ins.op != 0x73) continue;
                [[fallthrough]];
            case Builtin::StringRepeatCtor:
            case Builtin::TupleCtor:
            case Builtin::AttributeCtor:
                ins.op = 0x28;
                negative(module, plan, fn, ins.il);
                break;
            case Builtin::ExceptionCtor: {
                if (call.signature.parameters.size() != 2) continue;
                auto bad = plan;
                bad.calls.at(ins.operand).signature.parameters[1] = {Kind::Object};
                negative(module, bad, fn, ins.il);
                break;
            }
            case Builtin::ExceptionMessage:
            case Builtin::ObjectGetType:
            case Builtin::ExceptionInner:
            case Builtin::ExceptionBase:
            case Builtin::ExceptionHResult:
            case Builtin::TypedReferenceToObject:
            case Builtin::TypedReferenceGetTargetType:
            case Builtin::TypeGetTypeFromHandle:
            case Builtin::TypedReferenceTargetTypeToken:
            case Builtin::DelegateArraySpan:
            case Builtin::DelegateCombineSpan:
            case Builtin::StringToStringProvider:
            case Builtin::StringFormatProviderObjects: {
                auto bad = plan;
                bad.calls.at(ins.operand).signature.result = {};
                const auto index = static_cast<size_t>(&ins - fn.code.data());
                if (op == Builtin::TypeGetTypeFromHandle && index &&
                    fn.code[index - 1].op == 0xd0 &&
                    std::count_if(fn.code.begin(), fn.code.end(), [&](const Instruction& candidate) {
                        return candidate.op == ins.op && candidate.operand == ins.operand;
                    }) > 1) {
                    // The same GetTypeFromHandle MemberRef may occur on both sides of a
                    // conditional. Isolate one ldtoken/call pair so traversal order is immaterial.
                    auto probe = fn;
                    probe.handlers.clear();
                    probe.code = {instruction(0, 0xd0, fn.code[index - 1].operand),
                                  instruction(5, ins.op, ins.operand), instruction(10, 0x26),
                                  instruction(11, 0x16), instruction(12, 0x2a)};
                    negative(module, bad, probe, 5);
                } else {
                    negative(module, bad, fn, ins.il);
                }
                break;
            }
            case Builtin::TypedReferenceEquals:
            case Builtin::TypedReferenceHashCode: {
                // An object callvirt or a mismatched metadata owner must never
                // dispatch through a TypedReference stack address.
                auto bad = plan;
                bad.calls.at(ins.operand).owner = {Kind::Object};
                negative(module, bad, fn, ins.il);
                ins.op = 0x6f;
                negative(module, plan, fn, ins.il);
                break;
            }
            case Builtin::TypedReferenceSet: {
                auto bad = plan;
                bad.calls.at(ins.operand).signature.parameters[1] = {Kind::String};
                negative(module, bad, fn, ins.il);
                break;
            }
            case Builtin::RuntimeHelper: {
                auto bad = plan;
                bad.calls.at(ins.operand).id ^= 1;
                // For a short FieldRVA the ldtoken itself checks the immediately
                // following InitializeArray binding before the call is reached.
                const auto index = static_cast<size_t>(&ins - fn.code.data());
                const auto& previous = fn.code.at(index ? index - 1 : index);
                const bool short_data = previous.op == 0xd0 && plan.byte_data.count(previous.operand) &&
                                        !plan.data.count(previous.operand);
                negative(module, bad, fn, short_data ? previous.il : ins.il);
                break;
            }
            case Builtin::VectorOp:
            case Builtin::Command:
            case Builtin::TupleCreate:
            case Builtin::TupleDeconstruct:
            case Builtin::ValueBaseConstructor:
            case Builtin::FieldRawConstant:
            case Builtin::FieldDetails:
            case Builtin::TextCodec:
            case Builtin::Atomic:
            case Builtin::MathScalar:
            case Builtin::MemoryManager:
            case Builtin::Observer:
            case Builtin::Decimal:
            case Builtin::DelegateSerialize:
            case Builtin::TimeValue:
            case Builtin::DelegateFamily:
            case Builtin::DelegateBaseCtor:
            case Builtin::ConvertValue:
            case Builtin::StringList:
            case Builtin::TaskValue:
            case Builtin::AsyncOperation:
            case Builtin::AsyncSourceCtor:
            case Builtin::UriBuilderCtor:
            case Builtin::LinqArray:
            case Builtin::TaskValueCtor:
            case Builtin::IntList:
            case Builtin::UriCtor:
            case Builtin::IPAddressCtor:
            case Builtin::GuidValue:
            case Builtin::TypeProperty:
            case Builtin::Uri:
            case Builtin::CustomConstantCtor:
            case Builtin::TraceListenerCtor:
            case Builtin::TraceDispatch:
            case Builtin::DateValue:
            case Builtin::TaskSpan:
            case Builtin::CustomConstantValue:
            case Builtin::AppDomainCtor:
            case Builtin::StrongBox:
            case Builtin::StrongBoxCtor:
            case Builtin::StringCreateSpan:
            case Builtin::BooleanList:
            case Builtin::AttributeEquals:
            case Builtin::AttributeHash:
            case Builtin::EventArgsCtor:
            case Builtin::ComponentEventCtor:
            case Builtin::ComponentEvent:
            case Builtin::VarArgs:
            case Builtin::LateBinding:
            case Builtin::Composite:
            case Builtin::SpanSplit:
            case Builtin::ReferenceSpan:
            case Builtin::IoRecord:
            case Builtin::PathValue:
            case Builtin::StringJoin:
            case Builtin::AttributeSet:
            case Builtin::BitConverter:
            case Builtin::StringComparer:
            case Builtin::Buffer:
            case Builtin::ArrayView:
            case Builtin::TupleObject:
            case Builtin::TextEnumerator:
            case Builtin::DelegateMethod:
            case Builtin::DelegateCreate:
            case Builtin::MemoryView:
            case Builtin::ArrayCallback:
            case Builtin::DynamicInvoke:
            case Builtin::Dynamic:
            case Builtin::DynamicCtor:
            case Builtin::DelegateAsync:
            case Builtin::DelegateEnumerate:
            case Builtin::DelegateEnumerator:
            case Builtin::Nullable:
            case Builtin::CharSpan:
            case Builtin::CharInstance:
            case Builtin::NativeDivRem:
            case Builtin::Interpolated:
            case Builtin::StringExtra:
            case Builtin::StringExtraCtor:
            case Builtin::AssemblyContextCtor:
            case Builtin::AssemblyContext:
            case Builtin::EnumOperation:
            case Builtin::ExceptionEventCtor:
            case Builtin::ThrowHelper:
            case Builtin::MakeTypedReference:
            case Builtin::TypeGetField:
            case Builtin::Builder:
            case Builtin::Rune:
            case Builtin::Segment:
            case Builtin::AppDomain:
            case Builtin::ValueTuple:
            case Builtin::Binary:
            case Builtin::NativeBigMul:
            case Builtin::NativeTryFormat:
            case Builtin::StringToCharSpan:
            case Builtin::ExceptionExtra:
            case Builtin::GCCollect:
            case Builtin::GCMaxGeneration:
            case Builtin::GCGetGeneration:
            case Builtin::GCCollectionCount:
            case Builtin::GCSuppressFinalize:
            case Builtin::GCReRegisterForFinalize:
            case Builtin::GCWaitForPendingFinalizers:
            case Builtin::GCKeepAlive:
            case Builtin::ObjectFinalize:
            case Builtin::StringConcatObjects:
            case Builtin::StringFormatObjects:
            case Builtin::AttributeGet:
            case Builtin::ArrayExtension:
            case Builtin::SpanOperation:
            case Builtin::Char: {
                auto bad = plan;
                bad.calls.at(ins.operand).id ^= 1;
                negative(module, bad, fn, ins.il);
                break;
            }
            case Builtin::TupleItem: {
                auto bad = plan;
                bad.calls.at(ins.operand).id = call.owner.token;
                negative(module, bad, fn, ins.il);
                break;
            }
            case Builtin::NativeIntegerCtor:
            case Builtin::NativeTryParse: {
                const bool ctor = op == Builtin::NativeIntegerCtor;
                if (ctor ? call.signature.parameters.front().kind != Kind::I32 :
                           call.signature.parameters.size() != 2) continue;
                auto bad = fn;
                auto method = *fn.method;
                method.max_stack = 4;
                bad.method = &method;
                bad.handlers.clear();
                bad.signature.parameters = {{Kind::Array}};
                auto copy = plan;
                copy.types[1] = {Kind::I32};
                // ldelema produces an interior address, never a frame slot.
                // Test both writable and readonly addresses. On 32-bit targets
                // the operand has the same ByRef kind as a real native slot.
                bad.code = {instruction(0, 0x02), instruction(1, 0x16), instruction(2, 0x8f, 1)};
                if (ctor) {
                    bad.code.push_back(instruction(7, 0x17));
                } else {
                    bad.code.insert(bad.code.begin(), instruction(0, 0x14));
                    for (size_t i = 1; i < bad.code.size(); ++i) ++bad.code[i].il;
                }
                bad.code.push_back(instruction(8, 0x28, ins.operand));
                if (ctor) bad.code.push_back(instruction(13, 0x16));
                bad.code.push_back(instruction(ctor ? 14 : 13, 0x2a));
                negative(module, copy, bad, 8);
                bad.code[ctor ? 2 : 3].read_only = true;
                negative(module, copy, bad, 8);
                break;
            }
            case Builtin::NativeInteger: {
                if (!call.signature.instance || !call.signature.parameters.empty()) continue;
                // Keep a bad local declaration separate from the bad receiver.
                // The latter must still fail at the call, after loading a value
                // where the instance method expects an address.
                if (fn.method->local_signature) {
                    auto extra = fn;
                    extra.locals.push_back(call.owner);
                    negative(module, plan, extra, 0);
                }
                auto bad = fn;
                bad.code = {instruction(0, sizeof(void*) == 4 ? 0x16 : 0x21),
                            instruction(9, 0x28, ins.operand), instruction(14, 0x2a)};
                negative(module, plan, bad, 9);
                break;
            }
            default: continue;
            }
            checked.insert(op);
            ins = original;
        }
    }
}

// The local exception optimization must reject any constructor that changes
// the forwarded arguments, even when an intermediate constructor was valid.
void reject_bad_forwarding(const Image& image) {
    const auto entry = std::find_if(image.methods.begin(), image.methods.end(), [](const auto& method) {
        return method.type == "LocalExceptionCases" && method.name == "Forward";
    });
    check(entry != image.methods.end());
    size_t rejected = 0;
    for (const auto& method : image.methods) {
        if ((method.type != "LocalFailure" && method.type != "LocalChild") ||
            method.name != ".ctor" || method.parameter_count != 2) continue;
        const auto base = method.il_offset;
        check(method.il_size == 9 && image.bytes.at(base + 2) == 0x04);
        for (const uint8_t opcode : {uint8_t{0x14}, uint8_t{0x03}}) {
            auto altered = image;
            altered.bytes.at(base + 2) = opcode; // ldnull or ldarg.1 in place of ldarg.2
            try {
                (void)compile(altered, altered.methods.at((entry->token & 0xffffffu) - 1));
            } catch (const novaclr::ir::Error& error) {
                check(error.status == 5);
                ++rejected;
                continue;
            }
            throw std::runtime_error("constructor changed its forwarded argument");
        }
    }
    check(rejected == 4);
}

// Alternative signature probes must leave the next candidate at the same byte.
// Use the real Uri(string, UriKind) signature, including its coded TypeRef.
void verify_overload_cursor(const Module& module) {
    const auto& tables = module.tables;
    for (uint32_t row = 1; row <= tables.count(10); ++row) {
        if (tables.string(tables.get(10, row, 1)) != ".ctor") continue;
        Shape shape(module, tables.blob(tables.get(10, row, 2)));
        auto expected = shape;
        if (!expected.take({0x20, 2, 1, 14, 0x11}) || !expected.runtime("UriKind") || !expected.end()) continue;
        const auto size = shape.remaining();
        check(!shape.take({0x20, 3, 1, 0x12}) && shape.remaining() == size);
        check(shape.take({0x20, 2, 1, 14, 0x11}));
        const auto encoded = shape.remaining();
        uint32_t token = 0;
        check(!shape.runtime("Object", "System", &token) && token == 0 && shape.remaining() == encoded);
        check(shape.runtime("UriKind", "System", &token) && token != 0 && shape.end());
        return;
    }
    throw std::runtime_error("missing UriKind reference signature");
}

// The JIT and interpreter may give Int64 and UInt64 the same stack type.
// A call site with changed signedness must still be rejected before execution.
void indirect_signedness(const Module& module, const Plan& plan) {
    auto fn = plan.methods.at(plan.entry);
    std::vector<size_t> sites;
    for (size_t i = 0; i < fn.code.size(); ++i) {
        if (fn.code[i].op == 0x29) sites.push_back(i);
    }
    check(sites.size() == 2);
    auto& first = fn.code[sites[0]];
    const auto& second = fn.code[sites[1]];
    check(first.operand != second.operand);
    const auto& left = plan.calls.at(first.operand).signature;
    const auto& right = plan.calls.at(second.operand).signature;
    check(left.result == right.result && left.parameters == right.parameters);
    first.operand = second.operand;
    negative(module, plan, fn, first.il);
}

size_t external_cases(const Module& module, const Plan& plan) {
    size_t swaps = 0;
    if (plan.external.empty()) return 0;
    for (const auto& item : plan.methods) {
        const auto& fn = item.second;
        std::set<uint32_t> seen;
        for (const auto& ins : fn.code) {
            if (ins.op != 0x28 || !plan.external.count(ins.operand) ||
                !seen.insert(ins.operand).second) continue;
            auto altered = plan;
            altered.dependencies.reset();
            negative(module, altered, fn, ins.il);
            altered = plan;
            altered.external.at(ins.operand).reset();
            negative(module, altered, fn, ins.il);
            for (const auto& other : plan.external) {
                if (other.first == ins.operand ||
                    plan.calls.at(other.first).signature.parameters.size() !=
                    plan.calls.at(ins.operand).signature.parameters.size()) continue;
                altered.external.at(ins.operand) = other.second;
                negative(module, altered, fn, ins.il);
                ++swaps;
                break;
            }
            break; // Mutate the first external instruction in each method.
        }
    }
    return swaps;
}

void priority_assembly(const char* path, int count, char** paths) {
    const auto image = read_image(path);
    std::vector<novaclr::metadata::Image> loaded;
    for (int i = 0; i < count; ++i) loaded.push_back(read_image(paths[i]));
    std::vector<const novaclr::metadata::Image*> images;
    if (count) images.push_back(&image);
    for (const auto& dependency : loaded) images.push_back(&dependency);
    ModuleIndex index;
    reject_bad_forwarding(image);
    const Module module(image);
    verify_overload_cursor(module);
    if (auto selector = index.managed(images)) {
        // A corrupt MemberRef cannot request legacy lookup. The source must
        // own the PE tables even when another image has the same token.
        for (const auto* owner : {&image, images.back()}) {
            try {
                selector->bind(*owner, module.pe, module.tables, owner == &image ? 0x0a000000u : 0x0a000001u);
                throw std::runtime_error("invalid managed source accepted");
            } catch (const novaclr::metadata::ParseError& error) {
                if (error.status != 3) throw;
            }
        }
    }
    size_t swaps = 0;
    size_t entries = 0;
    std::set<Builtin> checked;
    std::set<Builtin> handles;
    for (const auto& method : image.methods) {
        if ((method.flags & 0x17) != 0x16 || method.parameter_count != 1 || !method.supported) {
            continue;
        }
        try {
            const auto plan = index.compile(image, method, images);
            builtin_cases(module, plan, checked, handles);
            swaps += external_cases(module, plan);
            if (method.type == "IndirectValues32Cases" && method.name == "Signedness") {
                indirect_signedness(module, plan);
            }
            if (method.type == "ArrayCallbackCases" && method.name == "ForEachAndConvert") {
                callback_results(module, plan);
            }
        } catch (...) {
            std::cerr << method.type << "." << method.name << '\n';
            throw;
        }
        ++entries;
    }
    for (const auto op : {Builtin::ObjectCtor, Builtin::ObjectMemberwiseClone, Builtin::ObjectEquals,
                          Builtin::ExceptionCtor, Builtin::ExceptionMessage, Builtin::ExceptionInner,
                          Builtin::ExceptionBase, Builtin::ExceptionHResult, Builtin::TypedReferenceToObject,
                          Builtin::TypedReferenceGetTargetType, Builtin::TypedReferenceTargetTypeToken,
                          Builtin::TypedReferenceEquals, Builtin::TypedReferenceHashCode,
                          Builtin::TypeGetTypeFromHandle, Builtin::StringRepeatCtor, Builtin::StringToStringProvider,
                          Builtin::StringFormatProviderObjects, Builtin::TupleCtor, Builtin::TupleItem,
                          Builtin::DelegateHashCode, Builtin::DelegateArraySpan, Builtin::DelegateCombineSpan,
                          Builtin::AttributeCtor, Builtin::NativeInteger, Builtin::TypedReferenceSet,
                          Builtin::NativeIntegerCtor, Builtin::NativeTryParse, Builtin::ObjectGetType,
                          Builtin::TupleDeconstruct, Builtin::ThrowHelper,
                          Builtin::TupleCreate, Builtin::StringConcatObjects, Builtin::StringFormatObjects,
                          Builtin::AttributeGet, Builtin::ArrayExtension, Builtin::SpanOperation, Builtin::Char}) {
        check(checked.count(op) == 1);
    }
    check(handles.size() == 5);
    if (count >= 3) check(swaps >= 2);
    std::cout << swaps << " same-arity external substitutions rejected\n";
    std::cout << entries << " builtin entries, " << checked.size() << " mutated builtin kinds, "
              << handles.size() << " handle substitutions rejected\n";
}

#include "isa_cases.inc"

void run(const char* path) {
    const auto image = read_image(path);
    const Module module(image);
    size_t entries = 0;
    size_t mutations = 0;
    std::set<uint32_t> visited;
    for (const auto& method : image.methods) {
        if ((method.flags & 0x17) != 0x16 || method.type != "Language14" || method.parameter_count) {
            continue;
        }
        const auto plan = compile(image, method);
        if (method.name == "SpanInference") {
            isa_slot_cases(module, plan);
            closed_method_cases(module, plan);
        }
        for (const auto& row : plan.methods) {
            visited.insert(row.first);
        }
        mutations += perturb(module, plan);
        ++entries;
    }
    std::cout << entries << " entries, " << visited.size() << " reachable methods, "
              << mutations << " rejected mutations\n";
    check(entries == 17 && mutations == 13);
    std::cout << "cleanup, span, field address, virtual pointer checks OK\n";
    std::cout << "numeric, struct, filter and fault checks OK\n";
    std::cout << "stack pointers, blocks, typed references and indirect calls checked\n";
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2 || (argc > 7 && std::string_view(argv[1]) != "--priority")) {
        return 2;
    }
    try {
        if (argc == 3 && std::string_view(argv[1]) == "--isa") {
            isa_assembly(argv[2]);
            return 0;
        }
        if (argc >= 3 && std::string_view(argv[1]) == "--priority") {
            priority_assembly(argv[2], argc - 3, argv + 3);
            return 0;
        }
        if (argc == 3 && std::string_view(argv[1]) == "--statics") {
            generic_statics(argv[2]);
            return 0;
        }
        if (argc == 5 && std::string_view(argv[1]) == "--bindings") {
            rejected_pointers(argv[2]);
            static_delegates(argv[3]);
            generic_owners(argv[4]);
            return 0;
        }
        if (argc == 4 && std::string_view(argv[1]) == "--arrays") {
            array_and_pointer_assemblies(argv[2], argv[3]);
            return 0;
        }
        if (argc == 4 && std::string_view(argv[1]) == "--dispatch") {
            boxed_interfaces(argv[2]);
            constrained_interfaces(argv[3]);
            return 0;
        }
        if (argc == 5 && std::string_view(argv[1]) == "--references") {
            reference_assembly(argv[2]);
            constrained_faults(argv[3]);
            stack_assembly(argv[4]);
            return 0;
        }
        if (argc == 5 && std::string_view(argv[1]) == "--strings") {
            string_assembly(argv[2], argv[3], argv[4]);
            return 0;
        }
        if (argc == 4 || argc == 5) return 2;
        run(argv[1]);
        if (argc >= 3) {
            struct_assembly(argv[2]);
        }
        if (argc >= 6) {
            string_assembly(argv[3], argv[argc - 2], argv[argc - 1]);
        }
        if (argc == 7) {
            number_assembly(argv[4]);
        }
        return 0;
    } catch (const novaclr::ir::Error& error) {
        std::cerr << error.status << " " << std::hex << error.token << " " << error.il_offset
                  << " " << error.reason << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
