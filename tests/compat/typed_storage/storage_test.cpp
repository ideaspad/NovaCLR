#include "vm/typed/storage.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

using namespace novaclr::vm::typed;

#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "typed storage line %d: %s\n", __LINE__, #expression); \
    std::exit(EXIT_FAILURE); \
} } while (false)

template<class Action>
void reject(int status, Action action, const char* reason = nullptr) {
    try {
        action();
    } catch (const StorageError& error) {
        CHECK(error.status == status && error.reason);
        CHECK(!reason || std::strcmp(reason, error.reason) == 0);
        return;
    }
    CHECK(false);
}

constexpr uint32_t base = 0x02000002;
constexpr uint32_t derived = 0x02000003;
constexpr uint32_t unrelated = 0x02000004;
constexpr uint32_t number = 0x04000001;
constexpr uint32_t peer = 0x04000002;
constexpr uint32_t buffer = 0x04000003;
constexpr uint32_t function_id = 0x04000004;
constexpr uint32_t text = 0x04000005;
constexpr uint32_t shared = 0x04000006;
constexpr uint32_t more = 0x04000007;

Plan fixture() {
    Plan plan;
    plan.classes[base].base = 0x01000001;
    plan.classes[derived].base = base;
    plan.classes[unrelated].base = 0x01000001;
    for (auto& entry : plan.classes) {
        entry.second.instance_supported = true;
    }
    plan.fields[number] = {{Kind::I32}, base};
    plan.fields[peer] = {{Kind::Object, base}, base};
    plan.fields[buffer] = {{Kind::Array}, derived};
    plan.fields[function_id] = {{Kind::Delegate}, derived};
    plan.fields[text] = {{Kind::String}, derived};
    plan.fields[shared] = {{Kind::I32}, base, true};
    plan.fields[more] = {{Kind::I32}, derived};
    return plan;
}

void test_fields() {
    const auto plan = fixture();
    Storage heap(plan);
    const auto first = heap.object(derived);
    const auto second = heap.object(base);
    const auto other = heap.object(unrelated);
    const auto values = heap.array(3);
    CHECK(first && second && first != second);
    CHECK(heap.type(first) == derived && heap.type(second) == base && !heap.type(values));
    const auto a = heap.box(INT32_MIN);
    const auto b = heap.box(INT32_MIN);
    const auto alias = a;
    CHECK(a != b && heap.boxed(a) && heap.boxed(b));
    CHECK(!heap.boxed(0) && !heap.boxed(first) && !heap.boxed(values));
    const auto copy = heap.unbox(a);
    heap.set_box(alias, INT32_MAX);
    CHECK(heap.unbox(a) == INT32_MAX && heap.unbox(b) == INT32_MIN && copy == INT32_MIN);
    reject(6, [&] { heap.unbox(0); }, "System.NullReferenceException");
    reject(6, [&] { heap.unbox(first); }, "System.InvalidCastException");
    reject(6, [&] { heap.unbox(values); }, "System.InvalidCastException");
    const auto character = heap.box(0x10041, Kind::Character);
    const auto boolean = heap.box(1, Kind::Boolean);
    CHECK(heap.unbox(character, Kind::Character) == 65 && !heap.boxed(character));
    CHECK(heap.unbox(boolean, Kind::Boolean) == 1 && !heap.boxed(boolean, Kind::Character));
    reject(6, [&] { heap.unbox(boolean); }, "System.InvalidCastException");
    reject(6, [&] { heap.unbox(character, Kind::Boolean); }, "System.InvalidCastException");
    reject(5, [&] { heap.box(1, Kind::Array); });
    CHECK(heap.unbox(heap.box(128, Kind::I8), Kind::I8) == -128);
    CHECK(heap.unbox(heap.box(32768, Kind::I16), Kind::I16) == -32768);
    CHECK(heap.unbox(heap.box(-1, Kind::U8), Kind::U8) == 255);
    CHECK(heap.unbox(heap.box(-1, Kind::U16), Kind::U16) == 65535);
    CHECK(heap.unbox(heap.box(-1, Kind::U32), Kind::U32) == -1);
    reject(6, [&] { heap.unbox(character, Kind::U16); }, "System.InvalidCastException");
    reject(3, [&] { heap.set_box(character, 42); });
    reject(3, [&] { heap.set_box(first, 42); });
    reject(3, [&] { heap.write(first, peer, a); });
    for (auto field : {number, peer, buffer, function_id, text, more}) {
        CHECK(heap.read(first, field) == 0);
    }
    heap.write(first, number, UINT32_MAX);
    heap.write(first, peer, second);
    heap.write(second, peer, first);
    heap.write(first, buffer, values);
    heap.write(first, function_id, 0x80000000);
    heap.write(first, text, 0xf0000001);
    heap.write(first, more, 901);
    CHECK(heap.read(first, number) == UINT32_MAX && !heap.read(second, number));
    CHECK(heap.read(first, function_id) == 0x80000000 && heap.read(first, text) == 0xf0000001);
    CHECK(heap.read(first, more) == 901 && heap.read(second, peer) == first);
    reject(3, [&] { heap.write(first, peer, other); });
    reject(3, [&] { heap.write(first, peer, values); });
    reject(3, [&] { heap.write(first, buffer, first); });
    reject(3, [&] { heap.write(second, buffer, values); });
    reject(3, [&] { heap.read(first, shared); });
    reject(3, [&] { heap.read(first, 1); });
    reject(3, [&] { heap.read(values, number); });
    reject(3, [&] { heap.length(first); });
    reject(6, [&] { heap.read(0, number); }, "System.NullReferenceException");
    reject(6, [&] { heap.write(0, peer, second); }, "System.NullReferenceException");
    Storage foreign(plan);
    const auto outsider = foreign.object(derived);
    reject(3, [&] { heap.write(first, peer, outsider); });
    CHECK(heap.read(first, peer) == second && heap.read(first, buffer) == values);
    heap.write(first, peer, 0);
    CHECK(heap.read(first, peer) == 0);
}

