#include "il/verify.h"
#include "interp/slot_code.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using namespace novaclr;
using ir::Kind;
using ir::ManagedOp;
using V = ir::ValueType;
using Body = std::vector<std::uint8_t>;
constexpr V integer{Kind::I32, 8};
constexpr V native{Kind::NativeInt, 24};
constexpr V vector_type{Kind::Ref, 40};
constexpr V address{Kind::ByRef, 8};
constexpr V controlled{Kind::ByRef, 8, true};

void check(bool ok, const char* why) {
    if (!ok) {
        std::fprintf(stderr, "%s\n", why);
        std::exit(1);
    }
}

interp::SlotCode compile(const Body& body, const std::vector<V>& args, const std::vector<V>& locals = {}) {
    il::ManagedInput input;
    input.arguments = args;
    input.locals = locals;
    input.primitive = [](void*, std::uint8_t id) { return static_cast<std::uint32_t>(id); };
    input.describe = [](void*, std::uint32_t id) { return V{Kind::I32, id}; };
    input.bind = [](void*, ManagedOp op, std::uint32_t token, std::uint32_t) {
        ir::ManagedBinding target{};
        target.symbol = token == 0x01000001 ? integer.type : 0;
        target.value = integer;
        if (op == ManagedOp::ElementAddress) {
            target.owner = vector_type;
        } else if (op == ManagedOp::FieldAddress) {
            target.symbol = token;
            target.owner = {Kind::Value, 42};
        } else if (op == ManagedOp::Call) {
            target.parameters = {address};
            target.value = {};
        }
        return target;
    };
    return interp::encode(il::verify({{body.data(), static_cast<std::uint32_t>(body.size())},
                                      static_cast<std::uint32_t>(args.size()),
                                      static_cast<std::uint32_t>(locals.size()),
                                      4, false, false, nullptr, nullptr, &input}));
}

void rejects(const Body& body, std::vector<V> args, unsigned offset, Error code = Error::BadImage,
             std::vector<V> locals = {}) {
    try {
        compile(body, args, locals);
    } catch (const Failure& e) {
        if (e.code == code && e.il_offset == offset) return;
        std::fprintf(stderr, "Expected %u, got %u: %s\n", offset, e.il_offset, e.reason);
        std::exit(1);
    }
    check(false, "invalid memory operation reached slot encoding");
}

const ir::ManagedSite& site(const interp::SlotCode& body, ManagedOp op) {
    for (const auto& candidate : body.sites) {
        if (candidate.op == op) return candidate;
    }
    std::fprintf(stderr, "missing memory site\n");
    std::exit(1);
}

void check_blocks() {
    // A raw copy may read another element width. The VM must prove the
    // concrete ranges and storage layouts before touching either one.
    const V byte_address{Kind::ByRef, 5};
    for (std::uint8_t alignment : Body{1, 2, 4}) {
        const auto raw = compile({2, 3, 4, 0xfe, 0x12, alignment, 0xfe, 0x17, 0x2a},
                                 {address, byte_address, native});
        const auto& copy = site(raw, ManagedOp::CopyBlock);
        check(copy.count == 3 && copy.il_offset == 3 && copy.binding.unaligned == alignment &&
              copy.binding.value == native && copy.result.kind == Kind::Void, "bad raw transfer");
        const auto load = compile({2, 0xfe, 0x12, alignment, 0x71, 1, 0, 0, 1, 0x26, 0x2a},
                                  {address});
        check(site(load, ManagedOp::LoadIndirect).binding.unaligned == alignment, "lost alignment");
    }
    const auto init = compile({2, 0x15, 0x1a, 0xfe, 0x18, 0x2a}, {address});
    check(site(init, ManagedOp::InitBlock).binding.value.kind == Kind::I32, "bad fill count");
    const Body object{2, 3, 0x70, 1, 0, 0, 1, 0x2a};
    const auto typed = compile(object, {address, controlled});
    const auto& copy = site(typed, ManagedOp::CopyObject);
    check(copy.count == 2 && copy.binding.symbol == integer.type && copy.binding.value == integer,
          "typed transfer lost its layout identity");
    rejects(object, {byte_address, address}, 2);
    rejects(object, {address, byte_address}, 2);
    rejects(object, {controlled, address}, 2);
    rejects({2, 3, 0x70, 2, 0, 0, 1, 0x2a}, {address, address}, 2);
    const Body raw{2, 3, 4, 0xfe, 0x17, 0x2a};
    compile(raw, {address, controlled, integer});
    rejects(raw, {native, address, integer}, 3);
    rejects(raw, {address, native, integer}, 3);
    rejects(raw, {address, address, {Kind::I64, 10}}, 3);
    rejects(raw, {controlled, address, integer}, 3);
    rejects({2, 3, 4, 0xfe, 0x18, 0x2a}, {address, native, integer}, 3);
    rejects({2, 0xfe, 0x12, 3, 0x4a, 0x26, 0x2a}, {address}, 1);
    // A constant byte count cannot establish a whole-local assignment.
    rejects({0x12, 0, 2, 0x1a, 0xfe, 0x17, 0x2a}, {address}, 4, Error::Unsupported, {integer});
    rejects({2, 0x12, 0, 0x1a, 0xfe, 0x17, 0x2a}, {address}, 4, Error::Unsupported, {integer});
    rejects({0x12, 0, 0x16, 0x1a, 0xfe, 0x18, 0x2a}, {}, 4, Error::Unsupported, {integer});
}

