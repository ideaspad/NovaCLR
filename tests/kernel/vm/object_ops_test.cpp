#include "vm/object_ops.h"

#include "il/decode.h"
#include "ir/checked.h"
#include "loader/framework_input.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::vm;
using ir::Kind;
using Op = ir::ManagedOp;
using Id = std::uint32_t;

void check(bool success, int line) {
    if (!success) {
        throw line;
    }
}

#define CHECK(expr) check((expr), __LINE__)

std::vector<std::uint8_t> read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    CHECK(size > 0 && size <= UINT32_MAX);
    std::vector<std::uint8_t> result(static_cast<std::size_t>(size));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(result.data()), static_cast<std::streamsize>(size));
    CHECK(file.good());
    return result;
}

Bytes bytes(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<Id>(data.size())};
}

template<class Action>
void fault(FaultKind kind, Action action) {
    try {
        action();
    } catch (const ObjectFault& error) {
        CHECK(error.kind == kind);
        return;
    }
    throw std::runtime_error("Missing managed fault");
}

template<class Action>
void reject(Error code, Action action) {
    try {
        action();
    } catch (const Failure& error) {
        CHECK(error.code == code);
        return;
    }
    throw std::runtime_error("Missing access rejection");
}

// The reference fixture's IL_0028 is the closed Array.Fill<T> call. Its
// second local binds Span<T> using the authenticated CoreLib implementation.
Id span_type(types::InstantiationTable& table, types::MethodId fixture) {
    const auto method = table.method(fixture).definition;
    const auto body = table.scope().image(method.image).body(method.token);
    for (const auto& instruction : il::decode(body.il)) {
        if (instruction.il_offset == 0x28 && instruction.code == il::Code::Call) {
            const auto fill = table.bind_method(fixture, instruction.operand);
            return table.locals(fill).at(1);
        }
    }
    throw std::runtime_error("Unexpected fixture shape");
}