void test_objects_and_clones() {
    constexpr uint32_t marker = 0x04000008;
    auto plan = fixture();
    plan.fields[marker] = {{Kind::Object}, base};
    plan.fields[number].read_only = true;
    Storage heap(plan);
    const auto a = heap.object(0);
    const auto b = heap.object(0);
    const auto c = heap.memberwise_clone(a);
    const auto empty = heap.array(0);
    CHECK(a && b && c && a != b && a != c && b != c);
    CHECK(!heap.type(a) && !heap.type(c) && !heap.type(empty));
    CHECK(!heap.is_array(0) && !heap.is_array(a) && !heap.is_array(c) && heap.is_array(empty));
    reject(3, [&] { heap.length(a); });
    reject(3, [&] { heap.read(c, number); });
    reject(3, [&] { heap.write(a, marker, b); });
    reject(6, [&] { heap.memberwise_clone(0); }, "System.NullReferenceException");
    reject(5, [&] { heap.memberwise_clone(empty); });
    reject(5, [&] { heap.memberwise_clone(heap.box(0)); });
    Storage foreign(plan);
    const auto stale = foreign.object(0);
    reject(3, [&] { heap.memberwise_clone(stale); });
    reject(3, [&] { heap.is_array(stale); });

    const auto source = heap.object(derived);
    const auto values = heap.array(1);
    heap.write(source, number, UINT32_MAX);
    heap.write(source, peer, source);
    heap.write(source, marker, a);
    heap.write(source, buffer, values);
    heap.write(source, function_id, 0xf0000001);
    heap.write(source, text, 0x80000000);
    heap.write(source, more, 17);
    reject(3, [&] { heap.write(source, buffer, b); });
    reject(3, [&] { heap.write(source, peer, b); });
    heap.attach(plan);
    const auto copy = heap.memberwise_clone(source);
    CHECK(copy != source && heap.type(copy) == derived);
    CHECK(heap.read(copy, marker) == a && heap.read(copy, peer) == source);
    CHECK(heap.read(copy, buffer) == values && heap.read(copy, number) == UINT32_MAX);
    CHECK(heap.read(copy, function_id) == 0xf0000001 && heap.read(copy, text) == 0x80000000);
    heap.set_element(heap.read(copy, buffer), 0, -19);
    CHECK(heap.element(heap.read(source, buffer), 0) == -19);
    heap.write(copy, peer, 0);
    heap.write(copy, marker, empty);
    heap.write(copy, buffer, empty);
    heap.write(copy, more, 20);
    CHECK(heap.read(source, peer) == source && heap.read(source, marker) == a);
    CHECK(heap.read(source, buffer) == values && heap.read(source, more) == 17);
    const auto next = heap.memberwise_clone(copy);
    CHECK(next != copy && !heap.read(next, peer) && heap.read(next, marker) == empty);
    CHECK(heap.read(next, buffer) == empty && heap.read(next, more) == 20);
    const auto plain = heap.object(unrelated);
    const auto plain_copy = heap.memberwise_clone(plain);
    CHECK(plain != plain_copy && heap.type(plain_copy) == unrelated);
}

