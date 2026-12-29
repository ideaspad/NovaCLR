#include "ir/stack_types.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {
using namespace novaclr::ir::stack;

constexpr uint32_t token = 0x06000023;
constexpr Type i32{Element::I4};
constexpr Type i64{Element::I8};
constexpr Type native{Element::NativeInt};
constexpr Type f32{Element::R4};
constexpr Type f64{Element::R8};
constexpr Type object{Element::Class, 11, 21};
constexpr Type aggregate{Element::ValueType, 11, 22, 33};
constexpr Type byref{Element::I4, 0, 0, 0, Access::Writable};
constexpr Type readonly_ref{Element::I4, 0, 0, 0, Access::ReadOnly};

void check(bool condition, int line) {
    if (!condition) {
        std::fprintf(stderr, "stack_types_test.cpp:%d failed\n", line);
        std::exit(1);
    }
}

#define CHECK(test) check((test), __LINE__)

bool same_slots(const std::vector<Slot>& left, const std::vector<Slot>& right) {
    if (left.size() != right.size()) {
        return false;
    }
    for (size_t i = 0; i < left.size(); ++i) {
        const auto& a = left[i];
        const auto& b = right[i];
        if (!same_storage(a.type, b.type) || a.type.access != b.type.access ||
            a.lifetime != b.lifetime || a.initialized != b.initialized || a.is_null != b.is_null) {
            return false;
        }
    }
    return true;
}

template<class Operation>
void reject(const State& state, uint32_t il, Operation operation, int32_t status = 3) {
    const auto before = state;
    try {
        operation();
        CHECK(false);
    } catch (const novaclr::ir::Error& error) {
        CHECK(error.status == status && error.token == token && error.il_offset == il);
        CHECK(error.reason && *error.reason);
    }
    CHECK(same_slots(before.variables(), state.variables()));
    CHECK(same_slots(before.evaluation(), state.evaluation()));
}

void test_calls_and_returns() {
    State s(token, 5, {{i32, i64, f32, native}, i64});
    s.push(object, 1);
    for (uint32_t i = 0; i < 4; ++i) {
        s.load_argument(i, i + 2);
    }
    const auto& stack = s.evaluation();
    CHECK(stack[1].kind() == Kind::I32 && stack[2].kind() == Kind::I64);
    CHECK(stack[3].kind() == Kind::Float && stack[4].kind() == Kind::NativeInt);
    reject(s, 8, [&] { s.duplicate(8); });
    reject(s, 9, [&] { s.call({{}, i32}, 9); });
    reject(s, 10, [&] { s.call({{i32, i64, f64, i64}, i32}, 10); });
    reject(s, 12, [&] { s.call({{i64, i32, f32, native}, i32}, 12); });
    s.call({{{Element::U1}, {Element::U8}, f64, {Element::NativeUInt}}, i32}, 13);
    CHECK(stack.size() == 2 && stack[0].root() == Root::Object && stack[1].kind() == Kind::I32);
    reject(s, 15, [&] { s.check_return(15); });
    s.call({{object, i32}, i64}, 16);
    CHECK(stack.size() == 1 && stack[0].kind() == Kind::I64);
    s.check_return(21);
    s.call({{i64}, {}}, 22);
    CHECK(stack.empty());
    reject(s, 23, [&] { s.check_return(23); });
    reject(s, 24, [&] { s.call({{i32}, i64}, 24); });
    reject(s, 25, [&] { s.pop(25); });
    s.call({{}, native}, 26);
    reject(s, 27, [&] { s.check_return(27); });
    State empty(token, 0, {});
    empty.call({}, 1);
    empty.check_return(2);
    reject(empty, 3, [&] { empty.push_null(3); });
}