// Direct instruction tests over a bound scope. These sites do not constitute
// a method body and do not test decoding, constructor entry or call dispatch.
void run(types::InstantiationTable& table, types::MethodId fixture) {
    const auto locals = table.locals(fixture);
    CHECK(locals.size() >= 3);
    const Id node = locals[0], array = locals[1], cell = locals[2];
    const auto value_field = table.instance_fields(cell).at(0);
    const auto number_field = table.instance_fields(node).at(0);
    const auto number = table.primitive(8);
    CHECK(table.field(value_field).value == node && table.field(number_field).value == number);
    types::LayoutTable layouts(table);
    ManagedHeap heap(table, layouts);
    CallStack stack(2, 16);
    ManagedValues values(stack, heap.heap());
    StaticState statics;
    stack.enter({fixture, table.method(fixture).definition.token, 16, 0}, nullptr, 0);
    values.push();

    CHECK(static_bits(heap, table.primitive(0x04), 0x170u) == 0x70u);
    CHECK(static_bits(heap, table.primitive(0x04), 0x180u) == 0xffffff80u);
    CHECK(static_bits(heap, table.primitive(0x05), UINT32_MAX) == 255u);
    CHECK(static_bits(heap, table.primitive(0x06), 0x1ffffu) == UINT32_MAX);
    CHECK(static_bits(heap, table.primitive(0x03), UINT32_MAX) == 65535u);
    CHECK(static_bits(heap, table.primitive(0x09), UINT32_MAX) == UINT32_MAX);

    const auto apply = [&](Op op, Id src, Id dst, ir::ValueType result,
                           Id symbol = 0, ir::ValueType value = {}) {
        ir::ManagedSite site{};
        site.op = op;
        site.source = src;
        site.destination = dst;
        site.result = result;
        site.binding.symbol = symbol;
        site.binding.value = value;
        execute_object(site, values, heap, layouts);
    };
    const ir::ValueType ref{Kind::Ref, node};
    const ir::ValueType scalar{Kind::I32, number};
    const auto string_type = table.core_type("String");
    const auto string_fields = table.instance_fields(string_type);
    CHECK(string_fields.size() == 2);
    const ir::ValueType character{Kind::I32, table.primitive(3)};
    // Length counts UTF-16 units, including an embedded zero. A first-unit
    // read must not expose the rest of the storage as a writable borrow.
    const std::uint8_t text[] = {0x3d, 0xd8, 0x0a, 0xde, 0, 0, 0x41, 0};
    const auto string = heap.allocate_string(string_type, {text, sizeof(text)});
    values.set_reference(0, string);
    apply(Op::LoadField, 0, 1, scalar, string_fields[0], scalar);
    CHECK(values.load_bits(1) == 4);
    apply(Op::LoadField, 0, 1, character, string_fields[1], character);
    CHECK(values.load_bits(1) == 0xd83d);
    const auto unit = ManagedAccess::string_field(heap.heap(), string, 4, 2);
    reject(Error::Unsupported, [&] { unit.store_bits(42); });
    reject(Error::Unsupported, [&] { unit.slice(0, 2).clear(); });
    reject(Error::Unsupported, [&] { ManagedAccess::payload(heap.heap(), string); });
    reject(Error::BadArgument, [&] { ManagedAccess::string_field(heap.heap(), string, 0, 2); });
    reject(Error::BadArgument, [&] { ManagedAccess::string_field(heap.heap(), string, 4, 4); });
    reject(Error::BadArgument, [&] { ManagedAccess::string_field(heap.heap(), string, 6, 2); });
    CHECK(unit.load_bits() == 0xd83d);
    const ir::ValueType chars{Kind::ByRef, character.type};
    reject(Error::InternalError, [&] {
        apply(Op::FieldAddress, 0, 1, {Kind::ByRef, number}, string_fields[0], scalar);
    });
    reject(Error::InternalError, [&] {
        apply(Op::StoreField, 0, 0, {}, string_fields[1], character);
    });
    apply(Op::FieldAddress, 0, 0, chars, string_fields[1], character);
    const auto units = values.address(0);
    CHECK(units.owner() == string && units.size_bytes() == sizeof(text));
    CHECK(heap.collect(statics, values).objects_marked == 1);
    reject(Error::BadArgument, [&] { units.advance(-2); });
    reject(Error::BadArgument, [&] { units.advance(8).slice(0, 2); });
    reject(Error::Unsupported, [&] { units.advance(2).slice(0, 2).store_bits(0); });
    values.set_address(0, units.advance(2));
    apply(Op::LoadIndirect, 0, 1, character);
    CHECK(values.load_bits(1) == 0xde0a);
    CHECK(units.advance(4).slice(0, 2).load_bits() == 0);
    CHECK(units.advance(6).slice(0, 2).load_bits() == 0x41);
    values.set_reference(0, heap.allocate_string(string_type, {nullptr, 0}));
    apply(Op::LoadField, 0, 1, scalar, string_fields[0], scalar);
    CHECK(values.load_bits(1) == 0);
    apply(Op::LoadField, 0, 1, character, string_fields[1], character);
    CHECK(values.load_bits(1) == 0);
    apply(Op::FieldAddress, 0, 0, chars, string_fields[1], character);
    CHECK(values.address(0).size_bytes() == 0);
    reject(Error::BadArgument, [&] { values.address(0).slice(0, 2); });
    values.clear(0);
    CHECK(heap.collect(statics, values).objects_freed == 2);
    reject(Error::StaleHandle, [&] { unit.load_bits(); });

    values.set_bits(0, 3);
    apply(Op::NewArray, 0, 0, {Kind::Ref, array});
    const auto storage = values.reference(0);
    reject(Error::BadArgument, [&] { ManagedAccess::string_field(heap.heap(), storage, 0, 4); });
    values.set_bits(1, 2);
    apply(Op::ElementAddress, 0, 0, {Kind::ByRef, cell});
    apply(Op::NewObject, 1, 1, ref);
    const auto target = values.reference(1);
    values.set_bits(2, 0x80001234u);
    apply(Op::StoreField, 1, 0, {}, number_field, scalar);
    apply(Op::StoreField, 0, 0, {}, value_field, ref);
    values.clear(1);
    apply(Op::FieldAddress, 0, 0, {Kind::ByRef, node}, value_field, ref);
    CHECK(values.address(0).owner() == storage);
    const auto trace = heap.collect(statics, values);
    CHECK(trace.roots == 1 && trace.objects_marked == 2);
    apply(Op::LoadIndirect, 0, 0, ref);
    CHECK(values.reference(0) == target);
    CHECK(heap.collect(statics, values).objects_freed == 1);
    CHECK(!heap.heap().alive(storage));
    apply(Op::LoadField, 0, 0, scalar, number_field, scalar);
    CHECK(values.load_bits(0) == 0x80001234u);
    CHECK(heap.collect(statics, values).objects_freed == 1);

    values.set_bits(0, UINT32_MAX);
    fault(FaultKind::Overflow, [&] { apply(Op::NewArray, 0, 0, {Kind::Ref, array}); });
    CHECK(values.load_bits(0) == UINT32_MAX);
    apply(Op::Null, 0, 0, ref);
    fault(FaultKind::NullReference, [&] { apply(Op::LoadField, 0, 0, scalar, number_field, scalar); });
    values.set_bits(0, 1);
    apply(Op::NewArray, 0, 0, {Kind::Ref, table.szarray(node)});
    values.set_bits(1, 1);
    fault(FaultKind::IndexOutOfRange, [&] { apply(Op::ElementAddress, 0, 0, {Kind::ByRef, node}); });
    values.set_bits(1, 0);
    fault(FaultKind::ArrayTypeMismatch, [&] {
        apply(Op::ElementAddress, 0, 0, {Kind::ByRef, table.primitive(0x1c)});
    });
    values.set_bits(2, 55);
    apply(Op::Box, 2, 2, {Kind::Ref, number}, number, scalar);
    fault(FaultKind::ArrayTypeMismatch, [&] { apply(Op::StoreElement, 0, 0, {}, 0, ref); });
    apply(Op::LoadElement, 0, 3, ref);
    CHECK(values.reference(3) == gc::ObjectRef{});
    apply(Op::IsInstance, 2, 3, ref, node);
    CHECK(values.reference(3) == gc::ObjectRef{});
    fault(FaultKind::InvalidCast, [&] { apply(Op::CastClass, 2, 3, ref, node); });
    apply(Op::IsInstance, 2, 3, {Kind::Ref, number}, number);
    CHECK(values.reference(3) == values.reference(2));
    apply(Op::UnboxAny, 2, 2, scalar, number, scalar);
    CHECK(values.load_bits(2) == 55);

    // stobj and initobj may have a wider authority than their storage type.
    const auto integers = heap.allocate(table.szarray(number), 2);
    const auto range = ManagedAccess::elements(heap.heap(), integers, 0, 2);
    range.slice(4, 4).store_bits(123);
    values.set_address(4, range);
    values.set_bits(5, 9);
    apply(Op::StoreIndirect, 4, 0, {}, number, scalar);
    apply(Op::LoadIndirect, 4, 6, scalar, number, scalar);
    CHECK(values.load_bits(6) == 9 && range.slice(4, 4).load_bits() == 123);
    apply(Op::InitObject, 4, 0, {}, number, scalar);
    CHECK(range.slice(0, 4).load_bits() == 0 && range.slice(4, 4).load_bits() == 123);

    // An inline value load at the same slot must preserve a complete copy of
    // its source before replacing that slot's old address metadata.
    const ir::ValueType value{Kind::Value, cell};
    apply(Op::NewObject, 6, 6, value);
    apply(Op::Address, 6, 7, {Kind::ByRef, cell});
    apply(Op::NewObject, 8, 8, ref);
    apply(Op::StoreField, 7, 0, {}, value_field, ref);
    apply(Op::LoadIndirect, 7, 7, value, cell, value);
    apply(Op::Address, 6, 9, {Kind::ByRef, cell});
    apply(Op::InitObject, 9, 0, {}, cell, value);
    values.clear(9);
    apply(Op::LoadField, 7, 7, ref, value_field, ref);
    CHECK(values.reference(7) == values.reference(8));
    apply(Op::LoadField, 6, 6, ref, value_field, ref);
    CHECK(values.reference(6) == gc::ObjectRef{});

    const auto span = span_type(table, fixture);
    const auto byref = table.instance_fields(span).at(0);
    CHECK(table.field(byref).value == table.byref(cell));
    const ir::ValueType borrow{Kind::ByRef, cell};
    const auto cells = heap.allocate(array, 3);
    apply(Op::NewObject, 10, 10, {Kind::Value, span});
    // Default-initialized borrowed fields transport typed null, but never
    // authorize a dereference. The source may be populated afterwards.
    apply(Op::LoadField, 10, 11, borrow, byref, borrow);
    CHECK(values.address(11).is_null() && !values.is_null(11));
    reject(Error::BadArgument, [&] { values.address(11).load_bits(); });
    reject(Error::Unsupported, [&] { values.address(11).clear(); });
    // Checked CLI dereferences must enter the existing EH path. Transport
    // and low-level address operations above keep their own contracts.
    values.set_address(12, ManagedAccess::elements(heap.heap(), cells, 0, 3));
    values.set_address(13, values.null_address().read_only());
    values.set_bits(14, 37);
    fault(FaultKind::NullReference, [&] { apply(Op::LoadIndirect, 11, 14, value, cell, value); });
    fault(FaultKind::NullReference, [&] { apply(Op::StoreIndirect, 11, 0, {}, cell, value); });
    fault(FaultKind::NullReference, [&] { apply(Op::InitObject, 11, 0, {}, cell, value); });
    fault(FaultKind::NullReference, [&] { apply(Op::LoadField, 11, 14, ref, value_field, ref); });
    fault(FaultKind::NullReference, [&] { apply(Op::StoreField, 11, 0, {}, value_field, ref); });
    fault(FaultKind::NullReference, [&] { apply(Op::FieldAddress, 11, 14, {Kind::ByRef, node}, value_field, ref); });
    fault(FaultKind::NullReference, [&] { apply(Op::CopyObject, 11, 0, {}, cell); });
    fault(FaultKind::NullReference, [&] { apply(Op::CopyObject, 12, 0, {}, cell); });
    CHECK(values.load_bits(14) == 37 && values.is_null_byref(11) && values.is_null_byref(13));
    values.clear(13);
    values.clear(12);
    // cpobj still validates the peer address. A missing borrow, a
    // restricted request or a retired local must never become a catchable
    // null-reference exception from the other operand.
    reject(Error::Unsupported, [&] { apply(Op::CopyObject, 11, 0, {}, cell); });
    const auto staged = values.null_address().stage_zero_window(layouts.storage(cell));
    values.set_address(12, staged);
    CHECK(!values.is_null_byref(12));
    reject(Error::Unsupported, [&] { apply(Op::LoadIndirect, 12, 14, value, cell, value); });
    reject(Error::Unsupported, [&] { apply(Op::CopyObject, 11, 0, {}, cell); });
    values.set_address(12, staged.materialize_zero_window(0));
    CHECK(!values.is_null_byref(12));
    reject(Error::Unsupported, [&] { apply(Op::InitObject, 12, 0, {}, cell, value); });
    values.set_address(12, ManagedAccess::elements(heap.heap(), cells, 3, 0));
    CHECK(!values.is_null_byref(12));
    reject(Error::BadArgument, [&] { apply(Op::LoadIndirect, 12, 14, value, cell, value); });
    // A zero-length end pointer is a live borrow, but does not cover a
    // complete element. A null peer must not turn this into a managed fault.
    reject(Error::Unsupported, [&] { apply(Op::CopyObject, 11, 0, {}, cell); });
    values.set_address(13, values.null_address());
    reject(Error::Unsupported, [&] { apply(Op::CopyObject, 12, 0, {}, cell); });
    const auto element = values.view(ManagedAccess::elements(heap.heap(), cells, 0, 1));
    values.set_address(12, element.read_only());
    reject(Error::Unsupported, [&] { apply(Op::CopyObject, 12, 0, {}, cell); });
    fault(FaultKind::NullReference, [&] { apply(Op::CopyObject, 11, 0, {}, cell); });
    const auto raw = heap.allocate(table.szarray(number), layouts.storage(cell).size_bytes());
    values.set_address(12, ManagedAccess::elements(heap.heap(), raw, 0, layouts.storage(cell).size_bytes()));
    reject(Error::Unsupported, [&] { apply(Op::CopyObject, 11, 0, {}, cell); });
    reject(Error::Unsupported, [&] { apply(Op::CopyObject, 12, 0, {}, cell); });
    values.clear(13);
    values.set_value(14, layouts.storage(cell));
    values.set_address(12, values.local(14, layouts.storage(cell)));
    values.set_bits(14, 37);
    reject(Error::StaleHandle, [&] { apply(Op::LoadIndirect, 12, 14, value, cell, value); });
    reject(Error::StaleHandle, [&] { apply(Op::CopyObject, 11, 0, {}, cell); });
    CHECK(values.load_bits(14) == 37);
    values.clear(12);
    apply(Op::Address, 10, 11, {Kind::ByRef, span});
    values.set_address(12, ManagedAccess::elements(heap.heap(), cells, 0, 3));
    apply(Op::StoreField, 11, 0, {}, byref, borrow);
    values.clear(12);
    values.clear(11);
    heap.collect(statics, values);
    CHECK(heap.heap().alive(cells));
    // A controlled load restricts the returned alias, never the original
    // writable field or its owner. Binding is covered by readonly_signatures.
    const ir::ValueType controlled{Kind::ByRef, cell, true};
    apply(Op::LoadField, 10, 11, controlled, byref, controlled);
    CHECK(values.address(11).owner() == cells && !values.address(11).writable_storage());
    reject(Error::Unsupported, [&] { values.address(11).clear(); });
    apply(Op::LoadField, 10, 10, borrow, byref, borrow);
    CHECK(values.address(10).writable_storage());
    values.clear(11);
    CHECK(values.address(10).owner() == cells);
    CHECK(values.address(10).size_bytes() == layouts.storage(cell).size_bytes() * 3);

    // A projected address is limited to one field even when the receiver
    // still covers multiple array elements. Restrict only the copied alias.
    apply(Op::Copy, 10, 11, controlled);
    CHECK(!values.address(11).writable_storage() && values.address(10).writable_storage());
    const ir::ValueType readonly_slot{Kind::ByRef, node, true};
    apply(Op::FieldAddress, 11, 11, readonly_slot, value_field, ref);
    apply(Op::FieldAddress, 10, 12, readonly_slot, value_field, ref);
    apply(Op::FieldAddress, 10, 13, {Kind::ByRef, node}, value_field, ref);
    const auto width = layouts.storage(node).size_bytes();
    for (Id slot : {11u, 12u}) {
        const auto child = values.address(slot);
        CHECK(child.owner() == cells && child.size_bytes() == width && !child.writable_storage());
        CHECK(child.are_same(values.address(13)));
        reject(Error::Unsupported, [&] { child.store_reference({}); });
        reject(Error::BadArgument, [&] { child.advance(-1); });
        reject(Error::BadArgument, [&] { child.advance(width + 1); });
    }
    values.address(13).store_reference(values.reference(0));
    CHECK(values.address(11).load_reference() == values.reference(0));
    CHECK(values.address(12).load_reference() == values.reference(0));
    values.clear(11);
    values.clear(12);
    values.clear(13);

    // Synthetic static declarations exercise root publication independently
    // of type initialization scheduling. No managed method is invoked here.
    statics.prepare_type(node, 0, fixture, false);
    statics.prepare_reference(1, node);
    CHECK(statics.begin(node, StaticTrigger::Field).method == fixture);
    const auto stored = values.reference(0);
    statics.store_reference(node, 1, stored);
    CHECK(statics.load_reference(node, 1) == stored);
    const auto exception = heap.allocate(table.core_type("Exception"));
    statics.fail(node, {Error::ManagedException, "Test failure record"}, exception);
    CHECK(statics.failure_root(node) == exception);
    values.discard();
    stack.discard();
    CHECK(heap.collect(statics, values).objects_marked == 2);
    CHECK(heap.heap().alive(stored) && heap.heap().alive(exception));

    // Neither the discarded frames nor the static state retain this object.
    const auto held = heap.allocate(node);
    heap.monitors().enter(held);
    heap.monitors().enter(held);
    CHECK(heap.collect(statics, values).objects_marked == 3);
    heap.monitors().exit(held);
    CHECK(heap.collect(statics, values).objects_marked == 3 && heap.heap().alive(held));
    heap.monitors().exit(held);
    CHECK(heap.collect(statics, values).objects_marked == 2 && !heap.heap().alive(held));
    const auto unfinished = heap.begin_string(1);
    reject(Error::Unsupported, [&] { heap.monitors().enter(unfinished); });
    CHECK(heap.collect(statics, values).objects_marked == 2 && !heap.heap().alive(unfinished));

    // Unbox Nullable<T> uses a hidden 1-element backing array that must not
    // enter ManagedHeap::known_receivers().
    {
        const auto core = table.scope().core_library().value();
        const auto obj = table.primitive(0x1c);
        const auto obj_method = table.declared_method(
            obj, 0x06000000u | table.scope().image(core).tables().column(table.type(obj).definition.token, 5));
        const auto nullable_def = table.scope().find_type(core, "System", "Nullable`1");
        const auto nullable_proto = table.bind_type_token(obj_method, nullable_def.token);
        const auto nullable_i32 = table.construct_unary(nullable_proto, number);
        const auto hidden_array = table.szarray(nullable_i32);
        ManagedHeap probe_heap(table, layouts);
        CallStack ps(1, 4);
        ManagedValues pv(ps, probe_heap.heap());
        ps.enter({fixture, table.method(fixture).definition.token, 4, 0}, nullptr, 0);
        pv.push();
        pv.set_bits(0, 77);
        ir::ManagedSite box_site{};
        box_site.op = Op::Box;
        box_site.source = 0;
        box_site.destination = 1;
        box_site.result = {Kind::Ref, number};
        box_site.binding.symbol = number;
        box_site.binding.value = scalar;
        execute_object(box_site, pv, probe_heap, layouts);
        ir::ManagedSite unbox_site{};
        unbox_site.op = Op::Unbox;
        unbox_site.source = 1;
        unbox_site.destination = 2;
        unbox_site.result = {Kind::ByRef, nullable_i32};
        unbox_site.binding.symbol = nullable_i32;
        unbox_site.binding.value = {Kind::Value, nullable_i32};
        execute_object(unbox_site, pv, probe_heap, layouts);
        CHECK(probe_heap.known_receivers().count(number) == 1 &&
              probe_heap.known_receivers().count(hidden_array) == 0);
        pv.discard();
        ps.discard();
    }
}

