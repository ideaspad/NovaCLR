#include "bcl/net10/managed_services.h"
#include "bcl/net10/field_span.h"
#include "bcl/net10/inline_element.h"
#include "bcl/net10/read_view.h"
#include "bcl/net10/readonly_bytes.h"
#include "bcl/net10/span_return.h"
#include "bcl/net10/stack_span.h"
#include "bcl/net10/string_constructor.h"
#include "bcl/net10/type_queries.h"
#include "il/decode.h"
#include "ir/checked.h"
#include "loader/framework_input.h"
#include "prepare/write_analysis.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/object_ops.h"

#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using ir::Kind;
using ir::ManagedSite;
using loader::FrameworkInput;
using loader::FrameworkRole;
using types::MethodId;
using Id = std::uint32_t;

void check(bool valid, const char* detail) {
    if (!valid) {
        throw std::runtime_error(detail);
    }
}

std::vector<std::uint8_t> read(const char* path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    const auto length = static_cast<std::streamoff>(stream.tellg());
    check(length > 0 && length <= UINT32_MAX, "fixture size");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    stream.seekg(0);
    stream.read(reinterpret_cast<char*>(bytes.data()), length);
    check(stream.good(), "fixture read");
    return bytes;
}

Bytes bytes(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<Id>(data.size())};
}

// Bind real closed MethodSpecs from the pinned disassembly. This unit test
// supplies already checked call shapes and does not run the managed wrappers.
MethodId resolve(types::InstantiationTable& table, MethodId parent, Id offset) {
    const auto def = table.method(parent).definition;
    const auto body = table.scope().image(def.image).body(def.token);
    for (const auto& item : il::decode(body.il)) {
        if (item.il_offset == offset && item.code == il::Code::Call) {
            return table.bind_method(parent, item.operand);
        }
    }
    throw std::runtime_error("unexpected IL call site");
}

ManagedSite site(types::InstantiationTable& table, MethodId method, Service expected,
                 std::vector<ir::ValueType> parameters, ir::ValueType result, MethodId caller = 0) {
    const auto target = table.method(method).definition;
    const auto service = caller ? classify_service_at(table.scope(), table.method(caller).definition, target)
                                : classify_service(table.scope(), target);
    check(service == expected && supports_service(service), "incorrect service identity");
    ManagedSite call{};
    call.op = ir::ManagedOp::Call;
    call.count = static_cast<Id>(parameters.size());
    call.binding = {method, {}, result, parameters, static_cast<Id>(service)};
    call.result = result;
    return call;
}

template<class Action>
void reject(Action action, Error error) {
    try {
        action();
    } catch (const Failure& failure) {
        check(failure.code == error, failure.reason);
        return;
    }
    throw std::runtime_error("expected rejection");
}

void verify_unaligned(vm::ManagedHeap& heap, vm::ManagedValues& values, gc::ObjectRef refs) {
    auto& types = heap.instances();
    const auto move = types.entry({1, 0x06001eab});
    const auto byte = types.primitive(5);
    const ir::ValueType bytes_ref{Kind::ByRef, byte};
    const ir::ValueType i16{Kind::I32, types.primitive(6)};
    const auto read_i16 = site(types, resolve(types, move, 0x11a), Service::ReadUnaligned,
                               {bytes_ref}, i16, move);
    const auto write_i16 = site(types, resolve(types, move, 0x11f), Service::WriteUnaligned,
                                {bytes_ref, i16}, {}, move);
    const auto target = resolve(types, move, 0x3b);
    const ir::ValueType block{Kind::Value, types.method(target).arguments.at(0)};
    auto read_block = site(types, target, Service::ReadUnaligned, {bytes_ref}, block, move);
    read_block.destination = 1;
    const auto write_block = site(types, resolve(types, move, 0x40), Service::WriteUnaligned,
                                  {bytes_ref, block}, {}, move);
    const auto array = heap.allocate(types.szarray(byte), 33);
    const auto data = values.view(vm::ManagedAccess::elements(heap.heap(), array, 0, 33));
    const auto invoke = [&](const ManagedSite& call) { execute_service(call, values, heap, heap.layouts()); };
    values.set_address(0, data.advance(1));
    values.set_bits(1, 0xdeadf00d);
    invoke(write_i16);
    check(data.slice(1, 2).load_bits() == 0xf00d, "unaligned narrow write");
    invoke(read_i16);
    check(values.load_bits(0) == 0xfffff00d, "signed unaligned read");
    data.slice(15, 2).store_bits(0x1234);
    values.set_address(0, data.advance(1));
    invoke(read_block);
    data.slice(1, 2).store_bits(0);
    values.set_address(0, data.advance(17));
    invoke(write_block);
    check(data.slice(17, 2).load_bits() == 0xf00d && data.slice(31, 2).load_bits() == 0x1234,
          "Block16 must be copied by value");
    values.set_address(0, data.advance(18));
    reject([&] { invoke(write_block); }, Error::BadArgument);
    values.set_address(0, data.read_only());
    reject([&] { invoke(write_block); }, Error::Unsupported);
    values.set_address(0, vm::ManagedAccess::elements(heap.heap(), refs, 0, 4));
    reject([&] { invoke(read_i16); }, Error::Unsupported);
    reject([&] { invoke(write_block); }, Error::Unsupported);
}

void verify_comparison(vm::ManagedHeap& heap, vm::ManagedValues& values, gc::ObjectRef array) {
    auto& types = heap.instances();
    const auto expected = heap.type_id(array);
    const ir::ValueType boolean{Kind::I32, types.primitive(2)};
    ManagedSite projection{};
    projection.op = ir::ManagedOp::Call;
    projection.count = 1;
    projection.binding = {expected, {}, boolean, {{Kind::Ref, types.core_type("Array")}},
                          static_cast<Id>(Service::ArrayTypeMismatch)};
    projection.result = boolean;
    values.set_reference(0, array);
    execute_service(projection, values, heap, heap.layouts());
    check(values.load_bits(0) == 0, "identical array types");
    values.set_reference(0, heap.allocate(types.szarray(types.primitive(8)), 4));
    execute_service(projection, values, heap, heap.layouts());
    check(values.load_bits(0) == 1, "distinct array types");
    projection.binding.service = static_cast<Id>(Service::ArrayDifferentType);
    projection.binding.parameters.push_back(projection.binding.parameters.front());
    projection.count = 2;
    values.set_reference(0, array);
    values.set_reference(1, heap.allocate(expected, 0));
    execute_service(projection, values, heap, heap.layouts());
    check(values.load_bits(0) == 0, "array length is not part of type identity");
    values.set_reference(0, array);
    values.set_reference(1, heap.allocate(types.szarray(types.primitive(8)), 4));
    execute_service(projection, values, heap, heap.layouts());
    check(values.load_bits(0) == 1, "different element types");

    projection.count = 1;
    projection.binding.parameters.resize(1);
    projection.binding.service = static_cast<Id>(Service::ArrayRawView);
    projection.result = projection.binding.value = projection.binding.parameters.front();
    values.set_reference(0, {});
    execute_service(projection, values, heap, heap.layouts());
    check(!values.reference(0).address, "raw view must preserve null");
    projection.binding.service = static_cast<Id>(Service::ArrayLength);
    projection.result = projection.binding.value = {Kind::I32, types.primitive(9)};
    try {
        execute_service(projection, values, heap, heap.layouts());
        throw std::runtime_error("null array length did not fault");
    } catch (const vm::ObjectFault& failure) {
        check(failure.kind == vm::FaultKind::NullReference, "wrong array fault");
    }
}

void verify_byte_view(vm::ManagedHeap& heap, vm::ManagedValues& values) {
    auto& types = heap.instances();
    const auto factory = types.entry({1, 0x060009af});
    const auto move = resolve(types, factory, 0x30);
    const auto character = types.primitive(3);
    const auto as_bytes = site(types, resolve(types, move, 8), Service::ReinterpretByRef,
                               {{Kind::ByRef, character}}, {Kind::ByRef, types.primitive(5)}, move);
    const auto array = heap.allocate(types.szarray(character), 4);
    const auto original = values.view(vm::ManagedAccess::elements(heap.heap(), array, 1, 2));
    values.set_address(0, original.read_only());
    execute_service(as_bytes, values, heap, heap.layouts());
    const auto alias = values.address(0);
    check(alias.owner() == array && alias.are_same(original) && alias.size_bytes() == 4,
          "byte view changed lifetime or bounds");
    reject([&] { alias.slice(0, 1).store_bits(1); }, Error::Unsupported);
    const auto equal = types.entry({1, 0x06001e9e});
    const ir::ValueType bytes_ref{Kind::ByRef, types.primitive(5)};
    const auto offset = site(types, resolve(types, equal, 0x31), Service::AddBytesNativeUInt,
                             {bytes_ref, {Kind::NativeInt, types.primitive(0x19)}}, bytes_ref, equal);
    values.set_bits(1, 3);
    execute_service(offset, values, heap, heap.layouts());
    check(values.address(0).owner() == array && values.address(0).size_bytes() == 1, "byte displacement");
    reject([&] { values.address(0).store_bits(1); }, Error::Unsupported);
    values.set_bits(1, 2);
    reject([&] { execute_service(offset, values, heap, heap.layouts()); }, Error::BadArgument);
    values.set_bits(1, UINT64_MAX);
    reject([&] { execute_service(offset, values, heap, heap.layouts()); }, Error::Unsupported);
}

void verify_query_budget(vm::ManagedHeap& heap) {
    auto& types = heap.instances();
    const auto caller = types.entry({1, 0x06003dfb});
    const auto target = resolve(types, caller, 1);
    const auto element = types.method(target).arguments.front();
    auto probe = site(types, target, Service::IsNullLocation, {{Kind::ByRef, element}},
                       {Kind::I32, types.primitive(2)}, caller);
    probe.il_offset = 1;
    const auto cost = 3u * types.scope().image(1).body(types.method(caller).definition.token).il.size;
    ir::Fact input{};
    Id remaining = cost - 1;
    const auto fold = [&] { return fold_call(types, probe.binding, &input, 1, &heap.layouts(), caller, &remaining); };
    reject(fold, Error::LimitExceeded);
    remaining = cost;
    const auto unknown = fold();
    check(!remaining && unknown == ir::Fact{}, "unproven argument folded or missed query charge");
    input = {ir::FactKind::NonNull};
    remaining = cost - 1;
    reject(fold, Error::LimitExceeded);
    remaining = cost;
    const auto fact = fold();
    check(!remaining && fact.kind == ir::FactKind::I32 && !fact.bits, "incoming borrow scan charge");
    remaining = 2u * cost - 1;
    reject([&] { reserve_restricted_site(types, caller, probe, remaining); }, Error::LimitExceeded);
    remaining = 2u * cost;
    reserve_restricted_site(types, caller, probe, remaining);
    check(!remaining, "service publication scan charge");
    validate_restricted_site(types, caller, probe);
    ++probe.il_offset;
    reject([&] { validate_restricted_site(types, caller, probe); }, Error::Unsupported);
}

void verify_bitwise(vm::ManagedHeap& heap, vm::ManagedValues& values, MethodId user_value) {
    auto& types = heap.instances();
    const auto scope = types.entry({1, 0x06001f58});
    const auto query = [&](MethodId context, Id expected_type, Id expected) {
        // 0x69 closes Array.LastIndexOf<!!0>(T[],T,int,int) with the
        // current MethodSpec. The real query is its call at IL_003f.
        const auto search = types.bind_method(context, 0x2b000069);
        const auto target = resolve(types, search, 0x3f);
        check(types.method(target).arguments.at(0) == expected_type, "bad query type");
        const auto probe = site(types, target, Service::BitwiseEquatable, {},
                                {Kind::I32, types.primitive(2)}, search);
        const auto fact = fold_call(types, probe.binding, nullptr, 0, &heap.layouts(), search);
        check(fact.kind == ir::FactKind::I32 && fact.bits == expected, "incorrect bitwise fact");
        execute_service(probe, values, heap, heap.layouts());
        check(values.load_bits(0) == expected, "inconsistent bitwise service");
    };
    query(types.bind_method(scope, 0x2b000007), types.core_type("String"), 0);
    query(types.bind_method(scope, 0x2b00000f), types.primitive(8), 1);
    const auto unsupported = types.bind_method(user_value, 0x2b000054);
    reject([&] { bitwise_equatable(types, unsupported); }, Error::Unsupported);
}