void test_join_identity_and_roots() {
    State entry(token, 2, {{}, object});
    auto left = entry;
    auto right = entry;
    left.push_null(2);
    right.push(object, 3);
    CHECK(left.evaluation()[0].kind() == Kind::Null);
    left.check_return(4);
    CHECK(left.merge(right, 5));
    CHECK(!left.merge(right, 5));
    CHECK(left.evaluation()[0].kind() == Kind::Reference && left.evaluation()[0].root() == Root::Object);
    left.check_return(6);
    auto null_edge = entry;
    null_edge.push_null(7);
    CHECK(!left.merge(null_edge, 8));
    CHECK(!null_edge.merge(null_edge, 8));
    reject(left, 9, [&] { (void)left.merge(entry, 9); });
    auto other_module = entry;
    other_module.push({Element::Class, 12, 21}, 9);
    reject(left, 10, [&] { (void)left.merge(other_module, 10); });
    State foreign(token, 2, {{}, object});
    foreign.push(object, 10);
    reject(left, 11, [&] { (void)left.merge(foreign, 11); });

    // A late conflict must not commit a null-to-reference widening.
    auto incoming = entry;
    incoming.push(object, 11);
    incoming.push(aggregate, 12);
    CHECK(incoming.evaluation()[1].root() == Root::Aggregate);
    for (const auto bad : {Type{Element::ValueType, 12, 22, 33}, Type{Element::ValueType, 11, 23, 33},
                           Type{Element::ValueType, 11, 22, 34}, i32, native, i64, f32}) {
        auto destination = null_edge;
        destination.push(bad, 13);
        reject(destination, 14, [&] { (void)destination.merge(incoming, 14); });
    }
    auto good = null_edge;
    good.push(aggregate, 15);
    CHECK(good.merge(incoming, 16));
    CHECK(good.evaluation()[1].type.root_layout == 33);
    good.call({{object, aggregate}, {}}, 17);
    CHECK(good.evaluation().empty());

    auto wide = entry;
    wide.push(i64, 18);
    auto machine = entry;
    machine.push(native, 19);
    reject(wide, 20, [&] { (void)wide.merge(machine, 20); });
    auto single = entry;
    single.push(f32, 21);
    auto twice = entry;
    twice.push(f64, 22);
    CHECK(!single.merge(twice, 23));
    CHECK(!twice.merge(single, 23));
    CHECK(same_slots(single.evaluation(), twice.evaluation()));
    State scalar(token, 3, {{}, i32}, {{Element::U1}, {Element::NativeUInt}}, true);
    auto left_numeric = scalar;
    left_numeric.load_local(0, 24);
    left_numeric.load_local(1, 25);
    left_numeric.call({{}, {Element::U8}}, 26);
    auto right_numeric = scalar;
    right_numeric.push(i32, 24);
    right_numeric.push(native, 25);
    right_numeric.call({{}, i64}, 26);
    CHECK(!right_numeric.merge(left_numeric, 27));
    CHECK(!left_numeric.merge(right_numeric, 27));
    CHECK(same_slots(left_numeric.evaluation(), right_numeric.evaluation()));
    CHECK(left_numeric.variables()[0].type.element == Element::U1);
    CHECK(left_numeric.variables()[1].type.element == Element::NativeUInt);
}