void test_wide_fields() {
    constexpr uint32_t ticks = 0x04000008;
    constexpr uint32_t ratio = 0x04000009;
    constexpr uint32_t score = 0x0400000a;
    constexpr uint32_t owner = 0x0400000b;
    constexpr uint32_t left = 0x0400000c;
    constexpr uint32_t right = 0x0400000d;
    constexpr uint32_t total = 0x0400000e;
    constexpr uint32_t tail = 0x0400000f;
    auto plan = fixture();
    // Base ends in F64, derived starts with a reference. Place two F32s
    // together so an accidental 8-byte store into one damages its neighbour.
    plan.fields[ticks] = {{Kind::I64}, base};
    plan.fields[ratio] = {{Kind::F32}, base};
    plan.fields[score] = {{Kind::F64}, base};
    plan.fields[owner] = {{Kind::Object, base}, derived};
    plan.fields[left] = {{Kind::F32}, derived};
    plan.fields[right] = {{Kind::F32}, derived};
    plan.fields[total] = {{Kind::I64}, derived};
    plan.fields[tail] = {{Kind::F64}, derived};

    Storage heap(plan);
    const auto parent = heap.object(base);
    const auto child = heap.object(derived);
    const auto values = heap.array(1);
    const auto other = heap.object(unrelated);
    for (auto field : {ticks, ratio, score, left, right, total, tail}) {
        CHECK(heap.read_bits(child, field) == 0);
        reject(3, [&] { heap.read(child, field); });
        reject(3, [&] { heap.write(child, field, 99); });
        CHECK(heap.read_bits(child, field) == 0);
    }
    heap.write(child, number, 0xabcdef01);
    heap.write(child, peer, parent);
    heap.write(child, owner, child);
    heap.write(child, buffer, values);
    heap.write_bits(child, ticks, UINT64_C(0x8000000000000000));
    heap.write_bits(child, ratio, 0x80000000u);
    heap.write_bits(child, score, UINT64_C(0xfff80000deadbeef));
    heap.write_bits(child, right, 0x7fc12345u);
    heap.write_bits(child, left, UINT64_C(0xffffffff3f800000));
    heap.write_bits(child, total, UINT64_MAX);
    heap.write_bits(child, tail, UINT64_C(0x8000000000000000));
    heap.write_bits(parent, ticks, UINT64_C(0x0123456789abcdef));
    heap.attach(plan);
    for (auto field : {number, peer, owner, buffer, text, function_id, shared}) {
        reject(3, [&] { heap.read_bits(child, field); });
        reject(3, [&] { heap.write_bits(child, field, 0); });
    }
    reject(6, [&] { heap.read_bits(0, ticks); }, "System.NullReferenceException");
    reject(6, [&] { heap.write_bits(0, score, 42); }, "System.NullReferenceException");
    reject(3, [&] { heap.write_bits(parent, total, 47); });
    reject(3, [&] { heap.read_bits(other, ticks); });
    reject(3, [&] { heap.read_bits(values, ticks); });
    reject(3, [&] { heap.write(child, score, 0); });
    auto conflict = plan;
    conflict.fields[score].type = {Kind::I64};
    reject(3, [&] { heap.attach(conflict); });
    CHECK(heap.read(child, number) == 0xabcdef01);
    CHECK(heap.read(child, peer) == parent && heap.read(child, owner) == child);
    CHECK(heap.read(child, buffer) == values);
    CHECK(heap.read_bits(child, ticks) == UINT64_C(0x8000000000000000));
    CHECK(heap.read_bits(child, ratio) == 0x80000000u);
    CHECK(heap.read_bits(child, score) == UINT64_C(0xfff80000deadbeef));
    CHECK(heap.read_bits(child, left) == 0x3f800000u);
    CHECK(heap.read_bits(child, right) == 0x7fc12345u);
    CHECK(heap.read_bits(child, total) == UINT64_MAX);
    CHECK(heap.read_bits(child, tail) == UINT64_C(0x8000000000000000));
    CHECK(heap.read_bits(parent, ticks) == UINT64_C(0x0123456789abcdef));
    CHECK(heap.read_bits(parent, ratio) == 0 && heap.read_bits(parent, score) == 0);
    const auto copy = heap.memberwise_clone(child);
    for (auto field : {ticks, ratio, score, left, right, total, tail}) {
        CHECK(heap.read_bits(copy, field) == heap.read_bits(child, field));
    }
    heap.write_bits(copy, ticks, 17);
    CHECK(heap.read_bits(child, ticks) == UINT64_C(0x8000000000000000));
    heap.write(child, peer, 0);
    heap.write(child, buffer, 0);
    heap.write(child, owner, 0);
    CHECK(heap.read_bits(child, score) == UINT64_C(0xfff80000deadbeef));
    CHECK(heap.read_bits(child, left) == 0x3f800000u);
    CHECK(heap.read(copy, peer) == parent && heap.read(copy, buffer) == values);
    CHECK(heap.read(copy, owner) == child);

    plan.classes[base].abstract = true;
    Storage inherited(plan);
    const auto concrete = inherited.object(derived);
    inherited.write_bits(concrete, score, UINT64_C(0x7ff0000000000000));
    CHECK(inherited.read_bits(concrete, score) == UINT64_C(0x7ff0000000000000));
    plan.classes[base].generic = true;
    Storage generic(plan);
    reject(5, [&] { generic.object(derived); });
}