void verify_inline(vm::ManagedHeap& heap, vm::ManagedValues& values, gc::ObjectRef object) {
    auto& types = heap.instances();
    auto& layouts = heap.layouts();
    const auto format = types.entry({1, 0x06001f58});
    const auto public_format = resolve(types, format, 0x43);
    const auto pair_ctor = resolve(types, public_format, 4);
    prepare::detail::WriteAnalysis writes;
    Id write_budget = 1000000;
    const auto* pair_summary = writes.query(types, layouts, public_format, pair_ctor, 4, write_budget);
    const auto* format_summary = writes.query(types, layouts, format, format, 0, write_budget);
    check(pair_summary && pair_summary->permits(0) && !(format_summary && format_summary->permits_fields(0)),
          "only an exact value-initializing constructor establishes a write");
    const auto first = resolve(types, pair_ctor, 8);
    check(inline_reference(types, layouts, first), "verified first element reference");
    const auto helper = resolve(types, public_format, 0x13);
    const auto span_ctor = types.bind_method(helper, 0x0a000009);
    const auto join = types.entry({1, 0x06000a16});
    check(stack_span_allocation(types, join, 0x40) == ir::ValueType{Kind::ByRef, types.primitive(3)} &&
          is_stack_span_site(types, join, 0x40) && !is_stack_span_site(types, join, 0x11) &&
          !is_stack_span_site(types, helper, 0x40) && stack_span_call(types, join, span_ctor, 0x47) &&
          !stack_span_call(types, join, span_ctor, 0x18) && !stack_span_call(types, join, pair_ctor, 0x47),
          "JoinCore stack buffer or consumer authorization mismatch");
    const auto vsb_ctor = resolve(types, helper, 0x21);
    const auto* vsb_summary = writes.query(types, layouts, helper, vsb_ctor, 0x21, write_budget);
    const auto* span_summary = writes.query(types, layouts, helper, span_ctor, 0x18, write_budget);
    check(vsb_summary && vsb_summary->permits_fields(0) && !vsb_summary->permits(0) &&
          !(span_summary && span_summary->permits_fields(0)),
          "direct aggregate stores must cover every field");
    check(stack_span_allocation(types, helper, 0x11) == ir::ValueType{Kind::ByRef, types.primitive(3)} &&
          is_stack_span_site(types, helper, 0x11) && !is_stack_span_site(types, helper, 0x10) &&
          stack_span_call(types, helper, span_ctor, 0x18), "closed stack span projection");
    check(stack_span_allocation(types, helper, 0x10).kind == Kind::Void &&
          stack_span_allocation(types, public_format, 0x11).kind == Kind::Void &&
          !stack_span_call(types, public_format, span_ctor, 0x18) &&
          !stack_span_call(types, helper, pair_ctor, 0x18) &&
          !stack_span_call(types, helper, span_ctor, 0x17), "provenance escaped the immediate consumer");
    const auto at = resolve(types, format, 0x17);
    const auto readonly_span = resolve(types, format, 0x35);
    const auto buffer = types.method(at).arguments.at(0);
    const auto element = types.method(at).arguments.at(1);
    const auto view = resolve(types, at, 1);
    const auto borrow = resolve(types, readonly_span, 1);
    const auto add = resolve(types, at, 7);
    check(inline_reference(types, layouts, at) && !inline_reference(types, layouts, format),
          "inline reference requires a closed helper");
    require_inline_element(types, layouts, at, view);
    require_inline_element(types, layouts, readonly_span, borrow);
    reject([&] { require_inline_element(types, layouts, at, borrow); }, Error::Unsupported);
    reject([&] { layouts.inline_count(buffer, types.primitive(8)); }, Error::Unsupported);
    const ir::ValueType buffer_ref{Kind::ByRef, buffer}, item{Kind::ByRef, element};
    const auto cast = site(types, view, Service::InlineElement, {buffer_ref}, item, at);
    const auto preserve = site(types, borrow, Service::InlineBorrow, {buffer_ref}, buffer_ref, readonly_span);
    const auto advance = site(types, add, Service::AddInt32, {item, {Kind::I32, types.primitive(8)}}, item);
    const auto invoke = [&](const ManagedSite& call) { execute_service(call, values, heap, layouts); };
    const auto size = layouts.storage(buffer).size_bytes();
    check(size == 24 && layouts.inline_count(buffer, element) == 3, "inline reference shape");
    values.set_value(3, layouts.stack(buffer));
    const auto start = values.borrow(3, 0, size);
    values.set_address(0, start);
    invoke(cast);
    values.set_bits(1, 2);
    invoke(advance);
    check(values.address(0).size_bytes() == 8, "inline reference stride");
    values.address(0).store_reference(object);
    check(start.slice(16, 8).load_reference() == object, "missing inline reference write");
    values.set_address(0, start.read_only());
    invoke(preserve);
    invoke(cast);
    invoke(advance);
    reject([&] { values.address(0).store_reference({}); }, Error::Unsupported);
    values.set_bits(1, 2);
    reject([&] { invoke(advance); }, Error::BadArgument);
}

void verify_monitor(vm::ManagedHeap& heap, vm::ManagedValues& values, gc::ObjectRef object) {
    auto& types = heap.instances();
    const auto wrapper = types.entry({1, 0x06003e36});
    const auto release = types.entry({1, 0x06003e3b});
    const auto leave_method = resolve(types, release, 8);
    const ir::ValueType reference{Kind::Ref, types.core_type("Object")};
    const auto enter = site(types, resolve(types, wrapper, 0x11), Service::MonitorEnter,
                            {reference}, {Kind::I32, types.primitive(2)}, wrapper);
    const auto leave = site(types, leave_method, Service::MonitorExit, {reference},
                            {Kind::I32, types.method(leave_method).result}, release);
    const auto invoke = [&](const ManagedSite& call) {
        values.set_reference(0, object);
        execute_service(call, values, heap, heap.layouts());
        return values.load_bits(0);
    };
    check(invoke(enter) == 1 && invoke(enter) == 1, "recursive monitor acquisition");
    check(invoke(leave) == 0 && invoke(leave) == 0, "balanced monitor release");
    bool faulted = false;
    try {
        invoke(leave);
    } catch (const vm::ObjectFault& fault) {
        faulted = fault.kind == vm::FaultKind::SynchronizationLock;
    }
    check(faulted && values.reference(0) == object, "unowned monitor must not return success");
}

void verify_math_sqrt(vm::ManagedHeap& heap, vm::ManagedValues& values) {
    auto& types = heap.instances();
    const auto f64_type = types.primitive(0x0d);
    const ir::ValueType f64{Kind::F64, f64_type};
    const auto math_type = types.core_type("Math");
    const auto sqrt_id = types.declared_method(math_type, 0x0600062b);
    const auto call = site(types, sqrt_id, Service::MathSqrt, {f64}, f64);
    const auto run = [&](std::uint64_t bits) {
        values.set_bits(0, bits);
        execute_service(call, values, heap, heap.layouts());
        return values.load_bits(0);
    };
    check(run(0x0000000000000000ull) == 0x0000000000000000ull, "sqrt(+0.0)");
    check(run(0x8000000000000000ull) == 0x8000000000000000ull, "sqrt(-0.0) sign");
    check(run(0x4022000000000000ull) == 0x4008000000000000ull, "sqrt(9.0) == 3.0");
    check(run(0x4000000000000000ull) == 0x3ff6a09e667f3bcdull, "sqrt(2.0)");
    check(run(0x7ff0000000000000ull) == 0x7ff0000000000000ull, "sqrt(+inf)");
    const auto neg = run(0xbff0000000000000ull);
    check((neg & 0x7fffffffffffffffull) > 0x7ff0000000000000ull, "sqrt(-1.0) must be NaN");
    const auto neg_inf = run(0xfff0000000000000ull);
    check((neg_inf & 0x7fffffffffffffffull) > 0x7ff0000000000000ull, "sqrt(-inf) must be NaN");
    // Preserve NaN payload and sign; quiet signaling NaNs.
    check(run(0x7ff8000000001234ull) == 0x7ff8000000001234ull, "sqrt(+qNaN payload)");
    check(run(0xfff8000000005678ull) == 0xfff8000000005678ull, "sqrt(-qNaN payload)");
    check(run(0x7ff0000000001234ull) == 0x7ff8000000001234ull, "sqrt(+sNaN quieted)");
    check(run(0xfff0000000005678ull) == 0xfff8000000005678ull, "sqrt(-sNaN quieted)");
    // Malformed call shapes must be rejected.
    auto bad = call;
    bad.result.kind = Kind::I64;
    reject([&] { execute_service(bad, values, heap, heap.layouts()); }, Error::InternalError);
    bad = call;
    bad.binding.parameters[0].kind = Kind::I64;
    reject([&] { execute_service(bad, values, heap, heap.layouts()); }, Error::InternalError);

    // Verify MemoryMarshal.Read/Write/TryWrite catalog authorization by
    // decoding the actual MethodSpec targets from the pinned CoreLib bodies.
    const auto& scope = types.scope();
    const auto core_image = *scope.core_library();
    const auto& core_img = scope.image(core_image);
    const auto& rows = core_img.tables();
    const auto call_def = [&](Id caller_token, Id il_offset) {
        for (const auto& ins : il::decode(core_img.body(caller_token).il)) {
            if (ins.il_offset == il_offset && ins.code == il::Code::Call && (ins.operand >> 24) == 0x2b) {
                const auto coded = rows.column(ins.operand, 0);
                check((coded & 1u) == 0, "expected local MethodDef in MethodSpec");
                return types::Definition{core_image, 0x06000000u | (coded >> 1)};
            }
        }
        throw std::runtime_error("missing MemoryMarshal unaligned call site");
    };
    const auto unsafe_write = call_def(0x06007bbf, 0x38);
    const auto unsafe_read = call_def(0x06007bbd, 0x32);
    check(classify_service_at(scope, {core_image, 0x06007bbf}, unsafe_write) == Service::WriteUnaligned &&
          classify_service_at(scope, {core_image, 0x06007bc0}, unsafe_write) == Service::WriteUnaligned &&
          classify_service_at(scope, {core_image, 0x06007bbd}, unsafe_read) == Service::ReadUnaligned,
          "MemoryMarshal unaligned catalog authorization mismatch");
}

void verify_wave3_services(vm::ManagedHeap& heap, vm::ManagedValues& values, types::TypeId ref_array_type) {
    auto& types = heap.instances();
    auto& layouts = heap.layouts();
    const auto core = *types.scope().core_library();

    // 1. RuntimeHelpers::InitializeArray (0x060080f9) projection & tamper checks
    const auto str_type = types.core_type("String");
    const auto helpers_def = types.scope().find_type(core, "System.Runtime.CompilerServices", "RuntimeHelpers");
    const auto helpers = types.bind_type_in(str_type, helpers_def.token);
    const auto init_array = types.declared_method(helpers, 0x060080f9);
    check(is_initialize_array(types, init_array), "InitializeArray not recognized");
    MethodId memmove_next = 0;
    const auto projected = project_initialize_array(types, init_array, memmove_next);
    check(memmove_next != 0 && types.method(memmove_next).definition == types::Definition{core, 0x06001eab},
          "InitializeArray did not resolve SpanHelpers::Memmove");
    const ManagedSite* init_site = nullptr;
    for (const auto& s : projected.sites) {
        if (s.binding.service == static_cast<Id>(Service::InitializeArrayData)) {
            init_site = &s;
            break;
        }
    }
    check(init_site != nullptr && field_span_service(types, init_array, *init_site),
          "projected InitializeArrayData site invalid");
    auto bad_init = *init_site;
    ++bad_init.il_offset;
    check(!field_span_service(types, init_array, bad_init), "shifted InitializeArrayData accepted");

    // 2. InitializeArrayData runtime rejections (null, non-primitive array, malformed site)
    auto call = *init_site;
    call.source = 0;
    call.destination = 0;
    values.set_bits(3, 0);
    values.set_address(2, values.local(3, layouts.storage(types.primitive(0x19))));
    values.set_bits(1, 1);
    values.set_reference(0, {});
    reject([&] { execute_service(call, values, heap, layouts); }, Error::Unsupported);
    values.set_reference(0, heap.allocate(ref_array_type, 2));
    reject([&] { execute_service(call, values, heap, layouts); }, Error::Unsupported);
    values.set_reference(0, heap.allocate(types.szarray(types.primitive(8)), 2));
    reject([&] { execute_service(call, values, heap, layouts); }, Error::Unsupported);
    auto malformed = call;
    malformed.count = 2;
    reject([&] { execute_service(malformed, values, heap, layouts); }, Error::InternalError);

    // 3. ReadOnlySpan<T>::.ctor(void*, int) vs Span<T>::.ctor(void*, int)
    const auto ro_def = types.scope().find_type(core, "System", "ReadOnlySpan`1");
    const auto rw_def = types.scope().find_type(core, "System", "Span`1");
    const auto create1 = types.declared_method(str_type, 0x060009c3);
    const auto ro_span = types.construct_unary(types.bind_type_token(create1, ro_def.token), types.primitive(5));
    const auto rw_span = types.construct_unary(types.bind_type_token(create1, rw_def.token), types.primitive(5));
    const auto ro_ptr_ctor = types.declared_method(ro_span, 0x06001cd6);
    const auto rw_ptr_ctor = types.declared_method(rw_span, 0x06001e76);
    check(is_rva_span_constructor(types, ro_ptr_ctor), "ReadOnlySpan<byte>(void*, int) not recognized");
    check(!is_rva_span_constructor(types, rw_ptr_ctor), "mutable Span<byte>(void*, int) accepted");
    check(!is_initialize_array(types, ro_ptr_ctor), "unrelated method recognized as InitializeArray");

    // 4. String::CreateFromChar (0x060009c3, 0x060009c4) stfld _firstChar
    const auto create2 = types.declared_method(str_type, 0x060009c4);
    const auto first_char = types.bind_field(create1, 0x04000383);
    const auto length_field = types.bind_field(create1, 0x04000382);
    check(is_string_store(types, create1, first_char, 9), "CreateFromChar(char) store not recognized");
    check(is_string_store(types, create2, first_char, 9), "CreateFromChar(char, char) store not recognized");
    check(!is_string_store(types, create1, first_char, 2), "CreateFromChar wrong offset accepted");
    check(!is_string_store(types, create1, length_field, 9), "CreateFromChar length field accepted");
    check(!is_string_store(types, init_array, first_char, 9), "non-String owner accepted for string store");
}

