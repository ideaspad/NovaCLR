#include "aot/managed_ir.h"
#include "base/kernel.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <set>

namespace {
using namespace novaclr;

void require(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "proof invariant failed at line %d\n", line);
        std::exit(EXIT_FAILURE);
    }
}

// Descriptor-only tests. No synthetic IR is handed to an execution engine.
ir::CheckedMethod example() {
    ir::CheckedMethod method;
    method.argument_count = 1;
    method.local_count = 1;
    method.slot_count = 4;
    method.locals = {{ir::Kind::I32, 1}};
    method.instructions = {{ir::Op::Managed, 0, 0, 1, 0}, {ir::Op::Ret, 0, 0, 0, 5}};
    method.proofs = {{0, ir::Op::Brtrue, {}, {}, false, 5, 5}};
    ir::ManagedSite call{};
    call.op = ir::ManagedOp::Call;
    call.count = 1;
    call.result = {ir::Kind::I32, 1};
    call.binding.symbol = 1;
    call.binding.value = call.result;
    call.binding.parameters = {{ir::Kind::ByRef, 1}};
    call.input_facts.resize(1);
    call.roots = {{0, {ir::Kind::ByRef, 1}}};
    method.sites.push_back(call);
    return method;
}

void stale(const ir::CheckedMethod& method, int line) {
    try {
        aot::describe_managed_ir(method);
    } catch (const Failure& f) {
        require(f.code == Error::BadImage && f.il_offset == 0, line);
        return;
    }
    require(false, line);
}
}  // namespace