void test_wide_budget() {
    auto plan = fixture();
    plan.fields.clear();
    constexpr uint32_t count = 256;
    for (uint32_t i = 0; i < count; ++i) {
        plan.fields[number + i] = {{Kind::I64}, base};
    }
    Storage heap(plan);
    const auto first = heap.object(base);
    heap.write_bits(first, number + count - 1, UINT64_MAX);
    // This many objects would exhaust the store even without record charges.
    constexpr uint32_t limit = 16 * 1024 * 1024 / (count * sizeof(uint64_t));
    reject(7, [&] {
        for (uint32_t i = 1; i < limit; ++i) {
            heap.object(base);
        }
    });
    reject(7, [&] { heap.memberwise_clone(first); });
    CHECK(heap.read_bits(first, number + count - 1) == UINT64_MAX);
}

void test_bounds_and_budget() {
    const auto plan = fixture();
    Storage heap(plan);
    const auto empty = heap.array(0);
    const auto values = heap.array(2);
    CHECK(heap.length(empty) == 0 && heap.length(values) == 2);
    CHECK(heap.element(values, 0) == 0 && heap.element(values, 1) == 0);
    heap.set_element(values, 1, INT32_MIN);
    reject(6, [&] { heap.array(-1); }, "System.OverflowException");
    reject(6, [&] { heap.element(0, -1); }, "System.NullReferenceException");
    reject(6, [&] { heap.element(empty, 0); }, "System.IndexOutOfRangeException");
    reject(6, [&] { heap.set_element(values, -1, 1); }, "System.IndexOutOfRangeException");
    reject(6, [&] { heap.set_element(values, 2, 1); }, "System.IndexOutOfRangeException");
    reject(7, [&] { heap.array(INT32_MAX); });
    CHECK(heap.array(2 * 1024 * 1024));
    reject(7, [&] { heap.array(2 * 1024 * 1024); });
    CHECK(heap.element(values, 1) == INT32_MIN && heap.array(1));
}