void verify_wave4_services(vm::ManagedHeap& heap, vm::ManagedValues& values, MethodId user_root) {
    auto& types = heap.instances();
    auto& layouts = heap.layouts();
    const auto core = *types.scope().core_library();
    const auto byte_t = types.primitive(5);
    const auto char_t = types.primitive(3);
    const auto i32_t = types.primitive(8);
    const auto nint_t = types.primitive(0x18);
    const auto nuint_t = types.primitive(0x19);
    const auto obj_t = types.primitive(0x1c);

    // 1. Service::AddBytesNativeInt (signed nint byte advance, negative rewind, overflow, readonly, type mismatch)
    const auto cui_owner = types.bind_type_token(
        types.declared_method(types.core_type("String"), 0x060009c3),
        types.scope().find_type(core, "System.Globalization", "CharUnicodeInfo").token);
    const auto get_ws = types.declared_method(cui_owner, 0x0600337f);
    const auto bitops_owner = types.bind_type_token(
        get_ws, types.scope().find_type(core, "System.Numerics", "BitOperations").token);
    const auto tzc = types.declared_method(bitops_owner, 0x06002d01);
    const auto add_bytes_i = resolve(types, tzc, 0x40);
    reject([&] { (void)classify_service(types.scope(), types.method(add_bytes_i).definition); },
           Error::Unsupported);
    const auto byte_ref = ir::ValueType{Kind::ByRef, byte_t};
    const auto add_call = site(types, add_bytes_i, Service::AddBytesNativeInt,
                               {byte_ref, {Kind::NativeInt, nint_t}}, byte_ref, tzc);
    const auto bytes_arr = heap.allocate(types.szarray(byte_t), 8);
    const auto base_addr = vm::ManagedAccess::elements(heap.heap(), bytes_arr, 0, 8);
    for (Id i = 0; i < 8; ++i) {
        base_addr.slice(i, 1).store_bits(0x40u + i);
    }
    values.set_address(0, base_addr);
    values.set_bits(1, 3);
    execute_service(add_call, values, heap, layouts);
    check(values.address(0).size_bytes() == 5 && values.address(0).slice(0, 1).load_bits() == 0x43u,
          "AddBytesNativeInt positive advance");
    values.set_bits(1, static_cast<std::uint64_t>(-2));
    execute_service(add_call, values, heap, layouts);
    check(values.address(0).size_bytes() == 7 && values.address(0).slice(0, 1).load_bits() == 0x41u,
          "AddBytesNativeInt negative rewind");
    values.set_bits(1, static_cast<std::uint64_t>(-2));
    reject([&] { execute_service(add_call, values, heap, layouts); }, Error::BadArgument);
    values.set_bits(1, std::uint64_t{1} << 63);
    reject([&] { execute_service(add_call, values, heap, layouts); }, Error::Unsupported);
    values.set_bits(1, 7);
    execute_service(add_call, values, heap, layouts);
    check(values.address(0).size_bytes() == 0, "AddBytesNativeInt one-past-end");
    values.set_address(0, values.view(base_addr).read_only());
    values.set_bits(1, 2);
    execute_service(add_call, values, heap, layouts);
    check(values.address(0).slice(0, 1).load_bits() == 0x42u, "AddBytesNativeInt preserves readonly read");
    reject([&] { values.address(0).slice(0, 1).store_bits(1); }, Error::Unsupported);
    auto wrong_offset_type = add_call;
    wrong_offset_type.binding.parameters[1].type = nuint_t;
    values.set_bits(1, 0);
    reject([&] { execute_service(wrong_offset_type, values, heap, layouts); }, Error::InternalError);

    // 2. borrowed_span_return_kind + readonly_bytes::as_bytes + readonly_ref_getter + readonly_span_ref_call
    const auto num_owner = types.bind_type_token(
        get_ws, types.scope().find_type(core, "System", "Number").token);
    const auto two_chars = types.declared_method(num_owner, 0x06001ae5);
    const auto two_bytes = types.declared_method(num_owner, 0x06001ae6);
    const auto two_ref = types.declared_method(num_owner, 0x06001ae7);
    const auto as_span_str = resolve(types, two_chars, 0x05);
    const auto as_bytes_char = resolve(types, two_chars, 0x0a);
    check(borrowed_span_return_kind(types, as_span_str) == SpanReturnKind::FromReadonlyObject,
          "AsSpan(string) kind");
    check(borrowed_span_return_kind(types, as_bytes_char) == SpanReturnKind::FromEmbedded,
          "AsBytes<char> kind");
    check(readonly_bytes::as_bytes(types, as_bytes_char), "AsBytes<char> recognized");
    check(borrowed_span_return_kind(types, two_chars) == SpanReturnKind::None,
          "get_TwoDigitsCharsAsBytes must use borrow verifier");
    check(borrowed_span_return_kind(types, two_bytes) == SpanReturnKind::None,
          "get_TwoDigitsBytes must use borrow verifier");
    check(readonly_bytes::readonly_ref_getter(types, two_ref), "GetTwoDigitsBytesRef recognized");
    check(!readonly_bytes::readonly_ref_getter(types, two_chars), "span getter not ref getter");
    check(!readonly_bytes::readonly_ref_getter(types, get_ws), "consumer not ref getter");
    check(!readonly_bytes::readonly_ref_getter(types, user_root), "user method not ref getter");

    const auto get_ref_byte = resolve(types, tzc, 0x2d);
    const auto add_bytes_u = resolve(types, get_ws, 0x12);
    const auto ro_span_byte = types.method(get_ref_byte).parameters.at(0);
    ir::ManagedBinding get_ref_binding;
    get_ref_binding.symbol = get_ref_byte;
    get_ref_binding.parameters = {{Kind::Value, ro_span_byte}};
    get_ref_binding.value = byte_ref;
    check(readonly_bytes::readonly_span_ref_call(types, tzc, get_ref_binding),
          "CoreLib GetReference<byte> recognized");
    check(!readonly_bytes::readonly_span_ref_call(types, user_root, get_ref_binding),
          "user GetReference<byte> must be rejected");
    // Non-primitive AsBytes (e.g. Guid) must be rejected
    const auto guid_t = types.bind_type_token(get_ws, types.scope().find_type(core, "System", "Guid").token);
    check(intrinsic_call::readonly_primitive_width(types, guid_t) == 0 &&
          intrinsic_call::readonly_primitive_width(types, obj_t) == 0 &&
          intrinsic_call::readonly_primitive_width(types, char_t) == 2,
          "readonly_primitive_width filter");

    // 3. readonly_bytes::verify (verify_readonly_ref) positive + tamper matrix
    const auto make_get_ref_site = [&](Id il_off, Id slot) {
        ManagedSite s{};
        s.op = ir::ManagedOp::Call;
        s.il_offset = il_off;
        s.source = slot;
        s.destination = slot;
        s.count = 1;
        s.result = byte_ref;
        s.binding = get_ref_binding;
        return s;
    };

    // Positive A: TrailingZeroCount GetReference<byte> -> AddBytesNativeUInt -> LoadIndirect -> Ret
    {
        ir::CheckedMethod cm{};
        cm.argument_count = 1;
        cm.local_count = 1;
        cm.slot_count = 5;
        cm.returns_value = true;
        cm.locals = {{Kind::ByRef, byte_t}};
        cm.blocks = {{0, 4, 0}};
        ManagedSite s0 = make_get_ref_site(0x2d, 2);
        ManagedSite s1 = site(types, add_bytes_i, Service::AddBytesNativeInt,
                              {byte_ref, {Kind::NativeInt, nint_t}}, byte_ref, tzc);
        (void)site(types, add_bytes_u, Service::AddBytesNativeUInt,
                   {byte_ref, {Kind::NativeInt, nuint_t}}, byte_ref, get_ws);
        s1.il_offset = 0x40;
        s1.source = 2;
        s1.destination = 2;
        ManagedSite s2{};
        s2.op = ir::ManagedOp::LoadIndirect;
        s2.il_offset = 0x45;
        s2.source = 2;
        s2.destination = 2;
        s2.count = 1;
        s2.result = {Kind::I32, i32_t};
        cm.sites = {s0, s1, s2};
        cm.instructions = {
            {ir::Op::Managed, 2, 0, 1, 0x2d},
            {ir::Op::Managed, 2, 1, 2, 0x40},
            {ir::Op::Managed, 2, 2, 1, 0x45},
            {ir::Op::Ret, 2, 0, 0, 0x46}
        };
        readonly_bytes::verify(types, tzc, cm);

        // Tamper 1: mutate LoadIndirect -> StoreIndirect (write attack)
        auto t_write = cm;
        t_write.sites[2].op = ir::ManagedOp::StoreIndirect;
        t_write.sites[2].count = 2;
        t_write.sites[2].result = {};
        t_write.instructions[2].z = 2;
        reject([&] { readonly_bytes::verify(types, tzc, t_write); }, Error::Unsupported);

        // Tamper 2: escape tracked ref via ManagedOp::Return in non-getter consumer
        auto t_ret = cm;
        t_ret.sites[2].op = ir::ManagedOp::Return;
        t_ret.sites[2].result = {};
        t_ret.instructions.pop_back();
        t_ret.blocks[0].count = 3;
        reject([&] { readonly_bytes::verify(types, tzc, t_ret); }, Error::Unsupported);

        // Tamper 3: store tracked ref into an addressed local
        auto t_addr = cm;
        ManagedSite addr_site{};
        addr_site.op = ir::ManagedOp::Address;
        addr_site.il_offset = 0x28;
        addr_site.source = 1;
        addr_site.destination = 3;
        addr_site.count = 1;
        addr_site.result = {Kind::ByRef, byte_t};
        ManagedSite copy_site{};
        copy_site.op = ir::ManagedOp::Copy;
        copy_site.il_offset = 0x32;
        copy_site.source = 2;
        copy_site.destination = 1;
        copy_site.count = 1;
        copy_site.result = byte_ref;
        t_addr.sites = {addr_site, s0, copy_site, s2};
        t_addr.instructions = {
            {ir::Op::Managed, 1, 0, 1, 0x28},
            {ir::Op::Managed, 2, 1, 1, 0x2d},
            {ir::Op::Managed, 2, 2, 1, 0x32},
            {ir::Op::Managed, 2, 3, 1, 0x45},
            {ir::Op::Ret, 2, 0, 0, 0x46}
        };
        t_addr.blocks = {{0, 5, 0}};
        reject([&] { readonly_bytes::verify(types, tzc, t_addr); }, Error::Unsupported);

        // Tamper 4: pass tracked ref into arbitrary non-service managed call
        auto t_call = cm;
        t_call.sites[1].binding.service = 0;
        reject([&] { readonly_bytes::verify(types, tzc, t_call); }, Error::Unsupported);

        // Tamper 5: CopyBlockUnaligned with tracked ref as arg 1 (src) passes, arg 0 (dst) rejects!
        auto t_copy = cm;
        t_copy.sites[2].op = ir::ManagedOp::Call;
        t_copy.sites[2].binding = {};
        t_copy.sites[2].binding.service = static_cast<Id>(Service::CopyBlockUnaligned);
        t_copy.sites[2].source = 1; // slot 1 = untainted dst, slot 2 = tainted src, slot 3 = count
        t_copy.sites[2].destination = 0;
        t_copy.sites[2].count = 3;
        t_copy.sites[2].result = {};
        t_copy.instructions[2] = {ir::Op::Managed, 1, 2, 3, 0x45};
        t_copy.instructions[3] = {ir::Op::RetVoid, 0, 0, 0, 0x46};
        readonly_bytes::verify(types, tzc, t_copy);
        // Swap: tracked ref at slot 2 as arg 0 (dst!) -> MUST REJECT!
        t_copy.sites[2].source = 2;
        t_copy.instructions[2].x = 2;
        reject([&] { readonly_bytes::verify(types, tzc, t_copy); }, Error::Unsupported);

        // Tamper 6: indirect LoadFunction targeting 0x06007baf or GetTwoDigitsBytesRef -> MUST REJECT!
        auto t_fn = cm;
        t_fn.sites[0].op = ir::ManagedOp::LoadFunction;
        reject([&] { readonly_bytes::verify(types, tzc, t_fn); }, Error::Unsupported);
        t_fn.sites[0].binding.symbol = two_ref;
        reject([&] { readonly_bytes::verify(types, tzc, t_fn); }, Error::Unsupported);

        // Tamper 7: user method calling 0x06007baf -> MUST REJECT!
        reject([&] { readonly_bytes::verify(types, user_root, cm); }, Error::Unsupported);

        // Tamper 8: unreachable dead block in consumer -> MUST REJECT!
        auto t_dead = cm;
        t_dead.instructions.push_back({ir::Op::RetVoid, 0, 0, 0, 0x50});
        t_dead.blocks.push_back({4, 1, 0});
        reject([&] { readonly_bytes::verify(types, tzc, t_dead); }, Error::Unsupported);
    }

    // Positive C: GetTwoDigitsBytesRef (readonly_ref_getter) -> immediate same-block Return passes, non-immediate rejects
    {
        ir::CheckedMethod cm{};
        cm.argument_count = 1;
        cm.local_count = 0;
        cm.slot_count = 3;
        cm.returns_value = true;
        cm.blocks = {{0, 2, 0}};
        ManagedSite s0 = make_get_ref_site(0x0f, 1);
        ManagedSite s1{};
        s1.op = ir::ManagedOp::Return;
        s1.il_offset = 0x14;
        s1.source = 1;
        s1.count = 1;
        cm.sites = {s0, s1};
        cm.instructions = {
            {ir::Op::Managed, 1, 0, 1, 0x0f},
            {ir::Op::Managed, 1, 1, 1, 0x14}
        };
        readonly_bytes::verify(types, two_ref, cm);
        // Break same-block Return adjacency -> MUST REJECT!
        auto t_split = cm;
        t_split.blocks = {{0, 1, 0}, {1, 1, 1}};
        reject([&] { readonly_bytes::verify(types, two_ref, t_split); }, Error::Unsupported);
    }
}