void test_definite_assignment() {
    State entry(token, 2, {{native}, {}}, {i32, object, byref});
    CHECK(entry.variables().size() == 4 && entry.variables()[2].root() == Root::Object);
    reject(entry, 1, [&] { entry.load_local(1, 1); });
    reject(entry, 2, [&] { entry.address_local(0, 2); });
    reject(entry, 3, [&] { entry.load_argument(UINT32_MAX, 3); });
    reject(entry, 4, [&] { entry.load_local(UINT32_MAX, 4); });
    auto branch = entry;
    branch.push_null(5);
    reject(branch, 6, [&] { branch.store_local(0, 6); });
    branch.store_local(1, 7);
    branch.load_local(1, 8);
    CHECK(branch.evaluation()[0].kind() == Kind::Reference);
    reject(branch, 9, [&] { branch.check_return(9); });
    branch.store_heap_value(object, 10);
    CHECK(branch.merge(entry, 11));
    CHECK(!branch.merge(entry, 11));
    reject(branch, 12, [&] { branch.load_local(1, 12); });
    branch.check_return(13);

    State initialized(token, 2, {}, {i32, byref}, true);
    initialized.load_local(0, 1);
    initialized.pop(2);
    reject(initialized, 3, [&] { initialized.load_local(1, 3); });
    reject(initialized, 4, [&] { initialized.push({}, 4); });
    reject(initialized, 5, [&] { initialized.push({Element::Class}, 5); });
    reject(initialized, 6, [&] { initialized.push({Element::Pointer}, 6); }, 5);
    reject(initialized, 7, [&] { initialized.call({{{}}, {}}, 7); });
    Type restricted = aggregate;
    restricted.byref_like = true;
    reject(initialized, 8, [&] { initialized.push(restricted, 8); }, 5);
}

void test_managed_addresses() {
    State entry(token, 2, {{byref, i32}, byref}, {i32, byref, {Element::U1}}, true);
    auto external = entry;
    external.load_argument(0, 1);
    external.check_return(2);
    CHECK(external.evaluation()[0].root() == Root::Interior);
    external.call({{byref}, byref}, 3);
    external.check_return(4);
    reject(external, 5, [&] { external.store_heap_value(byref, 5); });
    reject(external, 6, [&] { external.store_heap_value(object, 6); });
    auto local = entry;
    local.address_local(0, 2);
    reject(local, 7, [&] { local.check_return(7); });
    local.call({{byref}, byref}, 8);
    reject(local, 9, [&] { local.check_return(9); });
    auto joined = external;
    CHECK(joined.merge(local, 10));
    CHECK(!joined.merge(external, 10));
    reject(joined, 11, [&] { joined.check_return(11); });
    local.store_local(1, 12);
    external.store_local(1, 13);
    CHECK(external.merge(local, 14));
    external.load_local(1, 15);
    reject(external, 16, [&] { external.check_return(16); });
    reject(local, 17, [&] { local.address_local(1, 17); });
    local.address_argument(1, 18);
    local.store_argument(0, 19);
    local.load_argument(0, 20);
    reject(local, 21, [&] { local.check_return(21); });
    local.load_indirect(i32, 22);
    CHECK(local.evaluation()[0].kind() == Kind::I32);
    local.pop(23);
    local.address_local(2, 24);
    reject(local, 25, [&] { local.load_indirect(i32, 25); });
    reject(local, 26, [&] { local.call({{byref}, {}}, 26); });
    local.push(i32, 27);
    local.store_indirect({Element::U1}, 28);
    CHECK(local.evaluation().empty());

    auto read_only = entry;
    read_only.address_local(0, 29, true);
    CHECK(joined.merge(read_only, 30));
    CHECK(!joined.merge(read_only, 30));
    reject(joined, 31, [&] { joined.call({{byref}, {}}, 31); });
    joined.push(i32, 32);
    reject(joined, 33, [&] { joined.store_indirect(i32, 33); });
    joined.pop(34);
    joined.call({{readonly_ref}, {}}, 35);
    reject(joined, 36, [&] { joined.push(byref, 36); });
    joined.push_null(37);
    reject(joined, 38, [&] { joined.call({{readonly_ref}, {}}, 38); });
}

}  // namespace

int main() {
    try {
        test_calls_and_returns();
        test_join_identity_and_roots();
        test_definite_assignment();
        test_managed_addresses();
    } catch (const novaclr::ir::Error& e) {
        std::fprintf(stderr, "unexpected error %d at %08x IL_%04x: %s\n",
                     e.status, e.token, e.il_offset, e.reason);
        return 1;
    }
    std::puts("TASK-026 typed stack, joins, calls, roots and managed addresses OK");
}