void test_array_operations() {
    Storage heap(fixture());
    const auto a = heap.array(5);
    const auto b = heap.array(3);
    const auto empty = heap.array(0);
    const auto other = heap.box(1);
    for (int32_t i = 0; i != 5; ++i) {
        heap.set_element(a, i, i + 1);
    }
    heap.copy(a, 5, empty, 0, 0);
    heap.copy(empty, 0, a, 5, 0);
    heap.copy(a, 0, a, 0, 5);
    heap.clear(empty);
    heap.clear(a, 5, 0);
    reject(6, [&] { heap.copy(0, -1, b, -1, -1); }, "System.ArgumentNullException");
    reject(6, [&] { heap.copy(a, INT32_MAX, 0, -1, -1); }, "System.ArgumentNullException");
    reject(6, [&] { heap.copy(a, -1, b, 0, 1); }, "System.ArgumentOutOfRangeException");
    reject(6, [&] { heap.copy(a, 5, b, -1, 0); }, "System.ArgumentOutOfRangeException");
    reject(6, [&] { heap.copy(a, 5, b, -1, 1); }, "System.ArgumentException");
    reject(6, [&] { heap.copy(a, 1, b, 1, INT32_MAX); }, "System.ArgumentException");
    reject(6, [&] { heap.copy(a, 1, b, 1, 3); }, "System.ArgumentException");
    reject(6, [&] { heap.copy(a, 0, a, 2, 4); }, "System.ArgumentException");
    reject(6, [&] { heap.copy(a, 6, a, 6, 0); }, "System.ArgumentException");
    reject(6, [&] { heap.copy(a, 0, a, 0, -1); }, "System.ArgumentOutOfRangeException");
    reject(6, [&] { heap.clear(0); }, "System.ArgumentNullException");
    reject(6, [&] { heap.clear(0, -1, -1); }, "System.ArgumentNullException");
    reject(6, [&] { heap.clear(a, -1, 0); }, "System.IndexOutOfRangeException");
    reject(6, [&] { heap.clear(a, 0, INT32_MIN); }, "System.IndexOutOfRangeException");
    reject(6, [&] { heap.clear(a, 1, INT32_MAX); }, "System.IndexOutOfRangeException");
    reject(6, [&] { heap.clear(a, INT32_MAX, 1); }, "System.IndexOutOfRangeException");
    reject(3, [&] { heap.copy(other, 0, a, 0, 0); });
    reject(3, [&] { heap.clear(other); });
    for (int32_t i = 0; i != 5; ++i) {
        CHECK(heap.element(a, i) == i + 1);
    }
    for (int32_t i = 0; i != 3; ++i) {
        CHECK(heap.element(b, i) == 0);
    }
    heap.copy(a, 0, a, 1, 4);
    heap.copy(a, 1, b, 0, 3);
    heap.copy(a, 1, a, 0, 4);
    for (int32_t i = 0; i != 4; ++i) {
        CHECK(heap.element(a, i) == i + 1);
    }
    CHECK(heap.element(a, 4) == 4);
    heap.clear(b, 1, 1);
    CHECK(heap.element(b, 0) == 1 && heap.element(b, 1) == 0 && heap.element(b, 2) == 3);
    heap.clear(b);
    CHECK(heap.element(b, 0) == 0 && heap.element(b, 1) == 0 && heap.element(b, 2) == 0);
}

void test_attach() {
    // The first plan and every attached plan may die before their objects.
    Storage heap(fixture());
    const auto first = heap.object(derived);
    const auto array = heap.array(1);
    heap.write(first, buffer, array);
    heap.set_element(array, 0, 56);
    constexpr uint32_t extra = 0x04000008;
    constexpr uint32_t late = 0x04000009;
    auto second = fixture();
    second.fields.clear();
    second.fields[extra] = {{Kind::I32}, unrelated};
    second.fields[late] = {{Kind::I32}, base};
    // An attempt to extend a live inherited prefix must publish no fields.
    reject(3, [&] { heap.attach(second); });
    second.fields.erase(late);
    second.fields[extra].type = {Kind::Array};
    heap.attach(second);
    heap.attach(second);
    second = {};
    const auto next = heap.object(unrelated);
    heap.write(next, extra, heap.read(first, buffer));
    CHECK(heap.element(heap.read(next, extra), 0) == 56);
    heap.attach(fixture());
    auto conflict = fixture();
    conflict.fields[number].type = {Kind::Array};
    reject(3, [&] { heap.attach(conflict); });
    conflict = fixture();
    Image foreign{};
    conflict.image = &foreign;
    reject(3, [&] { heap.attach(conflict); });
    heap.write(first, number, 42);
    CHECK(heap.read(first, number) == 42 && heap.read(next, extra) == array);
}