void verify_wave5_services(vm::ManagedHeap& heap, vm::ManagedValues& values, Id user_root) {
    auto& types = heap.instances();
    auto& layouts = heap.layouts();
    const auto core = types.scope().core_library().value();
    const auto byte_t = types.primitive(5);
    const auto char_t = types.primitive(3);
    const auto i32_t = types.primitive(8);
    const auto obj_t = types.primitive(0x1c);
    const auto rt_t = types.core_type("RuntimeType");

    // 1. box_value_wrapper & valid_box_value_site positive + tamper controls
    const auto box_wrap = types.entry({core, 0x06008124u});   // RuntimeHelpers::Box(ref byte, RuntimeTypeHandle)
    const auto enum_box = types.entry({core, 0x06000535u});   // Enum::InternalBoxEnum(RuntimeTypeHandle, long)
    const auto rt_box = types.declared_method(rt_t, 0x060008b4u);
    check(readonly_bytes::box_value_wrapper(types, box_wrap), "06008124 must match box_value_wrapper");
    check(!readonly_bytes::box_value_wrapper(types, 0), "zero id rejected");
    check(!readonly_bytes::box_value_wrapper(types, enum_box), "Enum::InternalBoxEnum is not box_value_wrapper");
    check(!readonly_bytes::box_value_wrapper(types, user_root), "user method is not box_value_wrapper");

    ManagedSite box_site{};
    box_site.op = ir::ManagedOp::CallVirt;
    box_site.il_offset = 0x18u;
    box_site.source = 2;
    box_site.destination = 2;
    box_site.count = 2;
    box_site.binding.symbol = rt_box;
    box_site.binding.owner = {Kind::Ref, rt_t};
    box_site.binding.receiver_type = rt_t;
    box_site.binding.parameters = {{Kind::ByRef, byte_t}};
    box_site.binding.value = {Kind::Ref, obj_t};
    box_site.binding.service = static_cast<Id>(Service::BoxValue);
    box_site.result = box_site.binding.value;
    box_site.roots = {{2, {Kind::Ref, rt_t}}, {3, {Kind::ByRef, byte_t}}};
    check(readonly_bytes::valid_box_value_site(types, box_wrap, box_site), "valid_box_value_site positive");
    validate_restricted_site(types, box_wrap, box_site);
    check(!readonly_bytes::valid_box_value_site(types, enum_box, box_site), "wrong caller rejected");
    reject([&] { validate_restricted_site(types, enum_box, box_site); }, Error::Unsupported);
    {
        auto bad = box_site;
        bad.op = ir::ManagedOp::Call;
        check(!readonly_bytes::valid_box_value_site(types, box_wrap, bad), "wrong op rejected");
        bad = box_site;
        bad.il_offset = 0x17u;
        check(!readonly_bytes::valid_box_value_site(types, box_wrap, bad), "wrong il_offset rejected");
        bad = box_site;
        bad.destination = 3;
        check(!readonly_bytes::valid_box_value_site(types, box_wrap, bad), "wrong destination rejected");
        bad = box_site;
        bad.binding.host_callback = true;
        check(!readonly_bytes::valid_box_value_site(types, box_wrap, bad), "stray flag rejected");
        bad = box_site;
        bad.binding.symbol = box_wrap;
        check(!readonly_bytes::valid_box_value_site(types, box_wrap, bad), "wrong target rejected");
        bad = box_site;
        bad.roots.pop_back();
        check(!readonly_bytes::valid_box_value_site(types, box_wrap, bad), "missing src root rejected");
        bad = box_site;
        bad.roots.erase(bad.roots.begin());
        check(!readonly_bytes::valid_box_value_site(types, box_wrap, bad), "missing rt root rejected");
        bad = box_site;
        bad.binding.parameters[0].readonly_byref = true;
        check(!readonly_bytes::valid_box_value_site(types, box_wrap, bad), "readonly_byref mismatch rejected");
    }

    // 2. verify_readonly_ref admission & tamper on Enum::InternalBoxEnum -> RuntimeHelpers::Box
    {
        const auto get_ref_b = types.bind_method(enum_box, 0x2b00015au); // MemoryMarshal::GetReference<byte>
        const auto ros_byte = types.method(get_ref_b).parameters.front();
        const auto rth_t = types.core_type("RuntimeTypeHandle");
        ir::CheckedMethod cm{};
        cm.argument_count = 2;
        cm.local_count = 1;
        cm.slot_count = 6;
        cm.returns_value = true;
        cm.blocks = {{0, 3, 0}};
        ManagedSite s0{};
        s0.op = ir::ManagedOp::Call;
        s0.il_offset = 0x15u;
        s0.source = 3;
        s0.destination = 3;
        s0.count = 1;
        s0.binding.symbol = get_ref_b;
        s0.binding.parameters = {{Kind::Value, ros_byte}};
        s0.binding.value = {Kind::ByRef, byte_t};
        s0.result = s0.binding.value;
        ManagedSite s1{};
        s1.op = ir::ManagedOp::Call;
        s1.il_offset = 0x1bu;
        s1.source = 3;
        s1.destination = 3;
        s1.count = 2;
        s1.binding.symbol = box_wrap;
        s1.binding.parameters = {{Kind::ByRef, byte_t}, {Kind::Value, rth_t}};
        s1.binding.value = {Kind::Ref, obj_t};
        s1.result = s1.binding.value;
        ManagedSite s2{};
        s2.op = ir::ManagedOp::Return;
        s2.il_offset = 0x20u;
        s2.source = 3;
        s2.count = 1;
        cm.sites = {s0, s1, s2};
        cm.instructions = {
            {ir::Op::Managed, 3, 0, 1, 0x15u},
            {ir::Op::Managed, 3, 1, 2, 0x1bu},
            {ir::Op::Managed, 3, 2, 1, 0x20u}
        };
        readonly_bytes::verify(types, enum_box, cm);

        // Tamper: tracked ref passed as arg 1 instead of arg 0 -> reject!
        auto bad = cm;
        bad.sites[0].destination = 4;
        readonly_bytes::verify(types, enum_box, cm);
        reject([&] { readonly_bytes::verify(types, enum_box, bad); }, Error::Unsupported);

        // Tamper: wrong call il_offset -> reject!
        bad = cm;
        bad.sites[1].il_offset = 0x1au;
        bad.instructions[1].il_offset = 0x1au;
        reject([&] { readonly_bytes::verify(types, enum_box, bad); }, Error::Unsupported);

        // Tamper: non-object return kind -> reject!
        bad = cm;
        bad.sites[1].result = {Kind::ByRef, byte_t};
        reject([&] { readonly_bytes::verify(types, enum_box, bad); }, Error::Unsupported);
    }

    // 3. Service::ProbabilisticCharSearch validator & runtime matrix
    const auto pmap_fwd = types.entry({core, 0x06003b45u});
    const auto pmap_rev = types.entry({core, 0x06003b47u});
    const auto str_idx = types.entry({core, 0x06000a65u});
    const auto str_last = types.entry({core, 0x06000a71u});
    const auto me_idx = types.bind_method(str_idx, 0x2b0001deu);   // MemoryExtensions::IndexOfAny<char>
    const auto me_last = types.bind_method(str_last, 0x2b0001efu); // MemoryExtensions::LastIndexOfAny<char>
    const ir::ValueType char_ref{Kind::ByRef, char_t};
    const ir::ValueType i32_v{Kind::I32, i32_t};

    auto make_pmap_site = [&](Id sym) {
        ManagedSite s{};
        s.op = ir::ManagedOp::Call;
        s.il_offset = 0x0231u;
        s.source = 0;
        s.destination = 0;
        s.count = 4;
        s.binding.symbol = sym;
        s.binding.parameters = {char_ref, i32_v, char_ref, i32_v};
        s.binding.value = i32_v;
        s.binding.service = static_cast<Id>(Service::ProbabilisticCharSearch);
        s.result = i32_v;
        s.roots = {{0, char_ref}, {2, char_ref}};
        return s;
    };
    const auto fwd_site = make_pmap_site(pmap_fwd);
    const auto rev_site = make_pmap_site(pmap_rev);
    check(readonly_bytes::valid_probabilistic_char_search_site(types, me_idx, fwd_site), "valid fwd pmap site");
    check(readonly_bytes::valid_probabilistic_char_search_site(types, me_last, rev_site), "valid rev pmap site");
    validate_restricted_site(types, me_idx, fwd_site);
    validate_restricted_site(types, me_last, rev_site);
    // Cross-pair / tamper attacks must reject
    check(!readonly_bytes::valid_probabilistic_char_search_site(types, me_idx, rev_site), "cross-pair fwd->rev rejected");
    check(!readonly_bytes::valid_probabilistic_char_search_site(types, me_last, fwd_site), "cross-pair rev->fwd rejected");
    check(!readonly_bytes::valid_probabilistic_char_search_site(types, user_root, fwd_site), "user caller rejected");
    {
        auto bad = fwd_site;
        bad.il_offset = 0x0230u;
        check(!readonly_bytes::valid_probabilistic_char_search_site(types, me_idx, bad), "bad il_offset rejected");
        bad = fwd_site;
        bad.binding.host_callback = true;
        check(!readonly_bytes::valid_probabilistic_char_search_site(types, me_idx, bad), "stray flag rejected");
        bad = fwd_site;
        bad.roots.pop_back();
        check(!readonly_bytes::valid_probabilistic_char_search_site(types, me_idx, bad), "missing values root rejected");
    }

    // Runtime execution matrix for Service::ProbabilisticCharSearch
    const auto char_arr_t = types.szarray(char_t);
    auto make_chars = [&](std::initializer_list<std::uint16_t> units) {
        const auto arr = heap.allocate(char_arr_t, static_cast<Id>(units.size()));
        const auto acc = vm::ManagedAccess::elements(heap.heap(), arr, 0, static_cast<Id>(units.size()));
        Id k = 0;
        for (const auto u : units) acc.slice(k++ * 2u, 2u).store_bits(u);
        return acc;
    };
    const auto hay = make_chars({'a', 'b', 'c', 0x0000u, 0x0100u, 0x4e2du, 0xd83du, 0xde00u, 'z', 'c', 'x'});
    const auto needles_ascii = make_chars({'q', 'w', 'e', 'r', 't', 'y', 'c', 'z'});
    const auto needles_uni = make_chars({'q', 'w', 'e', 'r', 't', 'y', 0x4e2du, 0xde00u});
    const auto needles_nul = make_chars({'q', 'w', 'e', 'r', 't', 'y', 0x0000u});
    const auto needles_low0 = make_chars({'q', 'w', 'e', 'r', 't', 'y', 0x0100u});
    const auto needles_miss = make_chars({'1', '2', '3', '4', '5', '6', '7', 0x9999u});

    auto run_search = [&](const ManagedSite& s, const vm::ManagedAccess& h, Id hlen,
                          const vm::ManagedAccess& n, Id nlen, bool ro = true) {
        values.set_address(0, ro ? h.read_only() : h);
        values.set_bits(1, hlen);
        values.set_address(2, ro ? n.read_only() : n);
        values.set_bits(3, nlen);
        execute_service(s, values, heap, layouts);
        return static_cast<std::int32_t>(static_cast<Id>(values.load_bits(0)));
    };
    check(run_search(fwd_site, hay, 11, needles_ascii, 8) == 2, "fwd ASCII first match");
    check(run_search(rev_site, hay, 11, needles_ascii, 8) == 9, "rev ASCII last match");
    check(run_search(fwd_site, hay, 11, needles_uni, 8) == 5, "fwd Unicode/surrogate match");
    check(run_search(rev_site, hay, 11, needles_uni, 8) == 7, "rev Unicode/surrogate match");
    check(run_search(fwd_site, hay, 11, needles_nul, 7) == 3, "fwd embedded NUL match");
    check(run_search(rev_site, hay, 11, needles_nul, 7) == 3, "rev embedded NUL match");
    check(run_search(fwd_site, hay, 11, needles_low0, 7) == 4, "fwd 0x0100 match");
    check(run_search(fwd_site, hay, 11, needles_miss, 8) == -1, "fwd miss returns -1");
    check(run_search(rev_site, hay, 11, needles_miss, 8) == -1, "rev miss returns -1");
    // Empty lengths with null refs return -1 (before dereferencing!)
    values.set_bits(0, 0);
    values.set_bits(1, 0);
    values.set_bits(2, 0);
    values.set_bits(3, 8);
    execute_service(fwd_site, values, heap, layouts);
    check(static_cast<std::int32_t>(static_cast<Id>(values.load_bits(0))) == -1, "empty hay null ref -> -1");
    values.set_address(0, hay.read_only());
    values.set_bits(1, 11);
    values.set_bits(2, 0);
    values.set_bits(3, 0);
    execute_service(rev_site, values, heap, layouts);
    check(static_cast<std::int32_t>(static_cast<Id>(values.load_bits(0))) == -1, "empty needles null ref -> -1");
    // Negative lengths -> BadArgument
    values.set_address(0, hay.read_only());
    values.set_bits(1, static_cast<Id>(-1));
    values.set_address(2, needles_ascii.read_only());
    values.set_bits(3, 8);
    reject([&] { execute_service(fwd_site, values, heap, layouts); }, Error::BadArgument);
    // Overflow INT32_MAX / 2 + 1 -> BadArgument
    values.set_bits(1, static_cast<Id>(INT32_MAX / 2 + 1));
    reject([&] { execute_service(fwd_site, values, heap, layouts); }, Error::BadArgument);
    // Non-empty with null ref -> NullReference
    values.set_bits(0, 0);
    values.set_bits(1, 4);
    values.set_address(2, needles_ascii.read_only());
    values.set_bits(3, 8);
    bool null_fault = false;
    try {
        execute_service(fwd_site, values, heap, layouts);
    } catch (const vm::ObjectFault& f) {
        null_fault = f.kind == vm::FaultKind::NullReference;
    }
    check(null_fault, "null search with nonzero length must throw NullReference");
    // Out-of-bounds length -> BadArgument
    reject([&] { (void)run_search(fwd_site, hay, 12, needles_ascii, 8); }, Error::BadArgument);
    // Reference-overlapping array -> Unsupported
    const auto obj_arr = heap.allocate(types.szarray(obj_t), 2);
    const auto obj_acc = vm::ManagedAccess::elements(heap.heap(), obj_arr, 0, 2);
    reject([&] { (void)run_search(fwd_site, obj_acc, 4, needles_ascii, 8); }, Error::Unsupported);
    // Tampered target token -> InternalError
    auto bad_sym = fwd_site;
    bad_sym.binding.symbol = box_wrap;
    reject([&] { (void)run_search(bad_sym, hay, 11, needles_ascii, 8); }, Error::InternalError);
}