// Distinguish the cell width from the extension chosen by the load opcode.
// Keep the second cell live so a wide access cannot hide in zero padding.
void numeric_cells(types::InstantiationTable& table, types::MethodId fixture) {
    types::LayoutTable layouts(table);
    ManagedHeap heap(table, layouts);
    CallStack stack(1, 8);
    ManagedValues values(stack, heap.heap());
    stack.enter({fixture, table.method(fixture).definition.token, 8, 0}, nullptr, 0);
    values.push();
    const auto access = [&](Op op, Id src, ir::ValueType storage, ir::ValueType result = {}) {
        ir::ManagedSite site{};
        site.op = op;
        site.source = src;
        site.destination = 5;
        site.binding.value = storage;
        site.result = result;
        execute_object(site, values, heap, layouts);
    };
    struct Case {
        Kind kind;
        std::uint8_t storage, result;
        std::uint64_t bits, expected;
    };
    const Case cases[] = {
        {Kind::I32, 0x04, 0x04, 0x180, 0xffffff80u},
        {Kind::I32, 0x04, 0x05, 0x180, 0x80},
        {Kind::I32, 0x05, 0x04, UINT64_MAX, UINT32_MAX},
        {Kind::I32, 0x05, 0x05, UINT64_MAX, 0xff},
        {Kind::I32, 0x02, 0x02, 0x101, 1},
        {Kind::I32, 0x03, 0x03, UINT64_MAX, 0xffff},
        {Kind::I32, 0x06, 0x06, 0x18000, 0xffff8000u},
        {Kind::I32, 0x06, 0x07, 0x18000, 0x8000},
        {Kind::I32, 0x07, 0x06, 0x18000, 0xffff8000u},
        {Kind::I32, 0x07, 0x07, 0x18000, 0x8000},
        {Kind::I32, 0x08, 0x09, UINT64_MAX, UINT32_MAX},
        {Kind::I32, 0x09, 0x08, UINT64_MAX, UINT32_MAX},
        {Kind::I64, 0x0a, 0x0a, UINT64_MAX, UINT64_MAX},
        {Kind::I64, 0x0b, 0x0b, UINT64_MAX, UINT64_MAX},
        {Kind::NativeInt, 0x18, 0x18, UINT64_MAX, UINTPTR_MAX},
        {Kind::NativeInt, 0x19, 0x19, UINT64_MAX, UINTPTR_MAX},
        {Kind::F32, 0x0c, 0x0c, 0x7fc01234, 0x7fc01234},
        {Kind::F64, 0x0d, 0x0d, 0xfff8000000000042ull, 0xfff8000000000042ull}
    };
    for (const auto& c : cases) {
        const ir::ValueType cell{c.kind, table.primitive(c.storage)};
        const ir::ValueType load{c.kind, table.primitive(c.result)};
        const auto array = heap.allocate(table.szarray(cell.type), 2);
        const auto second = ManagedAccess::elements(heap.heap(), array, 1, 1);
        second.store_bits(0x55);
        values.set_reference(0, array);
        values.set_bits(1, 0);
        values.set_bits(2, c.bits);
        access(Op::StoreElement, 0, cell);
        access(Op::LoadElement, 0, cell, load);
        CHECK(values.load_bits(5) == c.expected && second.load_bits() == 0x55);
        const auto both = ManagedAccess::elements(heap.heap(), array, 0, 2);
        values.set_address(3, values.view(both));
        values.set_bits(4, c.bits ^ 1);
        access(Op::StoreIndirect, 3, cell);
        access(Op::LoadIndirect, 3, cell, load);
        CHECK(values.load_bits(5) == (c.expected ^ 1) && second.load_bits() == 0x55);
        for (auto bad : {UINT64_C(2), UINT64_C(0xffffffff), UINT64_MAX}) {
            values.set_bits(1, bad);
            fault(FaultKind::IndexOutOfRange, [&] { access(Op::StoreElement, 0, cell); });
            fault(FaultKind::IndexOutOfRange, [&] { access(Op::LoadElement, 0, cell, load); });
        }
        values.set_bits(1, 0);
        if (c.storage == 0x05) {
            const ir::ValueType wide{Kind::I32, table.primitive(0x07)};
            reject(Error::InternalError, [&] { access(Op::LoadElement, 0, cell, wide); });
            reject(Error::InternalError, [&] { access(Op::StoreElement, 0, wide); });
            reject(Error::InternalError, [&] { access(Op::LoadIndirect, 3, cell, wide); });
            values.set_address(3, values.view(both.slice(0, 1)));
            reject(Error::BadArgument, [&] { access(Op::StoreIndirect, 3, wide); });
        }
        CHECK(values.load_bits(5) == (c.expected ^ 1) && second.load_bits() == 0x55);
        access(Op::LoadElement, 0, cell, load);
        CHECK(values.load_bits(5) == (c.expected ^ 1));
    }
}