int main() {
    using namespace novaclr;
    const auto base = example();
    const auto expected = aot::describe_managed_ir(base);
    require(!expected.empty() && expected.front() == 5, __LINE__);
    std::set<std::vector<std::uint32_t>> encodings{expected};
    const auto change = [&](auto fn, int line) {
        auto copy = base;
        fn(copy);
        require(encodings.insert(aot::describe_managed_ir(copy)).second, line);
    };
    // A mutation must differ both from baseline and from every other
    // mutation. In particular a guarantee about one input cannot alias
    // the same guarantee attached to a different branch operand.
    for (unsigned index = 0; index != 3; ++index) {
        const auto fact = [&](auto edit, int line) {
            change([&](auto& m) {
                auto& proof = m.proofs[0];
                edit(index == 0 ? proof.left : index == 1 ? proof.right : m.sites[0].input_facts[0]);
            }, line);
        };
        fact([](auto& f) { f.kind = ir::FactKind::I32; }, __LINE__);
        fact([](auto& f) { f.bits = 1; }, __LINE__);
        fact([](auto& f) { f.element_type = 1; }, __LINE__);
        fact([](auto& f) { f.object_type = 1; }, __LINE__);
        fact([](auto& f) { f.kind = ir::FactKind::NativeLength; }, __LINE__);
        fact([](auto& f) { f.kind = ir::FactKind::BelowUnsigned; }, __LINE__);
        fact([](auto& f) { f.kind = ir::FactKind::MaybeReference; }, __LINE__);
        for (auto key : {1u, 0x80000001u}) {
            fact([&](auto& f) { f.length_key = key; }, __LINE__);
            fact([&](auto& f) { f.order_key = key; }, __LINE__);
        }
    }
    const auto binding = [&](auto edit, int line) {
        change([&](auto& m) {
            auto& b = m.sites[0].binding;
            edit(b);
            require(!(b == base.sites[0].binding), line);
        }, line);
    };
    binding([](auto& b) { ++b.symbol; }, __LINE__);
    binding([](auto& b) { ++b.service; }, __LINE__);
    binding([](auto& b) { ++b.constrained_type; }, __LINE__);
    binding([](auto& b) { ++b.receiver_type; }, __LINE__);
    binding([](auto& b) { b.constructor = true; }, __LINE__);
    binding([](auto& b) { b.delegate = true; }, __LINE__);
    binding([](auto& b) { ++b.function; }, __LINE__);
    binding([](auto& b) { b.string_length = 0; }, __LINE__);
    binding([](auto& b) { b.writes_last_argument = true; }, __LINE__);
    binding([](auto& b) { b.writes_receiver = true; }, __LINE__);
    binding([](auto& b) { b.numeric = ir::Numeric::Div; }, __LINE__);
    binding([](auto& b) { b.unaligned = 1; }, __LINE__);
    binding([](auto& b) { b.readonly_element = true; }, __LINE__);
    binding([](auto& b) { b.transfer = ir::CallTransfer::Tail; }, __LINE__);
    binding([](auto& b) { b.transfer = ir::CallTransfer::Jump; }, __LINE__);
    binding([](auto& b) { b.vararg_start = 0; }, __LINE__);
    binding([](auto& b) { b.returns_typed_reference = true; }, __LINE__);
    binding([](auto& b) { b.argument_frame = true; }, __LINE__);
    binding([](auto& b) { b.nonzero_result = true; }, __LINE__);
    binding([](auto& b) { b.host_callback = true; }, __LINE__);
    binding([](auto& b) { b.readonly_field = true; }, __LINE__);
    binding([](auto& b) { b.readonly_receiver = true; }, __LINE__);
    for (unsigned index = 0; index != 6; ++index) {
        const auto type = [&](auto edit, int line) {
            change([&](auto& m) {
                auto& s = m.sites[0];
                auto& b = s.binding;
                ir::ValueType* all[] = {&m.locals[0], &s.result, &b.owner, &b.value,
                                        &b.parameters[0], &s.roots[0].value};
                edit(*all[index]);
            }, line);
        };
        type([](auto& t) { t.kind = ir::Kind::TypedRef; }, __LINE__);
        type([](auto& t) { ++t.type; }, __LINE__);
        type([](auto& t) { t.readonly_byref = true; }, __LINE__);
    }
    change([](auto& m) { ++m.sites[0].roots[0].slot; }, __LINE__);
    change([](auto& m) { m.sites[0].roots.clear(); }, __LINE__);
    for (const auto mode : {ir::CallTransfer::Jump, ir::CallTransfer::Tail}) {
        auto method = base;
        auto& site = method.sites[0];
        site.binding.transfer = mode;
        require(!aot::managed_resume_points(method)[1], __LINE__);
        site.switch_selector = 0;
        stale(method, __LINE__);
        site.switch_selector = UINT64_C(0x100000000);
        site.switch_targets = {5};
        stale(method, __LINE__);
        site.switch_targets.clear();
        site.switch_fallthrough = 5;
        stale(method, __LINE__);
    }
    change([](auto& m) { m.sites[0].roots[0].value.kind = ir::Kind::Resource; }, __LINE__);
    auto method = base;
    method.proofs[0].left.length_key = 4;
    method.sites[0].input_facts[0].length_key = 8;
    const auto complete = aot::describe_managed_ir(method);
    const std::vector<std::uint32_t> tail{0x4e434c31u, 3u, 4u, 0u, 8u};
    require(complete.front() == 6 && complete.size() == expected.size() + tail.size(), __LINE__);
    require(std::equal(tail.begin(), tail.end(), complete.end() - tail.size()), __LINE__);
    method.proofs[0].right.order_key = 7;
    const auto ordered = aot::describe_managed_ir(method);
    const std::vector<std::uint32_t> order_tail{0x4e434f31u, 3u, 0u, 7u, 0u};
    require(ordered.front() == 7 && ordered.size() == complete.size() + order_tail.size(), __LINE__);
    require(std::equal(order_tail.begin(), order_tail.end(), ordered.end() - order_tail.size()), __LINE__);
    method = base;
    method.sites[0].op = ir::ManagedOp::FieldAddress;
    method.sites[0].input_facts.clear();
    method.sites[0].result = {ir::Kind::ByRef, 1, false};
    const auto writable_field = aot::describe_managed_ir(method);
    method.sites[0].result.readonly_byref = true;
    require(aot::describe_managed_ir(method) != writable_field, __LINE__);
    method = base;
    method.sites[0].input_facts.resize(2);
    stale(method, __LINE__);
    method = base;
    method.sites[0].il_offset = 1;
    stale(method, __LINE__);
    std::printf("Static IR %zu distinct proof mutations and stale records rejected\n", encodings.size() - 1);
}