void verify_wave6_services(vm::ManagedHeap& heap, vm::ManagedValues& values, Id user_root) {
    auto& types = heap.instances();
    auto& layouts = heap.layouts();
    const auto& scope = types.scope();
    const auto core = scope.core_library().value();
    const auto bool_t = types.primitive(2);
    const auto char_t = types.primitive(3);
    const auto sbyte_t = types.primitive(4);
    const auto byte_t = types.primitive(5);
    const auto i16_t = types.primitive(6);
    const auto u16_t = types.primitive(7);
    const auto i32_t = types.primitive(8);
    const auto u32_t = types.primitive(9);
    const auto i64_t = types.primitive(0x0a);
    const auto u64_t = types.primitive(0x0b);
    const auto f32_t = types.primitive(0x0c);
    const auto f64_t = types.primitive(0x0d);
    const auto str_t = types.primitive(0x0e);
    const auto nint_t = types.primitive(0x18);
    const auto obj_t = types.primitive(0x1c);

    // 1. readonly_struct_element_view positive & negative matrix (Wave 6 3C-2)
    const auto make_sep_any = types.entry({core, 0x06000a3eu}); // String::MakeSeparatorListAny
    const auto pmap_def = scope.find_type(core, "System.Buffers", "ProbabilisticMap");
    const auto pmap_t = types.bind_type_token(make_sep_any, pmap_def.token);
    const auto guid_t = types.bind_type_token(make_sep_any, scope.find_type(core, "System", "Guid").token);
    const auto cmp_t = types.bind_type_token(make_sep_any, scope.find_type(core, "System", "StringComparison").token);
    const auto rth_t = types.core_type("RuntimeTypeHandle");
    const auto open_span = types.bind_type_token(make_sep_any, scope.find_type(core, "System", "Span`1").token);
    const auto span_char = types.construct_unary(open_span, char_t);

    for (const auto dst_t : {u32_t, i32_t, u16_t, i16_t, char_t, byte_t, sbyte_t}) {
        check(readonly_struct_element_view(types, pmap_t, dst_t), "ProbabilisticMap uniform view must pass");
    }
    for (const auto bad_dst : {0u, bool_t, i64_t, u64_t, f32_t, f64_t, nint_t, obj_t, pmap_t}) {
        check(!readonly_struct_element_view(types, pmap_t, bad_dst), "ProbabilisticMap invalid target must reject");
    }
    for (const auto bad_src : {0u, guid_t, span_char, cmp_t, str_t, rth_t, u32_t}) {
        check(!readonly_struct_element_view(types, bad_src, u32_t) &&
              !readonly_struct_element_view(types, bad_src, byte_t),
              "non-uniform / byref-like / enum / ref source must reject");
    }

    // 2. Runtime Service::ReadonlyBytes struct-clamping & security matrix (0x06000a3e IL_00de)
    const auto as_pmap_u32 = resolve(types, make_sep_any, 0x00deu);
    ManagedSite pmap_site{};
    pmap_site.op = ir::ManagedOp::Call;
    pmap_site.il_offset = 0x00deu;
    pmap_site.source = 0;
    pmap_site.destination = 0;
    pmap_site.count = 1;
    pmap_site.binding.symbol = as_pmap_u32;
    pmap_site.binding.parameters = {{Kind::ByRef, pmap_t}};
    pmap_site.binding.value = {Kind::ByRef, u32_t};
    pmap_site.binding.service = static_cast<Id>(Service::ReadonlyBytes);
    pmap_site.result = pmap_site.binding.value;
    check(readonly_primitive_view(types, make_sep_any, pmap_site.binding, pmap_site.il_offset),
          "0x06000a3e IL_00de must pass readonly_primitive_view");
    check(valid_readonly_byref_view(types, make_sep_any, pmap_site),
          "0x06000a3e IL_00de must pass valid_readonly_byref_view");
    validate_restricted_site(types, make_sep_any, pmap_site);
    {
        auto bad_off = pmap_site;
        ++bad_off.il_offset;
        check(!valid_readonly_byref_view(types, make_sep_any, bad_off), "shifted struct ReadonlyBytes rejected");
        reject([&] { validate_restricted_site(types, make_sep_any, bad_off); }, Error::Unsupported);
    }

    const auto pmap_arr = heap.allocate(types.szarray(pmap_t), 2);
    const auto pmap_acc = vm::ManagedAccess::elements(heap.heap(), pmap_arr, 0, 2);
    check(pmap_acc.size_bytes() == 64u, "ProbabilisticMap[2] must be 64 bytes");
    for (Id w = 0; w < 8; ++w) {
        pmap_acc.slice(w * 4u, 4u).store_bits(0x11110000u + w);
        pmap_acc.slice(32u + w * 4u, 4u).store_bits(0x22220000u + w);
    }
    values.set_address(0, pmap_acc);
    execute_service(pmap_site, values, heap, layouts);
    const auto ro_pmap = values.address(0);
    check(ro_pmap.size_bytes() == 32u && !ro_pmap.writable_storage(),
          "Service::ReadonlyBytes must clamp struct view to 32 bytes and strip write access");
    for (Id w = 0; w < 8; ++w) {
        check(ro_pmap.slice(w * 4u, 4u).load_bits() == 0x11110000u + w, "clamped ProbabilisticMap word mismatch");
    }
    reject([&] { (void)ro_pmap.slice(32u, 4u); }, Error::BadArgument);
    reject([&] { ro_pmap.slice(0, 4u).store_bits(0xdeadbeefu); }, Error::Unsupported);
    // Typed null preservation
    values.set_address(0, values.null_address());
    execute_service(pmap_site, values, heap, layouts);
    check(values.is_null_byref(0), "Service::ReadonlyBytes struct path must preserve typed null");
    // Short window (< 32B) must reject OOB
    const auto short_arr = heap.allocate(types.szarray(byte_t), 16);
    values.set_address(0, vm::ManagedAccess::elements(heap.heap(), short_arr, 0, 16));
    reject([&] { execute_service(pmap_site, values, heap, layouts); }, Error::BadArgument);
    // Reference-overlapping window must reject
    const auto obj_arr = heap.allocate(types.szarray(obj_t), 8);
    values.set_address(0, vm::ManagedAccess::elements(heap.heap(), obj_arr, 0, 8));
    reject([&] { execute_service(pmap_site, values, heap, layouts); }, Error::Unsupported);
    // Tampered parameter/result type mismatch -> InternalError
    {
        auto bad_ty = pmap_site;
        bad_ty.binding.parameters[0] = {Kind::ByRef, guid_t};
        values.set_address(0, pmap_acc);
        reject([&] { execute_service(bad_ty, values, heap, layouts); }, Error::InternalError);
    }

    // 3. readonly_bytes::verify (readonly_scalar_helper + raw_inputs + AddressCast) positive & tamper matrix
    {
        const auto pmap_contains = types.entry({core, 0x06003b3bu}); // ProbabilisticMap::Contains(ROS<char>, char)
        const auto& core_img = scope.image(core);
        Id get_ref_off = 0, as_off = 0, helper_off = 0;
        MethodId get_ref_id = 0, as_id = 0, helper_id = 0;
        for (const auto& ins : il::decode(core_img.body(0x06003b3bu).il)) {
            if (ins.code != il::Code::Call) continue;
            const auto target = types.bind_method(pmap_contains, ins.operand);
            const auto tok = types.method(target).definition.token;
            if (tok == 0x06007bafu) { get_ref_off = ins.il_offset; get_ref_id = target; }
            else if (tok == 0x06008362u) { as_off = ins.il_offset; as_id = target; }
            else if (tok == 0x06001ed3u) { helper_off = ins.il_offset; helper_id = target; }
        }
        check(get_ref_id && as_id && helper_id, "expected 0x06003b3b call chain");
        const auto ros_char = types.method(get_ref_id).parameters.front();
        const ir::ValueType char_ref{Kind::ByRef, char_t};
        const ir::ValueType i16_ref{Kind::ByRef, i16_t};
        const ir::ValueType i16_v{Kind::I32, i16_t};
        const ir::ValueType nuint_v{Kind::NativeInt, types.primitive(0x19)};
        const ir::ValueType bool_v{Kind::I32, bool_t};

        ManagedSite s_get{};
        s_get.op = ir::ManagedOp::Call;
        s_get.il_offset = get_ref_off;
        s_get.source = 2;
        s_get.destination = 2;
        s_get.count = 1;
        s_get.binding.symbol = get_ref_id;
        s_get.binding.parameters = {{Kind::Value, ros_char}};
        s_get.binding.value = char_ref;
        s_get.result = char_ref;

        ManagedSite s_ro{};
        s_ro.op = ir::ManagedOp::Call;
        s_ro.il_offset = as_off;
        s_ro.source = 2;
        s_ro.destination = 2;
        s_ro.count = 1;
        s_ro.binding.symbol = as_id;
        s_ro.binding.parameters = {char_ref};
        s_ro.binding.value = i16_ref;
        s_ro.binding.service = static_cast<Id>(Service::ReadonlyBytes);
        s_ro.result = i16_ref;

        ManagedSite s_help{};
        s_help.op = ir::ManagedOp::Call;
        s_help.il_offset = helper_off;
        s_help.source = 2;
        s_help.destination = 2;
        s_help.count = 3;
        s_help.binding.symbol = helper_id;
        s_help.binding.parameters = {i16_ref, i16_v, nuint_v};
        s_help.binding.value = bool_v;
        s_help.result = bool_v;
        s_help.roots = {{2, i16_ref}};

        ir::CheckedMethod cm{};
        cm.argument_count = 2;
        cm.local_count = 0;
        cm.slot_count = 6;
        cm.returns_value = true;
        cm.blocks = {{0, 4, 0}};
        cm.sites = {s_get, s_ro, s_help};
        cm.instructions = {
            {ir::Op::Managed, 2, 0, 1, get_ref_off},
            {ir::Op::Managed, 2, 1, 1, as_off},
            {ir::Op::Managed, 2, 2, 3, helper_off},
            {ir::Op::Ret, 2, 0, 0, helper_off + 5u}
        };
        readonly_bytes::verify(types, pmap_contains, cm);

        // Tamper A: raw un-narrowed GetReference passed directly to scalar helper -> reject!
        {
            auto raw_cm = cm;
            raw_cm.sites = {s_get, s_help};
            raw_cm.instructions = {
                {ir::Op::Managed, 2, 0, 1, get_ref_off},
                {ir::Op::Managed, 2, 1, 3, helper_off},
                {ir::Op::Ret, 2, 0, 0, helper_off + 5u}
            };
            raw_cm.blocks = {{0, 3, 0}};
            reject([&] { readonly_bytes::verify(types, pmap_contains, raw_cm); }, Error::Unsupported);
        }
        // Tamper B: diamond CFG where only one arm narrows -> MAY-raw join must reject!
        {
            ir::CheckedMethod diamond{};
            diamond.argument_count = 2;
            diamond.local_count = 0;
            diamond.slot_count = 6;
            diamond.returns_value = true;
            diamond.sites = {s_get, s_ro, s_help};
            diamond.instructions = {
                {ir::Op::Managed, 2, 0, 1, get_ref_off},         // pc 0 (block 0)
                {ir::Op::Brtrue, 1, 0, 4, get_ref_off + 1u},     // pc 1 -> block 2 (pc 4, un-narrowed!)
                {ir::Op::Managed, 2, 1, 1, as_off},              // pc 2 (block 1, narrowed)
                {ir::Op::Br, 0, 0, 4, as_off + 1u},              // pc 3 -> block 2 (pc 4)
                {ir::Op::Managed, 2, 2, 3, helper_off},          // pc 4 (block 2, join!)
                {ir::Op::Ret, 2, 0, 0, helper_off + 5u}          // pc 5
            };
            diamond.blocks = {{0, 2, 0}, {2, 2, 1}, {4, 2, 2}};
            reject([&] { readonly_bytes::verify(types, pmap_contains, diamond); }, Error::Unsupported);
        }
        // Tamper C: missing root on tracked ByRef -> reject!
        {
            auto no_root = cm;
            no_root.sites[2].roots.clear();
            reject([&] { readonly_bytes::verify(types, pmap_contains, no_root); }, Error::Unsupported);
        }
        // Tamper D: shifted il_offset on helper call -> reject!
        {
            auto bad_off = cm;
            ++bad_off.sites[2].il_offset;
            ++bad_off.instructions[2].il_offset;
            reject([&] { readonly_bytes::verify(types, pmap_contains, bad_off); }, Error::Unsupported);
        }
        // Tamper E: AddressCast with readonly_byref=true clears raw, readonly_byref=false rejects!
        {
            ir::CheckedMethod cast_cm{};
            cast_cm.argument_count = 2;
            cast_cm.local_count = 0;
            cast_cm.slot_count = 5;
            cast_cm.returns_value = true;
            ManagedSite s_cast{};
            s_cast.op = ir::ManagedOp::AddressCast;
            s_cast.il_offset = as_off;
            s_cast.source = 2;
            s_cast.destination = 2;
            s_cast.count = 1;
            s_cast.result = {Kind::ByRef, char_t, true};
            ManagedSite s_ld{};
            s_ld.op = ir::ManagedOp::LoadIndirect;
            s_ld.il_offset = helper_off;
            s_ld.source = 2;
            s_ld.destination = 2;
            s_ld.count = 1;
            s_ld.result = {Kind::I32, char_t};
            cast_cm.sites = {s_get, s_cast, s_ld};
            cast_cm.instructions = {
                {ir::Op::Managed, 2, 0, 1, get_ref_off},
                {ir::Op::Managed, 2, 1, 1, as_off},
                {ir::Op::Managed, 2, 2, 1, helper_off},
                {ir::Op::Ret, 2, 0, 0, helper_off + 2u}
            };
            cast_cm.blocks = {{0, 4, 0}};
            readonly_bytes::verify(types, pmap_contains, cast_cm);
            cast_cm.sites[1].result.readonly_byref = false;
            reject([&] { readonly_bytes::verify(types, pmap_contains, cast_cm); }, Error::Unsupported);
        }
    }

    // 4. Char -> UInt16 String interior view (0x060009c1) + widening rejection (#407 Patch #2)
    {
        const auto get_u16 = types.entry({core, 0x060009c1u}); // String::GetRawStringDataAsUInt16
        const auto as_c_u16 = resolve(types, get_u16, 6u);
        ManagedSite c_u16_site{};
        c_u16_site.op = ir::ManagedOp::Call;
        c_u16_site.il_offset = 6u;
        c_u16_site.source = 0;
        c_u16_site.destination = 0;
        c_u16_site.count = 1;
        c_u16_site.binding.symbol = as_c_u16;
        c_u16_site.binding.parameters = {{Kind::ByRef, char_t}};
        c_u16_site.binding.value = {Kind::ByRef, u16_t};
        c_u16_site.binding.service = static_cast<Id>(Service::ReinterpretByRef);
        c_u16_site.result = c_u16_site.binding.value;
        check(is_string_byte_view(types, get_u16, c_u16_site.binding, 6u),
              "GetRawStringDataAsUInt16 must match is_string_byte_view");
        check(!is_string_byte_view(types, get_u16, c_u16_site.binding, 7u),
              "shifted offset must reject is_string_byte_view");
        const auto c_arr = heap.allocate(types.szarray(char_t), 2);
        const auto c_acc = vm::ManagedAccess::elements(heap.heap(), c_arr, 0, 2);
        values.set_address(0, c_acc.read_only());
        execute_service(c_u16_site, values, heap, layouts);
        check(values.address(0).size_bytes() == 4u && !values.address(0).writable_storage(),
              "ReinterpretByRef char->uint16 must preserve bounds and readonly");
        // Widening byte->uint16 via ReinterpretByRef must reject!
        const auto bad_widen_caller = types.entry({core, 0x06003386u}); // CharUnicodeInfo::ToUpper(uint)
        const auto as_b_u16 = resolve(types, bad_widen_caller, 0x20u);
        auto bad_reinterp = c_u16_site;
        bad_reinterp.binding.symbol = as_b_u16;
        bad_reinterp.binding.parameters = {{Kind::ByRef, byte_t}};
        values.set_address(0, c_acc.read_only());
        reject([&] { execute_service(bad_reinterp, values, heap, layouts); }, Error::InternalError);
    }

    // 5. ManagedAccess::string_terminated_units empty-string 4B zero-padded window (#403 Part A / #415)
    {
        const auto empty_str = heap.empty_string();
        check(heap.heap().data(empty_str).size == 6u, "empty string physical size must stay 6");
        const auto term = vm::ManagedAccess::string_terminated_units(heap.heap(), empty_str);
        check(term.size_bytes() == 4u && !term.writable_storage(), "empty terminated view must be 4B read-only");
        check(term.slice(0, 2).load_bits() == 0 && term.slice(2, 2).load_bits() == 0 &&
              term.slice(0, 4).load_bits() == 0 && term.slice(3, 1).load_bits() == 0,
              "empty terminated reads within [0..4) must return 0");
        reject([&] { (void)term.slice(4, 2); }, Error::BadArgument);
        reject([&] { term.slice(0, 2).store_bits(1); }, Error::Unsupported);
        reject([&] { term.check_return(); }, Error::Unsupported);
        reject([&] { (void)term.load_reference(); }, Error::Unsupported);
        const auto dst_arr = heap.allocate(types.szarray(byte_t), 4);
        const auto dst_acc = vm::ManagedAccess::elements(heap.heap(), dst_arr, 0, 4);
        reject([&] { dst_acc.copy_from(term); }, Error::Unsupported);
        check(heap.heap().data(empty_str).size == 6u, "empty string physical size must remain 6");
    }

    // 6. Service::ReadonlyByteWiden (CharUnicodeInfo::ToUpper 0x06003385 IL_0011, #390/#416)
    {
        const auto toupper_char = types.entry({core, 0x06003385u});
        const auto as_b_i16 = resolve(types, toupper_char, 0x11u);
        ManagedSite widen{};
        widen.op = ir::ManagedOp::Call;
        widen.il_offset = 0x11u;
        widen.source = 0;
        widen.destination = 0;
        widen.count = 1;
        widen.binding.symbol = as_b_i16;
        widen.binding.parameters = {{Kind::ByRef, byte_t}};
        widen.binding.value = {Kind::ByRef, i16_t};
        widen.binding.service = static_cast<Id>(Service::ReadonlyByteWiden);
        widen.result = widen.binding.value;
        widen.roots = {{0, {Kind::ByRef, byte_t}}};
        check(readonly_bytes::readonly_byte_widen_view(types, toupper_char, widen.binding, widen.il_offset),
              "0x06003385 IL_0011 must pass readonly_byte_widen_view");
        check(readonly_bytes::valid_readonly_byte_widen(types, toupper_char, widen),
              "0x06003385 IL_0011 must pass valid_readonly_byte_widen");
        validate_restricted_site(types, toupper_char, widen);

        // Runtime execution: strips write rights, preserves bytes & typed null
        const auto b_arr = heap.allocate(types.szarray(byte_t), 8);
        const auto b_acc = vm::ManagedAccess::elements(heap.heap(), b_arr, 0, 8);
        b_acc.slice(0, 2).store_bits(0x4321u);
        values.set_address(0, b_acc);
        execute_service(widen, values, heap, layouts);
        const auto ro_w = values.address(0);
        check(!ro_w.writable_storage() && ro_w.size_bytes() == 8u &&
              ro_w.slice(0, 2).load_bits() == 0x4321u,
              "ReadonlyByteWiden must return read-only view preserving data");
        reject([&] { ro_w.slice(0, 2).store_bits(1u); }, Error::Unsupported);
        values.set_address(0, values.null_address());
        execute_service(widen, values, heap, layouts);
        check(values.is_null_byref(0), "ReadonlyByteWiden must preserve typed null");

        // Runtime security rejections: contains_reference, staged_zero_window, non-byte source
        values.set_address(0, vm::ManagedAccess::elements(heap.heap(), obj_arr, 0, 8));
        reject([&] { execute_service(widen, values, heap, layouts); }, Error::Unsupported);
        values.set_address(0, values.view(vm::ManagedAccess::elements(heap.heap(), obj_arr, 0, 8)).stage_zero_window(layouts.storage(obj_t)));
        reject([&] { execute_service(widen, values, heap, layouts); }, Error::Unsupported);

        // Tamper controls
        auto bad_w = widen;
        ++bad_w.il_offset;
        check(!readonly_bytes::valid_readonly_byte_widen(types, toupper_char, bad_w), "shifted widen rejected");
        reject([&] { validate_restricted_site(types, toupper_char, bad_w); }, Error::Unsupported);
        bad_w = widen;
        bad_w.binding.service = static_cast<Id>(Service::ReadonlyBytes);
        reject([&] { validate_restricted_site(types, toupper_char, bad_w); }, Error::Unsupported);
        bad_w = widen;
        bad_w.binding.host_callback = true;
        reject([&] { validate_restricted_site(types, toupper_char, bad_w); }, Error::Unsupported);
        bad_w = widen;
        bad_w.roots.clear();
        reject([&] { validate_restricted_site(types, toupper_char, bad_w); }, Error::Unsupported);
    }

    // 7. Service::ArrayElementReinterpret runtime + #459 T2 canonical-bool & float isolation matrix
    {
        const auto unsafe_def = scope.find_type(core, "System.Runtime.CompilerServices", "Unsafe");
        const auto unsafe_t = types.bind_type_token(make_sep_any, unsafe_def.token);
        const auto dow_t = types.bind_type_token(make_sep_any, scope.find_type(core, "System", "DayOfWeek").token);
        auto make_reinterp = [&](Id target_t) {
            const auto sym = types.instantiate_method(unsafe_t, 0x06008362u, {byte_t, target_t});
            ManagedSite s{};
            s.op = ir::ManagedOp::Call;
            s.source = 0;
            s.destination = 0;
            s.count = 1;
            s.binding.symbol = sym;
            s.binding.parameters = {{Kind::ByRef, byte_t}};
            s.binding.value = {Kind::ByRef, target_t};
            s.binding.service = static_cast<Id>(Service::ArrayElementReinterpret);
            s.result = s.binding.value;
            return s;
        };

        // Positive exact same-type (int[], float[], double[]) -> preserves WRITABLE storage!
        const auto i32_arr = heap.allocate(types.szarray(i32_t), 3);
        const auto i32_acc = vm::ManagedAccess::elements(heap.heap(), i32_arr, 0, 3);
        i32_acc.slice(0, 4).store_bits(0x11223344u);
        values.set_address(0, i32_acc);
        execute_service(make_reinterp(i32_t), values, heap, layouts);
        check(values.address(0).writable_storage() && values.address(0).size_bytes() == 12u &&
              values.address(0).slice(0, 4).load_bits() == 0x11223344u,
              "same-type int[] reinterpret must preserve writability");

        const auto f32_arr = heap.allocate(types.szarray(f32_t), 2);
        const auto f32_acc = vm::ManagedAccess::elements(heap.heap(), f32_arr, 0, 2);
        values.set_address(0, f32_acc);
        execute_service(make_reinterp(f32_t), values, heap, layouts);
        check(values.address(0).writable_storage() && values.address(0).size_bytes() == 8u,
              "same-type float[] reinterpret must preserve writability");

        const auto f64_arr = heap.allocate(types.szarray(f64_t), 2);
        const auto f64_acc = vm::ManagedAccess::elements(heap.heap(), f64_arr, 0, 2);
        values.set_address(0, f64_acc);
        execute_service(make_reinterp(f64_t), values, heap, layouts);
        check(values.address(0).writable_storage() && values.address(0).size_bytes() == 16u,
              "same-type double[] reinterpret must preserve writability");

        // Positive cross-type integral/enum/bool->byte -> strips write rights (.read_only())!
        const auto bool_arr = heap.allocate(types.szarray(bool_t), 4);
        const auto bool_acc = vm::ManagedAccess::elements(heap.heap(), bool_arr, 0, 4);
        bool_acc.slice(1, 1).store_bits(1u);
        values.set_address(0, bool_acc);
        execute_service(make_reinterp(byte_t), values, heap, layouts);
        check(!values.address(0).writable_storage() && values.address(0).slice(1, 1).load_bits() == 1u,
              "bool[] -> byte& reinterpret must be read-only");

        const auto dow_arr = heap.allocate(types.szarray(dow_t), 3);
        const auto dow_acc = vm::ManagedAccess::elements(heap.heap(), dow_arr, 0, 3);
        dow_acc.slice(4, 4).store_bits(5u);
        values.set_address(0, dow_acc);
        execute_service(make_reinterp(i32_t), values, heap, layouts);
        check(!values.address(0).writable_storage() && values.address(0).slice(4, 4).load_bits() == 5u,
              "DayOfWeek[] -> int& reinterpret must be read-only");

        values.set_address(0, i32_acc);
        execute_service(make_reinterp(u32_t), values, heap, layouts);
        check(!values.address(0).writable_storage() && values.address(0).size_bytes() == 12u,
              "int[] -> uint& cross-sign reinterpret must be read-only");

        // #459 T2 canonical-bool guard: byte[] -> bool& and sbyte[] -> bool& MUST REJECT!
        const auto b4_arr = heap.allocate(types.szarray(byte_t), 4);
        const auto b4_acc = vm::ManagedAccess::elements(heap.heap(), b4_arr, 0, 4);
        values.set_address(0, b4_acc);
        reject([&] { execute_service(make_reinterp(bool_t), values, heap, layouts); }, Error::Unsupported);
        const auto sb_arr = heap.allocate(types.szarray(sbyte_t), 4);
        values.set_address(0, vm::ManagedAccess::elements(heap.heap(), sb_arr, 0, 4));
        reject([&] { execute_service(make_reinterp(bool_t), values, heap, layouts); }, Error::Unsupported);

        // Float isolation: int[] <-> float[] and long[] <-> double[] MUST REJECT!
        values.set_address(0, i32_acc);
        reject([&] { execute_service(make_reinterp(f32_t), values, heap, layouts); }, Error::Unsupported);
        values.set_address(0, f32_acc);
        reject([&] { execute_service(make_reinterp(i32_t), values, heap, layouts); }, Error::Unsupported);
        const auto i64_arr = heap.allocate(types.szarray(i64_t), 2);
        values.set_address(0, vm::ManagedAccess::elements(heap.heap(), i64_arr, 0, 2));
        reject([&] { execute_service(make_reinterp(f64_t), values, heap, layouts); }, Error::Unsupported);
        values.set_address(0, f64_acc);
        reject([&] { execute_service(make_reinterp(i64_t), values, heap, layouts); }, Error::Unsupported);

        // Size mismatch, partial array slice, non-array box, object[], null, staged_zero_window -> REJECT!
        values.set_address(0, b4_acc);
        reject([&] { execute_service(make_reinterp(i32_t), values, heap, layouts); }, Error::Unsupported);
        values.set_address(0, vm::ManagedAccess::elements(heap.heap(), i32_arr, 1, 2));
        reject([&] { execute_service(make_reinterp(i32_t), values, heap, layouts); }, Error::Unsupported);
        const auto dow_box = heap.allocate(dow_t);
        values.set_address(0, vm::ManagedAccess::payload(heap.heap(), dow_box));
        reject([&] { execute_service(make_reinterp(i32_t), values, heap, layouts); }, Error::Unsupported);
        values.set_address(0, vm::ManagedAccess::elements(heap.heap(), obj_arr, 0, 8));
        reject([&] { execute_service(make_reinterp(i64_t), values, heap, layouts); }, Error::Unsupported);
        values.set_address(0, values.null_address());
        reject([&] { execute_service(make_reinterp(i32_t), values, heap, layouts); }, Error::Unsupported);
        values.set_address(0, values.view(vm::ManagedAccess::elements(heap.heap(), obj_arr, 0, 8)).stage_zero_window(layouts.storage(obj_t)));
        reject([&] { execute_service(make_reinterp(i32_t), values, heap, layouts); }, Error::Unsupported);

        // 9. EnumIntegerView (#449/#459 T3b): exact width + signed/unsigned (code | 1)
        const auto ro_box = vm::ManagedAccess::payload(heap.heap(), dow_box).read_only();
        const auto make_enum_view = [&](Id target_t) {
            ManagedSite es{};
            es.op = ir::ManagedOp::Call;
            es.source = 0;
            es.destination = 0;
            es.count = 1;
            es.binding.symbol = types.instantiate_method(unsafe_t, 0x06008362u, {byte_t, target_t});
            es.binding.parameters = {{Kind::ByRef, byte_t}};
            es.binding.value = {Kind::ByRef, target_t};
            es.binding.service = static_cast<Id>(Service::EnumIntegerView);
            es.result = es.binding.value;
            return es;
        };
        values.set_address(0, ro_box);
        execute_service(make_enum_view(i32_t), values, heap, layouts);
        check(!values.address(0).writable_storage() && values.address(0).size_bytes() == 4u,
              "EnumIntegerView DayOfWeek -> int32& must pass");
        values.set_address(0, ro_box);
        execute_service(make_enum_view(u32_t), values, heap, layouts);
        check(!values.address(0).writable_storage() && values.address(0).size_bytes() == 4u,
              "EnumIntegerView DayOfWeek -> uint32& (code|1) must pass");
        for (const auto bad_t : {byte_t, i16_t, u16_t, i64_t, u64_t, bool_t, f32_t}) {
            values.set_address(0, ro_box);
            reject([&] { execute_service(make_enum_view(bad_t), values, heap, layouts); }, Error::Unsupported);
        }
        values.set_address(0, vm::ManagedAccess::payload(heap.heap(), dow_box)); // writable -> reject!
        reject([&] { execute_service(make_enum_view(i32_t), values, heap, layouts); }, Error::Unsupported);
    }

    // 8. Service::ByteDistance (Overlaps<T> #445/#489) + readonly_bytes::verify identity mask
    {
        const auto mem_ext = types.bind_type_token(
            make_sep_any, scope.find_type(core, "System", "MemoryExtensions").token);
        const auto overlaps_i32 = types.instantiate_method(mem_ext, 0x060019e9u, {i32_t});
        const auto overlaps_str = types.instantiate_method(mem_ext, 0x060019e9u, {str_t});
        const auto seq_eq_i32 = types.instantiate_method(mem_ext, 0x060019c6u, {i32_t});
        const auto byte_off_i32 = resolve(types, overlaps_i32, 0x20u);
        const auto byte_off_str = resolve(types, overlaps_str, 0x20u);
        const ir::ValueType i32_ref{Kind::ByRef, i32_t};
        const ir::ValueType str_ref{Kind::ByRef, str_t};
        const ir::ValueType nint_v{Kind::NativeInt, nint_t};

        ManagedSite good = site(types, byte_off_i32, Service::ByteDistance,
                                {i32_ref, i32_ref}, nint_v, overlaps_i32);
        good.il_offset = 0x20u;
        good.source = 0;
        good.destination = 0;
        validate_restricted_site(types, overlaps_i32, good);

        // 6-way validate_restricted_site tamper matrix
        auto bad = good;
        bad.il_offset = 0x15u;
        reject([&] { validate_restricted_site(types, overlaps_i32, bad); }, Error::Unsupported);
        bad = good;
        bad.result = {Kind::I32, i32_t};
        bad.binding.value = bad.result;
        reject([&] { validate_restricted_site(types, overlaps_i32, bad); }, Error::Unsupported);
        bad = good;
        bad.binding.parameters[1] = str_ref;
        reject([&] { validate_restricted_site(types, overlaps_i32, bad); }, Error::Unsupported);
        bad = good;
        bad.destination = 1;
        reject([&] { validate_restricted_site(types, overlaps_i32, bad); }, Error::Unsupported);
        reject([&] { validate_restricted_site(types, seq_eq_i32, good); }, Error::Unsupported);

        ManagedSite good_str = site(types, byte_off_str, Service::ByteDistance,
                                    {str_ref, str_ref}, nint_v, overlaps_str);
        good_str.il_offset = 0x20u;
        good_str.source = 0;
        good_str.destination = 0;
        validate_restricted_site(types, overlaps_str, good_str);

        // Runtime ByteDistance: same-root (+/-), distinct-root INT64_MIN, null & zero_only reject
        const auto a1 = heap.allocate(types.szarray(i32_t), 4);
        const auto a2 = heap.allocate(types.szarray(i32_t), 4);
        const auto p0 = vm::ManagedAccess::elements(heap.heap(), a1, 0, 4);
        const auto p2 = vm::ManagedAccess::elements(heap.heap(), a1, 2, 2);
        const auto q0 = vm::ManagedAccess::elements(heap.heap(), a2, 0, 4);
        values.set_address(0, p0);
        values.set_address(1, p2);
        execute_service(good, values, heap, layouts);
        check(values.load_bits(0) == 8u, "ByteDistance +8");
        values.set_address(0, p2);
        values.set_address(1, p0);
        execute_service(good, values, heap, layouts);
        check(values.load_bits(0) == (UINT64_C(0) - 8u), "ByteDistance -8");
        values.set_address(0, p0);
        values.set_address(1, q0);
        execute_service(good, values, heap, layouts);
        check(values.load_bits(0) == (std::uint64_t{1} << 63), "ByteDistance distinct root sentinel");
        values.set_address(0, values.null_address());
        values.set_address(1, p0);
        reject([&] { execute_service(good, values, heap, layouts); }, Error::Unsupported);
        values.set_address(0, values.view(vm::ManagedAccess::elements(heap.heap(), obj_arr, 0, 8)).stage_zero_window(layouts.storage(obj_t)));
        values.set_address(1, p0);
        reject([&] { execute_service(good, values, heap, layouts); }, Error::Unsupported);

        // readonly_bytes::verify identity mask: GetReference<string> allowed on ByteDistance,
        // rejected on LoadIndirect / AddInt32!
        const auto& core_img = scope.image(core);
        Id get_ref_off = 0;
        MethodId get_ref_id = 0;
        for (const auto& ins : il::decode(core_img.body(0x060019e9u).il)) {
            if (ins.code != il::Code::Call) continue;
            const auto target = types.bind_method(overlaps_str, ins.operand);
            if (types.method(target).definition.token == 0x06007bafu) {
                get_ref_off = ins.il_offset;
                get_ref_id = target;
                break;
            }
        }
        check(get_ref_id != 0, "expected GetReference<string> in Overlaps<string>");
        const auto ros_str = types.method(get_ref_id).parameters.front();
        ManagedSite s_get{};
        s_get.op = ir::ManagedOp::Call;
        s_get.il_offset = get_ref_off;
        s_get.source = 2;
        s_get.destination = 2;
        s_get.count = 1;
        s_get.binding.symbol = get_ref_id;
        s_get.binding.parameters = {{Kind::Value, ros_str}};
        s_get.binding.value = str_ref;
        s_get.result = str_ref;
        auto s_dist = good_str;
        s_dist.source = 2;
        s_dist.destination = 2;
        s_dist.count = 2;
        ir::CheckedMethod id_cm{};
        id_cm.argument_count = 2;
        id_cm.slot_count = 5;
        id_cm.returns_value = true;
        id_cm.sites = {s_get, s_get, s_dist};
        id_cm.sites[1].source = 3;
        id_cm.sites[1].destination = 3;
        id_cm.instructions = {
            {ir::Op::Managed, 2, 0, 1, get_ref_off},
            {ir::Op::Managed, 3, 1, 1, get_ref_off},
            {ir::Op::Managed, 2, 2, 2, 0x20u},
            {ir::Op::Ret, 2, 0, 0, 0x25u}
        };
        id_cm.blocks = {{0, 4, 0}};
        readonly_bytes::verify(types, overlaps_str, id_cm);

        // Tamper: feeding identity ref (GetReference<string>) into LoadIndirect -> reject!
        {
            ir::CheckedMethod bad_ld{};
            bad_ld.argument_count = 2;
            bad_ld.slot_count = 4;
            bad_ld.returns_value = true;
            ManagedSite s_ld{};
            s_ld.op = ir::ManagedOp::LoadIndirect;
            s_ld.il_offset = 0x20u;
            s_ld.source = 2;
            s_ld.destination = 2;
            s_ld.count = 1;
            s_ld.result = {Kind::Ref, str_t};
            bad_ld.sites = {s_get, s_ld};
            bad_ld.instructions = {
                {ir::Op::Managed, 2, 0, 1, get_ref_off},
                {ir::Op::Managed, 2, 1, 1, 0x20u},
                {ir::Op::Ret, 2, 0, 0, 0x22u}
            };
            bad_ld.blocks = {{0, 3, 0}};
            reject([&] { readonly_bytes::verify(types, overlaps_str, bad_ld); }, Error::Unsupported);
        }
    }

    // 10. validate_string_construction FieldId/TypeId vs MethodId symbol collision (#538/#539)
    {
        const auto replace_id = types.entry({core, 0x06000a25u}); // String::Replace(char, char)
        const auto& core_img = scope.image(core);
        Id alloc_off = 0;
        MethodId alloc_id = 0;
        for (const auto& ins : il::decode(core_img.body(0x06000a25u).il)) {
            if (ins.code == il::Code::Call && concat_allocator(types, replace_id, ins.il_offset)) {
                alloc_off = ins.il_offset;
                alloc_id = types.bind_method(replace_id, ins.operand);
                break;
            }
        }
        check(alloc_id != 0, "expected FastAllocateString call in 0x06000a25");
        const auto sibling_id = types.entry({core, 0x06003385u}); // CharUnicodeInfo::ToUpper(char)
        const ir::ValueType str_ref{Kind::Ref, str_t};

        // Minimal valid allocator wrapper body marking `alloc_id` as the FastAllocateString MethodId.
        ir::CheckedMethod alloc_body{};
        alloc_body.argument_count = 1;
        alloc_body.slot_count = 2;
        alloc_body.returns_value = true;
        ManagedSite fast_alloc_site{};
        fast_alloc_site.op = ir::ManagedOp::Call;
        fast_alloc_site.il_offset = 14u;
        fast_alloc_site.binding.service = static_cast<Id>(Service::FastAllocateString);
        alloc_body.sites = {fast_alloc_site};

        // Valid allocating caller body: calls FastAllocateString -> optional colliding site -> Return.
        auto make_caller_body = [&](const ManagedSite* extra_site) {
            ir::CheckedMethod cm{};
            cm.argument_count = 2;
            cm.slot_count = 6;
            cm.returns_value = true;
            ManagedSite s_alloc{};
            s_alloc.op = ir::ManagedOp::Call;
            s_alloc.il_offset = alloc_off;
            s_alloc.source = 2;
            s_alloc.destination = 2;
            s_alloc.count = 1;
            s_alloc.binding.symbol = alloc_id;
            s_alloc.binding.value = str_ref;
            s_alloc.result = str_ref;
            ManagedSite s_ret{};
            s_ret.op = ir::ManagedOp::Return;
            s_ret.il_offset = alloc_off + 10u;
            s_ret.source = 2;
            s_ret.destination = 2;
            s_ret.count = 1;
            s_ret.result = str_ref;
            if (extra_site) {
                cm.sites = {s_alloc, *extra_site, s_ret};
                cm.instructions = {
                    {ir::Op::Managed, 2, 0, 1, alloc_off},
                    {ir::Op::Managed, extra_site->source, 1, extra_site->count, extra_site->il_offset},
                    {ir::Op::Managed, 2, 2, 1, alloc_off + 10u}
                };
            } else {
                cm.sites = {s_alloc, s_ret};
                cm.instructions = {
                    {ir::Op::Managed, 2, 0, 1, alloc_off},
                    {ir::Op::Managed, 2, 1, 1, alloc_off + 10u}
                };
            }
            cm.blocks = {{0, static_cast<Id>(cm.instructions.size()), 0}};
            return cm;
        };

        // All 15 FieldId Call services + 1 TypeId CallVirt service with binding.symbol == alloc_id
        // MUST pass in BOTH sibling method (:471) AND post-allocation body (:330)!
        const Service field_call_services[] = {
            Service::RvaFieldAddress, Service::FieldSpanData, Service::InitializeArrayData,
            Service::RawObjectData, Service::ArrayLength, Service::ArrayComponentSize,
            Service::ArrayPayload, Service::CloneBaseSize, Service::CloneLength, Service::CloneStride,
            Service::MetadataFlags, Service::RuntimeTypeCachePresent, Service::RuntimeTypeCacheView,
            Service::RuntimeTypeParentEnumTag, Service::ArrayElementTypeId
        };
        auto check_collision_allowed = [&](ir::ManagedOp op, Service svc) {
            ManagedSite collide{};
            collide.op = op;
            collide.il_offset = alloc_off + 5u;
            collide.source = 3;
            collide.destination = 3;
            collide.count = 1;
            collide.binding.symbol = alloc_id; // deliberate numeric FieldId/TypeId == MethodId collision!
            collide.binding.service = static_cast<Id>(svc);
            collide.binding.value = {Kind::I32, i32_t};
            collide.result = collide.binding.value;
            // (a) Sibling method (:471 path)
            {
                const auto caller_cm = make_caller_body(nullptr);
                ir::CheckedMethod sib_cm{};
                sib_cm.argument_count = 1;
                sib_cm.slot_count = 5;
                sib_cm.returns_value = true;
                sib_cm.sites = {collide};
                sib_cm.instructions = {
                    {ir::Op::Managed, 3, 0, 1, collide.il_offset},
                    {ir::Op::Ret, 3, 0, 0, collide.il_offset + 5u}
                };
                sib_cm.blocks = {{0, 2, 0}};
                validate_string_construction(types, {{alloc_id, &alloc_body},
                                                     {replace_id, &caller_cm},
                                                     {sibling_id, &sib_cm}});
            }
            // (b) Inside allocating method post-allocation body (:330 path)
            {
                const auto caller_cm = make_caller_body(&collide);
                validate_string_construction(types, {{alloc_id, &alloc_body},
                                                     {replace_id, &caller_cm}});
            }
        };
        for (const auto svc : field_call_services) {
            check_collision_allowed(ir::ManagedOp::Call, svc);
        }
        check_collision_allowed(ir::ManagedOp::CallVirt, Service::ArrayTypeMismatch);

        // Anti-tamper controls: method-bearing services, Managed, LoadFunction, and wrong-op pairings MUST REJECT!
        auto check_collision_rejected = [&](ir::ManagedOp op, Service svc) {
            ManagedSite bad{};
            bad.op = op;
            bad.il_offset = alloc_off + 5u;
            bad.source = 3;
            bad.destination = 3;
            bad.count = 1;
            bad.binding.symbol = alloc_id;
            bad.binding.service = static_cast<Id>(svc);
            bad.binding.value = str_ref;
            bad.result = str_ref;
            const auto caller_cm = make_caller_body(nullptr);
            ir::CheckedMethod sib_cm{};
            sib_cm.argument_count = 1;
            sib_cm.slot_count = 5;
            sib_cm.returns_value = true;
            sib_cm.sites = {bad};
            sib_cm.instructions = {
                {ir::Op::Managed, 3, 0, 1, bad.il_offset},
                {ir::Op::Ret, 3, 0, 0, bad.il_offset + 5u}
            };
            sib_cm.blocks = {{0, 2, 0}};
            reject([&] {
                validate_string_construction(types, {{alloc_id, &alloc_body},
                                                     {replace_id, &caller_cm},
                                                     {sibling_id, &sib_cm}});
            }, Error::Unsupported);
        };
        check_collision_rejected(ir::ManagedOp::Call, Service::Managed);
        check_collision_rejected(ir::ManagedOp::Call, Service::Collect);
        check_collision_rejected(ir::ManagedOp::Call, Service::ReadonlyBytes);
        check_collision_rejected(ir::ManagedOp::LoadFunction, Service::RvaFieldAddress);
        check_collision_rejected(ir::ManagedOp::LoadVirtualFunction, Service::ArrayTypeMismatch);
        check_collision_rejected(ir::ManagedOp::CallVirt, Service::RvaFieldAddress);
        check_collision_rejected(ir::ManagedOp::Call, Service::ArrayTypeMismatch);
    }
    (void)user_root;
}

