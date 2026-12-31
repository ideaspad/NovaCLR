#include "il/verify.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using namespace novaclr;
using ir::Kind;
using ir::ManagedOp;
using ir::Numeric;
using ir::Op;
using V = ir::ValueType;
using Body = std::vector<std::uint8_t>;

constexpr V i32{Kind::I32, 8};
constexpr V i64{Kind::I64, 10};
constexpr V native{Kind::NativeInt, 24};
constexpr V f32{Kind::F32, 12};
constexpr V f64{Kind::F64, 13};
constexpr V ref{Kind::Ref, 20};

void check(bool pass, const char* message) {
    if (!pass) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

// Synthetic identities mirror primitive element codes. Type 40 is an enum
// backed by a signed byte. Vectors are numbered 100 + element identity.
std::uint8_t underlying(void*, std::uint32_t type) {
    return type == 40 ? 4 : static_cast<std::uint8_t>(type);
}

V describe(void*, std::uint32_t id) {
    if (id == 10 || id == 11) return {Kind::I64, id};
    if (id == 24 || id == 25) return {Kind::NativeInt, id};
    if (id == 12) return f32;
    if (id == 13) return f64;
    if (id == 20) return ref;
    return {Kind::I32, id};
}

ir::CheckedMethod verify(const Body& il, std::vector<V> arguments, std::vector<V> locals = {},
                          V result = i32) {
    il::ManagedInput input;
    input.arguments = arguments;
    input.locals = locals;
    input.result = result;
    input.describe = describe;
    input.integer_element = underlying;
    input.primitive = [](void*, std::uint8_t e) { return static_cast<std::uint32_t>(e); };
    input.element = [](void*, std::uint32_t id) { return id < 100 ? V{} : describe(nullptr, id - 100); };
    return il::verify({{il.data(), static_cast<std::uint32_t>(il.size())},
                       static_cast<std::uint32_t>(arguments.size()), static_cast<std::uint32_t>(locals.size()),
                       4, false, true, nullptr, nullptr, &input});
}

void rejects(const Body& il, std::vector<V> args, std::uint32_t offset,
             Error code = Error::BadImage, std::vector<V> locals = {}) {
    try {
        verify(il, args, locals);
    } catch (const Failure& error) {
        check(error.code == code && error.il_offset == offset, error.reason);
        return;
    }
    check(false, "invalid numeric IL passed");
}

void check_site(const ir::CheckedMethod& method, Numeric op, Kind from, Kind to, unsigned count) {
    const auto code = interp::encode(method);
    for (const auto& site : code.sites) {
        if (site.op == ManagedOp::Numeric) {
            check(site.binding.numeric == op && site.binding.value.kind == from &&
                  site.result.kind == to && site.count == count && site.destination == site.source,
                  "wrong checked numeric descriptor");
            return;
        }
    }
    check(false, "missing checked numeric site");
}

void check_numeric() {
    const struct { std::uint8_t byte; Numeric op; Kind result; } conversions[] = {
        {0x82, Numeric::ConvOvfI1Un, Kind::I32},
        {0x83, Numeric::ConvOvfI2Un, Kind::I32},
        {0x84, Numeric::ConvOvfI4Un, Kind::I32},
        {0x85, Numeric::ConvOvfI8Un, Kind::I64},
        {0x86, Numeric::ConvOvfU1Un, Kind::I32},
        {0x87, Numeric::ConvOvfU2Un, Kind::I32},
        {0x88, Numeric::ConvOvfU4Un, Kind::I32},
        {0x89, Numeric::ConvOvfU8Un, Kind::I64},
        {0x8a, Numeric::ConvOvfIUn, Kind::NativeInt},
        {0x8b, Numeric::ConvOvfUUn, Kind::NativeInt},
        {0xb3, Numeric::ConvOvfI1, Kind::I32},
        {0xb4, Numeric::ConvOvfU1, Kind::I32},
        {0xb5, Numeric::ConvOvfI2, Kind::I32},
        {0xb6, Numeric::ConvOvfU2, Kind::I32},
        {0xb7, Numeric::ConvOvfI4, Kind::I32},
        {0xb8, Numeric::ConvOvfU4, Kind::I32},
        {0xb9, Numeric::ConvOvfI8, Kind::I64},
        {0xba, Numeric::ConvOvfU8, Kind::I64},
        {0xd4, Numeric::ConvOvfI, Kind::NativeInt},
        {0xd5, Numeric::ConvOvfU, Kind::NativeInt},
    };
    for (auto item : conversions) {
        const Body body{2, item.byte, 0x26, 0x16, 0x2a};
        for (auto source : {i32, i64, native, f32, f64}) {
            check_site(verify(body, {source}), item.op, source.kind, item.result, 1);
        }
        rejects(body, {ref}, 1);
        rejects(body, {{Kind::ByRef, i32.type}}, 1, Error::Unsupported);
        rejects({item.byte, 0x2a}, {}, 0);
    }
    const struct { std::uint8_t byte; Numeric op; } arithmetic[] = {
        {0x5b, Numeric::Div}, {0x5c, Numeric::DivUn}, {0x5d, Numeric::Rem}, {0x5e, Numeric::RemUn},
        {0xd7, Numeric::AddOvfUn}, {0xd9, Numeric::MulOvfUn}, {0xdb, Numeric::SubOvfUn},
    };
    for (auto item : arithmetic) {
        const Body body{2, 3, item.byte, 0x26, 0x16, 0x2a};
        for (auto source : {i32, i64, native}) {
            check_site(verify(body, {source, source}), item.op, source.kind, source.kind, 2);
        }
        rejects(body, {i64, i32}, 2, Error::Unsupported);
        rejects(body, {ref, i32}, 2);
        rejects({2, item.byte, 0x2a}, {i32}, 1);
    }
    check_site(verify({2, 3, 0xd9, 0x26, 0x16, 0x2a}, {native, i32}),
               Numeric::MulOvfUnNativeI32, Kind::NativeInt, Kind::NativeInt, 2);
    rejects({2, 3, 0xd9, 0x26, 0x16, 0x2a}, {i32, native}, 2, Error::Unsupported);
    for (auto source : {f32, f64}) {
        check_site(verify({2, 0xc3, 0x69, 0x2a}, {source}), Numeric::Ckfinite, source.kind, source.kind, 1);
    }
    rejects({2, 0xc3, 0x2a}, {i32}, 1);
    // Even a proven cold predecessor returning a checked i8 cannot meet i4.
    rejects({0x17, 0x2d, 4, 2, 0xb9, 0x2b, 1, 2, 0x26, 0x16, 0x2a}, {i32}, 8);
}

void check_storage() {
    const struct { unsigned storage, result; std::uint8_t load, store, array_load, array_store; } cases[] = {
        {4, 4, 0x46, 0x52, 0x90, 0x9c}, {5, 5, 0x47, 0x52, 0x91, 0x9c},
        {6, 6, 0x48, 0x53, 0x92, 0x9d}, {7, 7, 0x49, 0x53, 0x93, 0x9d},
        {8, 8, 0x4a, 0x54, 0x94, 0x9e}, {9, 9, 0x4b, 0x54, 0x95, 0x9e},
        {10, 10, 0x4c, 0x55, 0x96, 0x9f}, {24, 24, 0x4d, 0xdf, 0x97, 0x9b},
        {5, 4, 0x46, 0x52, 0x90, 0x9c}, {40, 5, 0x47, 0x52, 0x91, 0x9c},
        {3, 6, 0x48, 0x53, 0x92, 0x9d}, {6, 7, 0x49, 0x53, 0x93, 0x9d},
    };
    for (auto item : cases) {
        const auto type = describe(nullptr, item.storage);
        const auto read = describe(nullptr, item.result);
        const V address{Kind::ByRef, item.storage};
        const V array{Kind::Ref, 100 + item.storage};
        for (bool indexed : {false, true}) {
            const auto method = indexed
                ? verify({2, 0x16, 3, item.array_store, 2, 0x16, item.array_load, 0x26, 0x16, 0x2a},
                         {array, type})
                : verify({2, 3, item.store, 2, item.load, 0x26, 0x16, 0x2a}, {address, type});
            const auto code = interp::encode(method);
            unsigned visits = 0;
            for (const auto& site : code.sites) {
                if (site.op == (indexed ? ManagedOp::StoreElement : ManagedOp::StoreIndirect)) {
                    check(site.binding.value == type && !visits, "storage identity lost on store");
                    ++visits;
                } else if (site.op == (indexed ? ManagedOp::LoadElement : ManagedOp::LoadIndirect)) {
                    check(site.binding.value == type && site.result == read && visits == 1,
                          "storage identity or extension lost on load");
                    ++visits;
                }
            }
            check(visits == 2, "missing memory access");
        }
    }
    rejects({2, 0x46, 0x2a}, {{Kind::ByRef, 6}}, 1, Error::Unsupported);
    rejects({2, 0x4c, 0x2a}, {{Kind::ByRef, 24}}, 1, Error::Unsupported);
    rejects({2, 0x16, 0x94, 0x2a}, {{Kind::Ref, 112}}, 2, Error::Unsupported);
    rejects({2, 0x16, 0x16, 0x9c, 0x16, 0x2a}, {{Kind::Ref, 120}}, 3, Error::Unsupported);
    rejects({2, 0x14, 0x90, 0x2a}, {{Kind::Ref, 104}}, 2);
    rejects({0x12, 0, 0x46, 0x2a}, {}, 2, Error::Unsupported, {{Kind::I32, 4}});
    verify({0x12, 0, 0x16, 0x52, 6, 0x2a}, {}, {{Kind::I32, 4}});
}

void check_narrow_values() {
    for (const auto id : {2u, 3u, 4u, 5u, 6u, 7u, 40u}) {
        const V narrow{Kind::I32, id};
        const auto code = interp::encode(verify({2, 0x0a, 6, 0x2a}, {i32}, {narrow}));
        std::vector<std::uint64_t> slots(code.slot_count);
        slots[0] = 0x1234abcd;
        std::uint32_t pc = 0;
        interp::Execution execution{8};
        const auto ret = interp::resume(code, slots.data(), pc, execution);
        const unsigned expected = id == 4 || id == 40 ? 0xffffffcd : id == 6 ? 0xffffabcd :
                                  id == 3 || id == 7 ? 0xabcd : 0xcd;
        check(ret.op == Op::Ret && slots.at(ret.x) == expected, "wrong local extension");
        const auto signature = verify({2, 0x2a}, {narrow}, {}, narrow);
        check(signature.sites.at(0).op == ManagedOp::Return &&
              signature.sites.at(0).binding.value == narrow, "lost narrow return type");
    }
    // A byte local truncates 256 to zero. Folding the untruncated constant
    // would select the opposite arm even though both arms type-check.
    const auto folded = verify({0x20, 0, 1, 0, 0, 0x0a, 6, 0x2d, 2, 0x16, 0x2a, 0x17, 0x2a},
                               {}, {{Kind::I32, 5}});
    check(folded.proofs.size() == 1 && !folded.proofs[0].taken, "unsafe narrow branch proof");
}

}  // namespace

int main() {
    try {
        check_numeric();
        check_storage();
        check_narrow_values();
        std::puts("Checked numeric and storage IL OK");
        return 0;
    } catch (const Failure& e) {
        std::fprintf(stderr, "Unexpected IL %u: %s\n", e.il_offset, e.reason);
        return 1;
    }
}