void check_permissions() {
    rejects({0x2a}, {{Kind::I32, 8, true}}, 0);
    rejects({0x2a}, {{Kind::ByRef, 0, true}}, 0);
    // Merge a writable byref and a readonly. ldelema byref. Both paths
    // refer to the same type, but only a read is safe after the join.
    const Body join{2, 0x2d, 11, 3, 0x16, 0xfe, 0x1e, 0x8f, 1, 0, 0, 1, 0x2b, 1, 4};
    const std::vector<V> args{integer, vector_type, address};
    const auto arm = [&](Body suffix) {
        auto body = join;
        body.insert(body.end(), suffix.begin(), suffix.end());
        return body;
    };
    const auto read = compile(arm({0x4a, 0x26, 0x2a}), args);
    const auto& load = site(read, ManagedOp::LoadIndirect);
    const auto& at = site(read, ManagedOp::ElementAddress);
    check(at.binding.readonly_element && at.result == controlled && at.il_offset == 5,
          "element address lost controlled mutability");
    check(load.binding.owner == controlled && load.roots.back().value == controlled,
          "merge upgraded a controlled address");
    compile(arm({0x71, 1, 0, 0, 1, 0x26, 0x2a}), args);
    rejects(arm({0x16, 0x54, 0x2a}), args, 16);
    rejects(arm({0x25, 0x16, 0x54, 0x26, 0x2a}), args, 17);
    rejects(arm({0xfe, 0x15, 1, 0, 0, 1, 0x2a}), args, 15);
    rejects(arm({0x28, 1, 0, 0, 6, 0x2a}), args, 15);
    const auto saved = compile(arm({0x0a, 6, 0x4a, 0x26, 0x2a}), args, {address});
    check(saved.locals[0] == controlled && site(saved, ManagedOp::LoadIndirect).binding.owner == controlled,
          "a local upgraded an incoming readonly address");
    rejects(arm({0x0a, 6, 0x16, 0x54, 0x2a}), args, 18, Error::BadImage, {address});
    rejects(arm({0x16, 0x1a, 0xfe, 0x18, 0x2a}), args, 17);
    auto cold = arm({0x16, 0x54, 0x2a});
    cold[0] = 0x17;
    rejects(cold, args, 16);

    // The first visit to IL_000c sees only the mutable argument. The back
    // edge introduces the controlled array element. The write must be
    // revisited and rejected even though it succeeded on the first pass.
    rejects({2, 0x2b, 9, 3, 0x16, 0xfe, 0x1e, 0x8f, 1, 0, 0, 1,
             0x25, 0x16, 0x54, 0x26, 0x2b, 0xf1}, {address, vector_type}, 14);

    constexpr V owner{Kind::ByRef, 42, true};
    const auto field = compile({2, 0x7c, 1, 0, 0, 4, 0x0a, 6, 0x4a, 0x26, 0x2a}, {owner}, {address});
    check(site(field, ManagedOp::FieldAddress).result == controlled &&
          site(field, ManagedOp::LoadIndirect).binding.owner == controlled &&
          field.locals[0] == controlled, "readonly field projection lost permission");
    rejects({2, 0x7c, 1, 0, 0, 4, 0x16, 0x54, 0x2a}, {owner}, 7);
    rejects({2, 0x7c, 1, 0, 0, 4, 0x0a, 6, 0x28, 1, 0, 0, 6, 0x2a},
            {owner}, 8, Error::BadImage, {address});
    // The stack is empty at the loop header. A newly restricted local
    // must still invalidate an earlier copy into a second local.
    rejects({2, 0x0a, 6, 0x0b, 7, 0x16, 0x54, 3, 0x7c, 1, 0, 0, 4, 0x0a, 0x2b, 0xf2},
            {address, owner}, 6, Error::BadImage, {address, address});
}

}  // namespace

int main() {
    try {
        check_blocks();
        check_permissions();
        std::puts("Block IL transfer OK");
        return 0;
    } catch (const Failure& e) {
        std::fprintf(stderr, "Unexpected IL %u: %s\n", e.il_offset, e.reason);
        return 1;
    }
}
