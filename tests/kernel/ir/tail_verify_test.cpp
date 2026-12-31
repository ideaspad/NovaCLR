#include "il/verify.h"
#include "interp/slot_code.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using namespace novaclr;
using ir::CallTransfer;
using ir::FactKind;
using ir::Kind;
using ir::ManagedOp;
using V = ir::ValueType;
using Body = std::vector<std::uint8_t>;
constexpr V i32{Kind::I32, 8};
constexpr V ref{Kind::Ref, 20};
constexpr V address{Kind::ByRef, 8};
const Body jump{0x27, 1, 0, 0, 6};
const Body tail{2, 0xfe, 0x14, 0x28, 1, 0, 0, 6, 0x2a};

void check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

// Keep authority separate from the token binder. A normal resolvable
// method need not be an approved continuation replacement.
struct Caller {
    il::ManagedInput input;
    ir::ManagedBinding target;

    Caller() {
        input.arguments = {i32};
        input.result = i32;
        input.bind = [](void* p, ManagedOp op, std::uint32_t token, std::uint32_t) {
            check(op == ManagedOp::Call && token == 0x06000001, "unexpected call resolution");
            return static_cast<Caller*>(p)->target;
        };
        input.can_transfer = [](void*, std::uint32_t id) { return id == 41; };
        target.symbol = 41;
        target.parameters = {i32};
        target.value = i32;
    }

    interp::SlotCode compile(const Body& body) {
        const auto checked = il::verify({{body.data(), static_cast<std::uint32_t>(body.size())},
            static_cast<std::uint32_t>(input.arguments.size()),
            static_cast<std::uint32_t>(input.locals.size()),
            3, true, input.result.kind != Kind::Void, this, nullptr, &input});
        return interp::encode(checked);
    }

    void reject(const Body& body, unsigned offset, Error code = Error::BadImage) {
        try {
            compile(body);
        } catch (const Failure& failure) {
            check(failure.il_offset == offset && failure.code == code && !failure.steps, failure.reason);
            return;
        }
        check(false, "unexpectedly admitted invalid control transfer");
    }
};

void test_argument_windows() {
    Caller c;
    c.input.argument_facts = {{FactKind::I32, 9}};
    c.input.locals = {ref};
    const auto code = c.compile({0x1d, 0x10, 0, 0x27, 1, 0, 0, 6});
    const auto& transfer = code.sites.at(0);
    check(transfer.binding.transfer == CallTransfer::Jump && transfer.il_offset == 3 &&
          transfer.source == 0 && transfer.count == 1 && transfer.result.kind == Kind::Void &&
          transfer.binding.value == i32 && transfer.roots == std::vector<ir::Root>{{1, ref}},
          "jmp must forward current arguments without moving the local");
    check(transfer.input_facts.size() == 1 && transfer.input_facts[0] == ir::Fact{FactKind::I32, 7},
          "jmp reused pre-starg input facts");

    c.target.parameters.push_back(i32);
    c.reject(jump, 0);
    const auto different = c.compile({2, 0x18, 0xfe, 0x14, 0x28, 1, 0, 0, 6, 0x2a});
    const auto& site = different.sites.at(0);
    check(site.binding.transfer == CallTransfer::Tail && site.source == 2 &&
          site.count == 2 && site.destination == 2 && site.result == i32 &&
          site.input_facts == std::vector<ir::Fact>{{FactKind::I32, 9}, {FactKind::I32, 2}},
          "tail call must use the outgoing evaluation stack");
}

void test_empty_frames() {
    Caller c;
    c.input.arguments.clear();
    c.input.result = {};
    c.target.parameters.clear();
    c.target.value = {};
    const auto jump_code = c.compile(jump);
    check(jump_code.slot_count == 0 && jump_code.sites.at(0).count == 0, "zero-argument jmp");
    const auto tail_code = c.compile({0xfe, 0x14, 0x28, 1, 0, 0, 6, 0x2a});
    check(tail_code.slot_count == 0 && tail_code.sites.at(0).count == 0 &&
          tail_code.sites.at(0).binding.transfer == CallTransfer::Tail, "void tail call");
}

void test_rejections() {
    Caller c;
    c.reject({2, 0x27, 1, 0, 0, 6}, 1);
    c.reject({2, 2, 0xfe, 0x14, 0x28, 1, 0, 0, 6, 0x2a}, 2);
    c.reject({2, 0xfe, 0x14, 0x28, 1, 0, 0, 6, 0, 0x2a}, 1);
    c.reject({0x0f, 0, 0x26, 0x27, 1, 0, 0, 6}, 3, Error::Unsupported);
    c.input.locals = {address};
    c.reject(tail, 1, Error::Unsupported);
    c.input.locals.clear();
    c.target.value = {};
    c.reject(tail, 1);
    c.target.value = i32;
    c.target.service = 3;
    c.reject(jump, 0, Error::Unsupported);
    c.target.service = 0;
    c.target.symbol = 42;
    c.reject(tail, 1, Error::Unsupported);
    c.target.symbol = 41;
    c.input.can_transfer = nullptr;
    c.reject(jump, 0, Error::Unsupported);
    const auto normal = c.compile({2, 0x28, 1, 0, 0, 6, 0x2a});
    check(normal.sites.at(0).binding.transfer == CallTransfer::Normal, "ordinary call was replaced");
}

void test_break() {
    Caller c;
    // Preserve both the top operand and its GC description at the stop.
    const auto code = c.compile({0x14, 1, 0x26, 2, 0x2a});
    const auto& stop = code.sites.at(1);
    check(stop.op == ManagedOp::Break && !stop.count && stop.result.kind == Kind::Void &&
          stop.roots == std::vector<ir::Root>{{1, {Kind::Ref, 0}}}, "break dropped live root");
}

}  // namespace

int main() {
    try {
        test_argument_windows();
        test_empty_frames();
        test_rejections();
        test_break();
        std::puts("Managed transfer admission OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Unexpected IL %u: %s\n", failure.il_offset, failure.reason);
        return 1;
    }
}