void checked_address_ops(types::InstantiationTable& table, types::MethodId fixture) {
    types::LayoutTable layouts(table);
    ManagedHeap heap(table, layouts);
    CallStack stack(1, 8);
    ManagedValues values(stack, heap.heap());
    stack.enter({fixture, table.method(fixture).definition.token, 8, 0}, nullptr, 0);
    values.push();
    const auto i32 = table.primitive(8);
    const auto u16 = table.primitive(3);
    const auto nint = table.primitive(0x18);
    const auto obj = table.primitive(0x1c);
    const auto str_type = table.primitive(0x0e);

    // ManagedAccess::string_terminated_units includes trailing NUL, stays
    // read-only, rejects building_string, and rejects check_return() past length.
    const std::uint16_t chars[2] = {'A', 'B'};
    const auto str = heap.allocate_string(str_type, {reinterpret_cast<const std::uint8_t*>(chars), 4});
    const auto term = ManagedAccess::string_terminated_units(heap.heap(), str);
    CHECK(term.size_bytes() == 6 && !term.writable_storage());
    CHECK(term.slice(0, 2).load_bits() == 'A' && term.slice(2, 2).load_bits() == 'B' &&
          term.slice(4, 2).load_bits() == 0);
    reject(Error::Unsupported, [&] { term.slice(0, 2).store_bits('X'); });
    reject(Error::Unsupported, [&] { term.check_return(); });
    term.slice(0, 4).check_return();
    const auto building = heap.begin_string(1);
    reject(Error::Unsupported, [&] { (void)ManagedAccess::string_terminated_units(heap.heap(), building); });

    auto run_op = [&](Op op, Id src, Id dst, ir::ValueType result, ir::ValueType binding_val = {}) {
        ir::ManagedSite site{};
        site.op = op;
        site.source = src;
        site.destination = dst;
        site.result = result;
        site.binding.value = binding_val;
        execute_object(site, values, heap, layouts);
    };

    // AddressNull: 0 -> null byref, non-zero -> Unsupported.
    values.set_bits(0, 0);
    run_op(Op::AddressNull, 0, 1, {Kind::ByRef, u16});
    CHECK(values.address(1).ordinary_null());
    values.set_bits(0, 1);
    reject(Error::Unsupported, [&] { run_op(Op::AddressNull, 0, 1, {Kind::ByRef, u16}); });

    // AddressCast: plain storage OK (with optional readonly narrowing);
    // ordinary_null preserves null (with readonly narrowing); staged zero window
    // & reference-bearing -> Unsupported.
    const auto nums = heap.allocate(table.szarray(i32), 2);
    const auto num_el = ManagedAccess::elements(heap.heap(), nums, 0, 2);
    num_el.slice(0, 4).store_bits(0x11223344u);
    values.set_address(0, num_el);
    run_op(Op::AddressCast, 0, 2, {Kind::ByRef, u16, true});
    CHECK(!values.address(2).writable_storage() && values.address(2).slice(0, 2).load_bits() == 0x3344u);
    values.set_address(0, values.null_address());
    run_op(Op::AddressCast, 0, 2, {Kind::ByRef, u16, true});
    CHECK(values.address(2).ordinary_null() && !values.address(2).writable_storage());
    values.set_address(0, values.null_address().stage_zero_window(layouts.storage(obj)));
    reject(Error::Unsupported, [&] { run_op(Op::AddressCast, 0, 2, {Kind::ByRef, u16}); });
    const auto refs = heap.allocate(table.szarray(obj), 1);
    values.set_address(0, ManagedAccess::elements(heap.heap(), refs, 0, 1));
    reject(Error::Unsupported, [&] { run_op(Op::AddressCast, 0, 2, {Kind::ByRef, u16}); });

    // AddressScale: signed i64 * sign-extended i32 with UB-free overflow check.
    values.set_bits(0, 10);
    values.set_bits(1, 4);
    run_op(Op::AddressScale, 0, 3, {Kind::NativeInt, nint});
    CHECK(values.load_bits(3) == 40);
    values.set_bits(0, static_cast<std::uint64_t>(-3));
    values.set_bits(1, 2);
    run_op(Op::AddressScale, 0, 3, {Kind::NativeInt, nint});
    CHECK(static_cast<std::int64_t>(values.load_bits(3)) == -6);
    values.set_bits(0, static_cast<std::uint64_t>(INT64_MIN));
    values.set_bits(1, 0);
    run_op(Op::AddressScale, 0, 3, {Kind::NativeInt, nint});
    CHECK(values.load_bits(3) == 0);
    values.set_bits(0, static_cast<std::uint64_t>(INT64_MAX));
    values.set_bits(1, 2);
    reject(Error::BadArgument, [&] { run_op(Op::AddressScale, 0, 3, {Kind::NativeInt, nint}); });
    values.set_bits(0, static_cast<std::uint64_t>(INT64_MIN));
    values.set_bits(1, UINT32_MAX);
    reject(Error::BadArgument, [&] { run_op(Op::AddressScale, 0, 3, {Kind::NativeInt, nint}); });

    // AddressAdd / AddressSub: I32 & NativeInt deltas, INT64_MIN reject, null+0 vs null+nonzero.
    values.set_address(0, num_el);
    values.set_bits(1, 4);
    run_op(Op::AddressAdd, 0, 4, {Kind::ByRef, i32}, {Kind::I32, 0});
    CHECK(values.address(4).size_bytes() == 4);
    values.set_address(0, values.address(4));
    values.set_bits(1, 4);
    run_op(Op::AddressSub, 0, 4, {Kind::ByRef, i32}, {Kind::NativeInt, 0});
    CHECK(values.address(4).size_bytes() == 8 && values.address(4).slice(0, 4).load_bits() == 0x11223344u);
    values.set_bits(1, static_cast<std::uint64_t>(INT64_MIN));
    reject(Error::BadArgument, [&] { run_op(Op::AddressSub, 0, 4, {Kind::ByRef, i32}, {Kind::NativeInt, 0}); });
    values.set_address(0, values.null_address());
    values.set_bits(1, 0);
    run_op(Op::AddressAdd, 0, 4, {Kind::ByRef, i32}, {Kind::I32, 0});
    CHECK(values.address(4).ordinary_null());
    values.set_bits(1, 2);
    fault(FaultKind::NullReference, [&] { run_op(Op::AddressAdd, 0, 4, {Kind::ByRef, i32}, {Kind::I32, 0}); });

    // Empty-string zero_padded_ terminated view (4B zero tail while heap.data(empty).size stays 6).
    {
        const auto empty = heap.allocate_string(str_type, {nullptr, 0});
        CHECK(heap.heap().data(empty).size == 6);
        const auto empty_term = ManagedAccess::string_terminated_units(heap.heap(), empty);
        CHECK(empty_term.size_bytes() == 4 && !empty_term.writable_storage());
        CHECK(empty_term.slice(0, 2).load_bits() == 0);
        CHECK(empty_term.slice(2, 2).load_bits() == 0);
        CHECK(empty_term.slice(0, 4).load_bits() == 0);
        reject(Error::BadArgument, [&] { (void)empty_term.slice(4, 2); });
        reject(Error::BadArgument, [&] { (void)empty_term.slice(0, 8); });
        reject(Error::Unsupported, [&] { empty_term.slice(0, 2).store_bits(1); });
        reject(Error::Unsupported, [&] { (void)empty_term.load_reference(); });
        reject(Error::Unsupported, [&] { empty_term.check_return(); });
        reject(Error::Unsupported, [&] { empty_term.slice(0, 0).check_return(); });
        const auto dst_arr = heap.allocate(table.szarray(i32), 1);
        const auto dst_el = ManagedAccess::elements(heap.heap(), dst_arr, 0, 1);
        reject(Error::Unsupported, [&] { dst_el.copy_from(empty_term); });
        const auto empty_addr = values.view(empty_term);
        CHECK(empty_addr.is_read_only_plain() && !empty_addr.contains_reference());
        CHECK(empty_addr.advance(4).size_bytes() == 0);
        reject(Error::BadArgument, [&] { (void)empty_addr.advance(-2); });
        reject(Error::BadArgument, [&] { (void)empty_addr.advance(5); });
        reject(Error::Unsupported, [&] { empty_addr.check_block_permission(false); });
    }

    // ManagedOp::AddressLoad positive, bounds, null, readonly, and non-constructing checks.
    {
        const auto i64 = table.primitive(10);
        const auto i8 = table.primitive(4);
        const std::uint16_t chars4[4] = {0x0081, 0x0042, 0x0043, 0x0044};
        const auto s4 = heap.allocate_string(str_type, {reinterpret_cast<const std::uint8_t*>(chars4), 8});
        values.set_address(0, ManagedAccess::string_terminated_units(heap.heap(), s4));
        ir::ManagedSite load_site{};
        load_site.op = Op::AddressLoad;
        load_site.source = 0;
        load_site.destination = 1;
        load_site.count = 1;
        load_site.binding.owner = {Kind::ByRef, u16, true};
        load_site.binding.value = {Kind::I32, u16};
        // 8-byte load (I64) from readonly char*
        load_site.result = {Kind::I64, i64};
        execute_object(load_site, values, heap, layouts);
        CHECK(values.load_bits(1) == 0x0044004300420081ull);
        // 1-byte signed load (I1 -> sign-extended I32)
        load_site.result = {Kind::I32, i8};
        execute_object(load_site, values, heap, layouts);
        CHECK(static_cast<std::int32_t>(values.load_bits(1)) == -127);
        // OOB: 8-byte load at +4 bytes (only 6 bytes left in 10B terminated window) -> BadArgument
        values.set_address(0, values.address(0).advance(4));
        load_site.result = {Kind::I64, i64};
        reject(Error::BadArgument, [&] { execute_object(load_site, values, heap, layouts); });
        // Null ByRef -> ObjectFault::NullReference
        values.set_address(0, values.null_address().read_only());
        fault(FaultKind::NullReference, [&] { execute_object(load_site, values, heap, layouts); });
        // Writable array ByRef -> Unsupported
        values.set_address(0, num_el);
        load_site.result = {Kind::I32, i32};
        reject(Error::Unsupported, [&] { execute_object(load_site, values, heap, layouts); });
        // Constructing string window (even read_only() or 1B at offset 4) -> Unsupported
        const auto ctor_str = heap.begin_string(4);
        values.set_address(0, ManagedAccess::string_constructor(heap.heap(), ctor_str));
        load_site.result = {Kind::I32, i8};
        reject(Error::Unsupported, [&] { execute_object(load_site, values, heap, layouts); });
        values.set_address(0, values.address(0).read_only());
        reject(Error::Unsupported, [&] { execute_object(load_site, values, heap, layouts); });
        // Reference-bearing object array (even read_only()) -> Unsupported
        const auto obj_arr = heap.allocate(table.szarray(obj), 2);
        values.set_address(0, values.view(ManagedAccess::elements(heap.heap(), obj_arr, 0, 2)).read_only());
        load_site.result = {Kind::I64, i64};
        reject(Error::Unsupported, [&] { execute_object(load_site, values, heap, layouts); });
    }

    // ManagedAddress::byte_distance: exact sign-extended delta on same root, INT64_MIN on disjoint roots.
    {
        const auto a1 = heap.allocate(table.szarray(i32), 4);
        const auto a2 = heap.allocate(table.szarray(i32), 4);
        const auto v1_0 = values.view(ManagedAccess::elements(heap.heap(), a1, 0, 4));
        const auto v1_2 = values.view(ManagedAccess::elements(heap.heap(), a1, 2, 2));
        const auto v2_0 = values.view(ManagedAccess::elements(heap.heap(), a2, 0, 4));
        CHECK(v1_0.byte_distance(v1_2) == 8u);
        CHECK(v1_2.byte_distance(v1_0) == static_cast<std::uint64_t>(-8));
        CHECK(v1_0.byte_distance(v2_0) == (UINT64_C(1) << 63));
        CHECK(v1_0.are_same(v1_0) && !v1_0.are_same(v1_2) && !v1_0.are_same(v2_0));
    }

    values.discard();
    stack.discard();
}

}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 3);
        const std::filesystem::path framework = argv[2];
        const metadata::CliImage cases(bytes(read(argv[1])));
        const loader::FrameworkInput core(bytes(read(framework / "System.Private.CoreLib.dll")), "win-x64");
        const loader::FrameworkInput runtime(bytes(read(framework / "System.Runtime.dll")), "win-x64");
        const loader::FrameworkInput collections(bytes(read(framework / "System.Collections.dll")), "win-x64");
        const types::BindingScope scope({&cases, &core.image(), &runtime.image(), &collections.image()},
                                        {&core, &runtime, &collections});
        types::InstantiationTable table(scope);
        const auto fixture = table.entry({0, cases.resolve_i32("Nova.Tests.KernelCases", "Fill", "i32(i32)")});
        run(table, fixture);
        numeric_cells(table, fixture);
        checked_address_ops(table, fixture);
        std::puts("Object operation component OK");
        return 0;
    } catch (const Failure& error) {
        std::fprintf(stderr, "Failure %s at %08X\n", error.reason, error.token);
    } catch (const ObjectFault& error) {
        std::fprintf(stderr, "Unexpected %s\n", error.type_name());
    } catch (int line) {
        std::fprintf(stderr, "Object check failed at %d\n", line);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