void test_imported_prefix() {
    constexpr uint32_t parent = 0x01000009;
    constexpr uint32_t ancestor = 0xe1020002;
    constexpr uint32_t short_field = 0xe3020001;
    constexpr uint32_t byte_field = 0xe3020002;
    constexpr uint32_t object_field = 0xe3020003;
    auto local = fixture();
    local.classes[base].base = parent;
    local.classes[base].instance_supported = false;
    local.classes[derived].instance_supported = false;
    Storage heap(local);
    const auto existing = heap.object(unrelated);
    auto bound = local;
    bound.classes[base].instance_supported = true;
    bound.classes[derived].instance_supported = true;
    bound.classes[parent].instance_supported = true;
    bound.classes[parent].base = ancestor;
    bound.classes[ancestor].instance_supported = true;
    bound.fields[short_field] = {{Kind::I32, 6}, ancestor, false, false, 6, 0, 0x04000001};
    bound.fields[byte_field] = {{Kind::I32, 5}, parent, false, false, 5, 0, 0x04000002};
    bound.fields[object_field] = {{Kind::Object}, parent, false, false, 28, 0, 0x04000003};

    // A failed attach cannot publish new bases or enable the local child.
    auto invalid = bound;
    invalid.fields[0x04000008] = {{Kind::I32}, unrelated};
    reject(3, [&] { heap.attach(invalid); });
    reject(5, [&] { heap.object(derived); });
    reject(3, [&] { heap.object(parent); });
    heap.attach(bound);
    const auto object = heap.object(derived);
    heap.write(object, number, 0x45678123u);
    heap.write(object, short_field, 0xfacadeadu);
    heap.write(object, byte_field, 0xfacadeadu);
    heap.write(object, object_field, existing);
    heap.attach(local);
    heap.attach(bound);
    CHECK(heap.read(object, number) == 0x45678123u);
    CHECK(heap.read(object, short_field) == 0xffffdeadu);
    CHECK(heap.read(object, byte_field) == 0xadu);
    CHECK(heap.read(object, object_field) == existing);

    invalid = bound;
    invalid.classes[parent].base = 0;
    reject(3, [&] { heap.attach(invalid); });
    invalid = bound;
    invalid.fields[byte_field].definition = 0x04000001;
    reject(3, [&] { heap.attach(invalid); });
    invalid = bound;
    invalid.classes.erase(unrelated);
    reject(3, [&] { heap.attach(invalid); });
    CHECK(heap.read(object, object_field) == existing && heap.read(object, short_field) == 0xffffdeadu);
}

void test_invalid_layout() {
    auto plan = fixture();
    plan.classes[base].base = derived;
    plan.classes[unrelated].abstract = true;
    Storage heap(plan);
    reject(3, [&] { heap.object(derived); });
    reject(3, [&] { heap.object(0x02000000); });
    reject(5, [&] { heap.object(unrelated); });
    CHECK(heap.array(0));
    auto unsupported = fixture();
    unsupported.classes[base].instance_supported = false;
    Storage denied(unsupported);
    reject(5, [&] { denied.object(derived); });
    auto inherited = fixture();
    inherited.classes[base].abstract = true;
    Storage allowed(inherited);
    const auto instance = allowed.object(derived);
    allowed.write(instance, number, 31);
    CHECK(allowed.read(instance, number) == 31);
    reject(5, [&] { allowed.object(base); });
}

}  // namespace

int main() {
    test_fields();
    test_objects_and_clones();
    test_wide_fields();
    test_wide_budget();
    test_bounds_and_budget();
    test_array_operations();
    test_attach();
    test_imported_prefix();
    test_invalid_layout();
    std::puts("TASK-027/031 typed storage OK");
}