void verify(types::InstantiationTable& types) {
    const auto root = types.scope().image(0).resolve_i32("Nova.Tests.KernelCases", "Fill", "i32(i32)");
    const auto fill = resolve(types, types.entry({0, root}), 0x28);
    const auto cell = types.method(fill).arguments.at(0);
    const auto node = types.type(cell).arguments.at(0);
    const auto array_type = types.szarray(cell);
    const auto span_fill = resolve(types, fill, 0x77);
    const auto helper = resolve(types, span_fill, 0x0e);
    const ir::ValueType byref{Kind::ByRef, cell};
    const auto data = site(types, resolve(types, fill, 0x61), Service::ArrayData,
                           {{Kind::Ref, array_type}}, byref);
    const auto add = site(types, resolve(types, fill, 0x68), Service::AddNativeInt,
                          {byref, {Kind::NativeInt, types.primitive(0x18)}}, byref);
    // These two additional CoreLib MethodSpec rows were read independently
    // from the pinned module. Both use the enclosing generic argument !!0.
    const auto add_i32 = site(types, types.bind_method(fill, 0x2b000079), Service::AddInt32,
                              {byref, {Kind::I32, types.primitive(8)}}, byref);
    const auto add_uint = site(types, types.bind_method(fill, 0x2b000509), Service::AddNativeUInt,
                               {byref, {Kind::NativeInt, types.primitive(0x19)}}, byref);
    const auto contains = site(types, resolve(types, helper, 0), Service::ContainsReferences,
                               {}, {Kind::I32, types.primitive(2)});
    const auto vector = site(types, resolve(types, helper, 0x0a), Service::VectorAcceleration,
                             {}, {Kind::I32, types.primitive(2)});

    types::LayoutTable layouts(types);
    vm::ManagedHeap heap(types, layouts);
    vm::CallStack stack(2, 8);
    stack.enter({1, root, 4, 0}, nullptr, 0);
    vm::ManagedValues values(stack, heap.heap());
    values.push();
    const auto invoke = [&](const ManagedSite& call) { execute_service(call, values, heap, layouts); };
    invoke(contains);
    check(values.load_bits(0) == 1, "cell has references");
    invoke(vector);
    check(values.load_bits(0) == 0, "no SIMD in current profile");
    values.set_reference(0, {});
    bool faulted = false;
    try {
        invoke(data);
    } catch (const vm::ObjectFault& fault) {
        faulted = fault.kind == vm::FaultKind::NullReference;
    }
    check(faulted, "null array data");
    values.set_reference(0, heap.allocate(types.szarray(types.primitive(8)), 4));
    reject([&] { invoke(data); }, Error::Unsupported);
    values.set_reference(0, heap.allocate(array_type, 0));
    invoke(data);
    check(values.address(0).size_bytes() == 0, "empty array address");
    values.set_bits(1, 1);
    reject([&] { invoke(add); }, Error::BadArgument);

    const auto array = heap.allocate(array_type, 4);
    const auto object = heap.allocate(node);
    values.set_reference(0, array);
    invoke(data);
    invoke(add);
    check(values.address(0).size_bytes() == 24, "remaining range after one cell");
    values.address(0).slice(0, 8).store_reference(object);
    values.set_bits(1, 3);
    invoke(add);
    check(values.address(0).size_bytes() == 0, "one past end");
    const auto stats = heap.heap().collect_from([&](auto visit) {
        values.visit_roots([&](std::uintptr_t address, std::uint64_t generation) {
            visit(gc::ObjectRef{address, generation});
        });
    });
    check(stats.objects_marked == 2 && stats.roots == 1 && heap.heap().alive(array) &&
          heap.heap().alive(object), "only one-past owner keeps both objects alive");
    values.set_bits(1, std::uint64_t{0} - 3);
    invoke(add);
    check(values.address(0).slice(0, 8).load_reference() == object, "negative displacement");
    values.set_bits(1, std::uint64_t{1} << 63);
    reject([&] { invoke(add); }, Error::Unsupported);
    check(values.address(0).size_bytes() == 24, "destination modified on error");
    values.set_bits(1, UINT32_MAX);
    invoke(add_i32);
    check(values.address(0).size_bytes() == 32, "int32 sign extension");
    values.set_bits(1, UINT64_MAX);
    reject([&] { invoke(add_uint); }, Error::Unsupported);
    values.set_bits(1, 1);
    invoke(add_uint);
    check(values.address(0).slice(0, 8).load_reference() == object, "native unsigned stride");
    values.set_address(0, values.address(0).read_only());
    values.set_bits(1, 1);
    invoke(add);
    reject([&] { values.address(0).slice(0, 8).store_reference(object); }, Error::Unsupported);
    verify_unaligned(heap, values, array);
    verify_comparison(heap, values, array);
    verify_byte_view(heap, values);
    verify_query_budget(heap);
    verify_inline(heap, values, object);
    verify_bitwise(heap, values, fill);
    verify_monitor(heap, values, object);
    verify_math_sqrt(heap, values);
    verify_wave3_services(heap, values, array_type);
    verify_wave4_services(heap, values, types.entry({0, root}));
    verify_wave5_services(heap, values, types.entry({0, root}));
    verify_wave6_services(heap, values, types.entry({0, root}));
    values.discard();
    stack.discard();
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 5, "usage: managed_services_test KernelCases.dll CoreLib.dll Runtime.dll Collections.dll");
        const metadata::CliImage user(bytes(read(argv[1])));
        const FrameworkInput core(bytes(read(argv[2])), "win-x64", FrameworkRole::CoreLib);
        const FrameworkInput runtime(bytes(read(argv[3])), "win-x64", FrameworkRole::Runtime);
        const FrameworkInput collections(bytes(read(argv[4])), "win-x64", FrameworkRole::Collections);
        const types::BindingScope scope({&user, &core.image(), &runtime.image(), &collections.image()},
                                        {&core, &runtime, &collections});
        types::InstantiationTable instances(scope);
        verify(instances);
        std::puts("Managed service unit tests OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s (token %08x)\n", failure.reason, failure.token);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
