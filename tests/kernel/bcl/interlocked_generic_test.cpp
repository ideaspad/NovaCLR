#include "bcl/net10/atomic_view.h"
#include "bcl/net10/managed_services.h"
#include "bcl/net10/read_view.h"
#include "bcl/net10/service_catalog.h"
#include "bcl/net10/type_queries.h"
#include "il/decode.h"
#include "il/verify.h"
#include "interp/slot_code.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "prepare/obligations.h"
#include "runtime/call_driver.h"
#include "types/layout_table.h"
#include "vm/atomic_access.h"
#include "vm/call_stack.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using Id = std::uint32_t;
using ir::Kind;
using ir::ManagedOp;
using ir::ManagedSite;
using ir::ValueType;

void check(bool ok, const char* detail) {
    if (!ok) {
        throw std::runtime_error(detail);
    }
}

std::vector<std::uint8_t> read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<std::uint8_t> data(std::istreambuf_iterator<char>{file}, {});
    check(!data.empty() && data.size() <= UINT32_MAX, "invalid fixture");
    return data;
}

Bytes view(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<Id>(data.size())};
}

template<class Action>
void rejects(Action action, const char* detail, Error expected = Error::Unsupported) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return;
        }
        throw std::runtime_error(std::string(detail) + " (wrong error code)");
    }
    throw std::runtime_error(std::string("expected failure did not occur: ") + detail);
}

bool sig_hex(Bytes bytes, std::string_view hex) {
    constexpr char digits[] = "0123456789abcdef";
    if (hex.size() % 2 || bytes.size != hex.size() / 2) return false;
    for (std::size_t i = 0; i < bytes.size; ++i) {
        if (digits[bytes.data[i] >> 4] != hex[2 * i] ||
            digits[bytes.data[i] & 15] != hex[2 * i + 1]) {
            return false;
        }
    }
    return true;
}

Id find_method(const metadata::CliImage& image, Id type_token, std::string_view name,
               std::string_view expected_sig) {
    const auto& tables = image.tables();
    const Id row = type_token & 0x00ffffffu;
    const Id begin = tables.column(type_token, 5);
    const Id end = row < tables.rows(2) ? tables.column(type_token + 1, 5) : tables.rows(6) + 1;
    Id found = 0;
    for (Id i = begin; i < end; ++i) {
        const auto m = image.method(0x06000000u | i);
        if (m.name != name || !sig_hex(m.signature, expected_sig)) continue;
        check(!found, "ambiguous method lookup");
        found = m.token;
    }
    check(found != 0, "missing method lookup");
    return found;
}

Id find_enum_with_backing(const types::BindingScope& scope, Id core, std::uint8_t element) {
    const auto& image = scope.image(core);
    const auto& tables = image.tables();
    const auto enum_def = scope.find_type(core, "System", "Enum");
    for (Id row = 1; row <= tables.rows(2); ++row) {
        const Id tok = 0x02000000u | row;
        const auto flags = tables.column(tok, 0);
        if (!(flags & 0x100u) || (flags & 0x18u) != 0u) continue;
        const auto coded = tables.column(tok, 3);
        if (!coded || (coded & 3u) >= 2u) continue;
        const Id tag = (coded & 3u) ? 0x01000000u : 0x02000000u;
        if (!(scope.type(core, tag | (coded >> 2)) == enum_def)) continue;
        const Id start = tables.column(tok, 4);
        const Id end = row == tables.rows(2) ? tables.rows(4) + 1u : tables.column(tok + 1u, 4);
        std::uint8_t backing = 0;
        bool valid = true;
        for (Id f = start; f < end; ++f) {
            const Id ftok = 0x04000000u | f;
            const auto fflags = tables.column(ftok, 0);
            if (fflags & 0x10u) continue;
            const auto sig = tables.blob(tables.column(ftok, 2));
            if (backing || (fflags & 0x750u) != 0x600u || sig.size != 2u || sig.data[0] != 6u) {
                valid = false;
                break;
            }
            backing = sig.data[1];
        }
        if (valid && backing == element) {
            return tok;
        }
    }
    return 0;
}

void verify_catalog(const types::BindingScope& scope, Id core) {
    const auto& image = scope.image(core);
    const auto interlocked = scope.find_type(core, "System.Threading", "Interlocked").token;
    const auto type_tok = scope.find_type(core, "System", "Type").token;

    check(static_cast<Id>(Service::TypeIsPrimitive) > static_cast<Id>(Service::BoxArrayElement),
          "Service::TypeIsPrimitive must be additive at end of enum");
    check(!supports_service(Service::TypeIsPrimitive), "TypeIsPrimitive must be projection-only");

    const Id ex_u8 = find_method(image, interlocked, "Exchange", "000205100505");
    const Id ex_u16 = find_method(image, interlocked, "Exchange", "000207100707");
    const Id cas_u8 = find_method(image, interlocked, "CompareExchange", "00030510050505");
    const Id cas_u16 = find_method(image, interlocked, "CompareExchange", "00030710070707");
    check(classify_service(scope, {core, ex_u8}) == Service::AtomicExchange, "Exchange(byte)");
    check(classify_service(scope, {core, ex_u16}) == Service::AtomicExchange, "Exchange(ushort)");
    check(classify_service(scope, {core, cas_u8}) == Service::AtomicCompareExchange, "CompareExchange(byte)");
    check(classify_service(scope, {core, cas_u16}) == Service::AtomicCompareExchange, "CompareExchange(ushort)");

    const Id is_prim = find_method(image, type_tok, "get_IsPrimitive", "200002");
    check(classify_service(scope, {core, is_prim}) == Service::Managed, "get_IsPrimitive stays managed");
    check(classify_service(scope, {core, is_prim}, {Service::TypeIsPrimitive}) == Service::TypeIsPrimitive,
          "get_IsPrimitive projection grant");
    check(classify_service(scope, {core, is_prim}, {Service::TypeIsValue}) == Service::Managed,
          "get_IsPrimitive must not match TypeIsValue grant");
}

void verify_vm_atomics_and_gc_barrier(types::InstantiationTable& table, types::LayoutTable& layouts) {
    vm::ManagedHeap heap(table, layouts);
    vm::CallStack stack{1, 16};
    vm::ManagedValues values(stack, heap.heap());
    stack.enter({0, 0x06000001, 8, 0}, nullptr, 0);
    values.push();

    // 1B, 2B, 4B, 8B vm::atomic_bits: masking, CAS hit/miss, adjacent-byte isolation, negative controls.
    const auto byte_arr = heap.allocate(table.szarray(table.primitive(0x05)), 16);
    const auto base = values.view(vm::ManagedAccess::elements(heap.heap(), byte_arr, 0, 16));
    for (Id i = 0; i < 16; ++i) {
        base.slice(i, 1).store_bits(0xaa);
    }

    // 1-byte at offset 1 (must not disturb offset 0 or 2).
    const auto b1 = base.slice(1, 1);
    b1.store_bits(0x11);
    values.set_address(0, b1);
    values.set_bits(1, 0x1234);  // upper bits masked to 0x34
    check(vm::atomic_bits(vm::AtomicOp::Exchange, values, 0, 3, 1), "1B Exchange");
    check(values.load_bits(3) == 0x11 && b1.load_bits() == 0x34, "1B Exchange value");
    values.set_bits(1, 0x56);
    values.set_bits(2, 0xff);  // miss
    check(!vm::atomic_bits(vm::AtomicOp::CompareExchange, values, 0, 3, 1), "1B CAS miss");
    check(values.load_bits(3) == 0x34 && b1.load_bits() == 0x34, "1B CAS miss unchanged");
    values.set_bits(2, 0xab34);  // masked to 0x34 -> hit
    check(vm::atomic_bits(vm::AtomicOp::CompareExchange, values, 0, 3, 1), "1B CAS hit");
    check(values.load_bits(3) == 0x34 && b1.load_bits() == 0x56, "1B CAS hit updated");
    check(base.slice(0, 1).load_bits() == 0xaa && base.slice(2, 1).load_bits() == 0xaa, "1B neighbor intact");
    rejects([&] { (void)vm::atomic_bits(vm::AtomicOp::ExchangeAdd, values, 0, 3, 1); }, "1B ExchangeAdd");

    // 2-byte at offset 2 (aligned; must not disturb offset 1 or 4).
    const auto b2 = base.slice(2, 2);
    b2.store_bits(0x1234);
    values.set_address(0, b2);
    values.set_bits(1, 0x99abcd);
    check(vm::atomic_bits(vm::AtomicOp::Exchange, values, 0, 3, 2), "2B Exchange");
    check(values.load_bits(3) == 0x1234 && b2.load_bits() == 0xabcd, "2B Exchange value");
    values.set_bits(1, 0x4321);
    values.set_bits(2, 0x0000);
    check(!vm::atomic_bits(vm::AtomicOp::CompareExchange, values, 0, 3, 2), "2B CAS miss");
    values.set_bits(2, 0x77abcd);
    check(vm::atomic_bits(vm::AtomicOp::CompareExchange, values, 0, 3, 2), "2B CAS hit");
    check(values.load_bits(3) == 0xabcd && b2.load_bits() == 0x4321, "2B CAS hit updated");
    check(base.slice(1, 1).load_bits() == 0x56 && base.slice(4, 1).load_bits() == 0xaa, "2B neighbor intact");
    rejects([&] { (void)vm::atomic_bits(vm::AtomicOp::ExchangeAdd, values, 0, 3, 2); }, "2B ExchangeAdd");

    // Misaligned 2B/4B/8B, read-only, invalid widths, and reference-overlap negative controls.
    values.set_address(0, base.slice(1, 2));
    rejects([&] { (void)vm::atomic_bits(vm::AtomicOp::Exchange, values, 0, 3, 2); }, "misaligned 2B");
    values.set_address(0, base.slice(2, 4));
    rejects([&] { (void)vm::atomic_bits(vm::AtomicOp::Exchange, values, 0, 3, 4); }, "misaligned 4B");
    values.set_address(0, base.slice(4, 8));
    rejects([&] { (void)vm::atomic_bits(vm::AtomicOp::Exchange, values, 0, 3, 8); }, "misaligned 8B");
    values.set_address(0, b1.read_only());
    rejects([&] { (void)vm::atomic_bits(vm::AtomicOp::Exchange, values, 0, 3, 1); }, "readonly 1B");
    values.set_address(0, b2.read_only());
    rejects([&] { (void)vm::atomic_bits(vm::AtomicOp::CompareExchange, values, 0, 3, 2); }, "readonly 2B");
    values.set_address(0, base.slice(0, 8));
    for (Id bad_w : {0u, 3u, 5u, 16u}) {
        rejects([&] { (void)vm::atomic_bits(vm::AtomicOp::Exchange, values, 0, 3, bad_w); }, "invalid width");
    }

    // Reference overlap rejection & GC write-barrier survival test under live collection.
    const auto obj_type = table.core_type("Object");
    const auto refs = heap.allocate(table.szarray(obj_type), 2);
    const auto slot0 = values.view(vm::ManagedAccess::elements(heap.heap(), refs, 0, 2)).slice(0, sizeof(std::uintptr_t));
    values.set_address(0, slot0);
    rejects([&] { (void)vm::atomic_bits(vm::AtomicOp::Exchange, values, 0, 3, 1); }, "ref overlap 1B");
    rejects([&] { (void)vm::atomic_bits(vm::AtomicOp::Exchange, values, 0, 3, 8); }, "ref overlap 8B");

    const auto a = heap.allocate(obj_type);
    const auto b = heap.allocate(obj_type);
    slot0.store_reference(a);
    values.set_reference(4, refs);      // keep refs container rooted
    values.set_reference(5, byte_arr);  // keep byte_arr alive for execute_service checks
    values.set_reference(1, b);
    check(vm::atomic_reference(vm::AtomicOp::Exchange, values, 0, 3), "Ref Exchange");
    check(values.reference(3) == a && slot0.load_reference() == b, "Ref Exchange swapped");
    // Drop stack ref to b; only heap slot0 holds b (kept alive solely via GC write barrier!).
    values.set_reference(1, {});
    {
        std::vector<gc::ObjectRef> root_vec = {values.reference(4), values.reference(5), values.reference(3)};
        heap.heap().collect(root_vec.data(), static_cast<Id>(root_vec.size()));
        check(heap.heap().alive(root_vec[0]) && heap.heap().alive(root_vec[2]), "root refs alive");
        check(heap.heap().alive(slot0.load_reference()) && slot0.load_reference() == b,
              "swapped-in object survived GC via write barrier");
    }
    // CAS miss then hit with GC verification.
    const auto c = heap.allocate(obj_type);
    values.set_reference(1, c);
    values.set_reference(2, a);  // mismatch (current is b)
    check(!vm::atomic_reference(vm::AtomicOp::CompareExchange, values, 0, 3), "Ref CAS miss");
    check(values.reference(3) == b && slot0.load_reference() == b, "Ref CAS miss preserved");
    values.set_reference(2, b);  // match
    check(vm::atomic_reference(vm::AtomicOp::CompareExchange, values, 0, 3), "Ref CAS hit");
    check(values.reference(3) == b && slot0.load_reference() == c, "Ref CAS hit swapped");
    values.set_reference(1, {});
    values.set_reference(2, {});
    values.set_reference(3, {});
    {
        std::vector<gc::ObjectRef> root_vec = {values.reference(4), values.reference(5)};
        heap.heap().collect(root_vec.data(), static_cast<Id>(root_vec.size()));
        check(heap.heap().alive(slot0.load_reference()) && slot0.load_reference() == c,
              "CAS-swapped object survived GC via write barrier");
        check(!heap.heap().alive(a) && !heap.heap().alive(b),
              "overwritten unrooted objects collected");
    }

    // execute_service positive & tamper controls for 1B/2B atomics + AtomicIntegerView.
    const auto& scope = table.scope();
    const auto core = scope.core_library().value();
    const auto& image = scope.image(core);
    const auto interlocked = scope.find_type(core, "System.Threading", "Interlocked").token;
    const Id ex_u8_tok = find_method(image, interlocked, "Exchange", "000205100505");
    const Id cas_u16_tok = find_method(image, interlocked, "CompareExchange", "00030710070707");
    const auto ex_u8_mid = table.entry({core, ex_u8_tok});
    const auto cas_u16_mid = table.entry({core, cas_u16_tok});

    const auto t_u8 = table.primitive(0x05);
    const auto t_u16 = table.primitive(0x07);
    const auto t_i32 = table.primitive(0x08);
    ManagedSite ex_u8_site{};
    ex_u8_site.op = ManagedOp::Call;
    ex_u8_site.count = 2;
    ex_u8_site.source = 0;
    ex_u8_site.destination = 3;
    ex_u8_site.result = {Kind::I32, t_u8};
    ex_u8_site.binding = {ex_u8_mid, {}, {Kind::I32, t_u8},
                          {{Kind::ByRef, t_u8}, {Kind::I32, t_u8}},
                          static_cast<Id>(Service::AtomicExchange)};
    values.set_address(0, b1);
    values.set_bits(1, 0x7a);
    bool wrote = false;
    execute_service(ex_u8_site, values, heap, layouts, &wrote, ex_u8_mid);
    check(wrote && values.load_bits(3) == 0x56 && b1.load_bits() == 0x7a, "execute_service 1B Exchange");

    // Tamper: mismatched result width (int result on byte byref) must reject.
    auto bad_width = ex_u8_site;
    bad_width.result = {Kind::I32, t_i32};
    rejects([&] { execute_service(bad_width, values, heap, layouts, &wrote, ex_u8_mid); },
            "mismatched result width", Error::InternalError);

    // Tamper (FINDING 4B): coherent 1B->4B forgery on Exchange(ref byte, byte) must reject!
    auto bad_coherent = ex_u8_site;
    bad_coherent.result = {Kind::I32, t_i32};
    bad_coherent.binding.value = {Kind::I32, t_i32};
    bad_coherent.binding.parameters[0] = {Kind::ByRef, t_i32};
    bad_coherent.binding.parameters[1] = {Kind::I32, t_i32};
    values.set_address(0, base.slice(0, 4));
    rejects([&] { execute_service(bad_coherent, values, heap, layouts, &wrote, ex_u8_mid); },
            "FINDING 4B coherent 1B->4B execute_service tamper", Error::InternalError);

    // Tamper: readonly_byref flag on AtomicExchange parameters[0] must reject.
    auto bad_ro = ex_u8_site;
    bad_ro.binding.parameters[0].readonly_byref = true;
    values.set_address(0, b1);
    rejects([&] { execute_service(bad_ro, values, heap, layouts, &wrote, ex_u8_mid); },
            "readonly_byref on AtomicExchange", Error::InternalError);

    // Tamper: AtomicExchangeAdd on byte must reject.
    auto bad_add = ex_u8_site;
    bad_add.binding.service = static_cast<Id>(Service::AtomicExchangeAdd);
    rejects([&] { execute_service(bad_add, values, heap, layouts, &wrote, ex_u8_mid); },
            "AtomicExchangeAdd on byte", Error::InternalError);

    ManagedSite cas_u16_site{};
    cas_u16_site.op = ManagedOp::Call;
    cas_u16_site.count = 3;
    cas_u16_site.source = 0;
    cas_u16_site.destination = 3;
    cas_u16_site.result = {Kind::I32, t_u16};
    cas_u16_site.binding = {cas_u16_mid, {}, {Kind::I32, t_u16},
                            {{Kind::ByRef, t_u16}, {Kind::I32, t_u16}, {Kind::I32, t_u16}},
                            static_cast<Id>(Service::AtomicCompareExchange)};
    values.set_address(0, b2);
    values.set_bits(1, 0xbeef);
    values.set_bits(2, 0x0001);  // miss
    wrote = true;
    execute_service(cas_u16_site, values, heap, layouts, &wrote, cas_u16_mid);
    check(!wrote && values.load_bits(3) == 0x4321 && b2.load_bits() == 0x4321, "execute_service 2B CAS miss");
    values.set_bits(2, 0x4321);  // hit
    execute_service(cas_u16_site, values, heap, layouts, &wrote, cas_u16_mid);
    check(wrote && values.load_bits(3) == 0x4321 && b2.load_bits() == 0xbeef, "execute_service 2B CAS hit");
}

void verify_is_primitive_folding(types::InstantiationTable& table, Id core,
                                 const std::vector<types::TypeId>& core_enums) {
    const auto& scope = table.scope();
    const auto& image = scope.image(core);
    const auto type_tok = scope.find_type(core, "System", "Type").token;
    const Id is_prim_tok = find_method(image, type_tok, "get_IsPrimitive", "200002");
    const auto is_prim_mid = table.entry({core, is_prim_tok});

    ir::ManagedBinding binding{};
    binding.symbol = is_prim_mid;
    binding.owner = {Kind::Ref, table.core_type("Type")};
    binding.value = {Kind::I32, table.primitive(0x02)};

    // All 14 CLR primitive types -> true (1).
    const std::uint8_t prims[] = {
        0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x18, 0x19
    };
    for (std::uint8_t e : prims) {
        const ir::Fact arg{ir::FactKind::Type, table.primitive(e)};
        check(fold_call(table, binding, &arg, 1) == ir::Fact{ir::FactKind::I32, 1u},
              "primitive must fold Type.IsPrimitive to 1");
    }

    // Non-primitives -> false (0).
    const types::TypeId non_prims[] = {
        table.primitive(0x0e),  // String
        table.primitive(0x1c),  // Object
        table.core_type("Decimal"),
        table.core_type("Index"),
        table.core_type("TimeSpan"),
        table.core_type("Guid"),
        table.core_type("Enum"),
        table.szarray(table.primitive(0x08)),
        table.szarray(table.primitive(0x0e)),
    };
    for (auto id : non_prims) {
        const ir::Fact arg{ir::FactKind::Type, id};
        check(fold_call(table, binding, &arg, 1) == ir::Fact{ir::FactKind::I32, 0u},
              "non-primitive must fold Type.IsPrimitive to 0");
    }
    for (auto eid : core_enums) {
        const ir::Fact arg{ir::FactKind::Type, eid};
        check(fold_call(table, binding, &arg, 1) == ir::Fact{ir::FactKind::I32, 0u},
              "enum must fold Type.IsPrimitive to 0");
    }
    // Void is not table-backed -> unknown ({}).
    const ir::Fact void_arg{ir::FactKind::Type, table.primitive(0x01)};
    check(fold_call(table, binding, &void_arg, 1) == ir::Fact{}, "Void must not fold");
}

void verify_generic_and_nongeneric_plans(const types::BindingScope& scope, Id core,
                                         const std::vector<Id>& enum_tokens) {
    const auto& image = scope.image(core);
    const auto interlocked_tok = scope.find_type(core, "System.Threading", "Interlocked").token;
    const Id ex_gen_tok = find_method(image, interlocked_tok, "Exchange", "1001021e00101e001e00");
    const Id cas_gen_tok = find_method(image, interlocked_tok, "CompareExchange", "1001031e00101e001e001e00");

    const auto check_plan = [&](types::InstantiationTable& table, types::MethodId mid, const char* label) {
        const auto plan = prepare::plan_managed(table, mid);
        check(!plan.methods.empty(), label);
        Id work = 1u << 24;
        prepare::validate_obligations(table, plan, work);
        bool saw_entry = false;
        for (const auto& m : plan.methods) {
            validate_atomic_views(table, m.id, m.checked, 8);
            const auto code = interp::encode(m.checked);
            check(!code.il_offsets.empty(), label);
            if (m.id == mid) {
                saw_entry = true;
                for (const auto& site : m.checked.sites) {
                    check(site.binding.service != static_cast<Id>(Service::ReadonlyBytes),
                          "Interlocked Unsafe.As must never be captured as Service::ReadonlyBytes");
                }
            }
        }
        check(saw_entry, label);
    };

    // 1. All 14 primitives + all core enum widths on generic Exchange<T> & CompareExchange<T>.
    {
        types::InstantiationTable table(scope);
        const auto owner = table.bind_type_in(table.module_type(core), interlocked_tok);
        std::vector<types::TypeId> valid_value_types;
        const std::uint8_t prims[] = {
            0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09,
            0x0a, 0x0b, 0x0c, 0x0d, 0x18, 0x19
        };
        for (std::uint8_t e : prims) {
            valid_value_types.push_back(table.primitive(e));
        }
        for (Id etok : enum_tokens) {
            valid_value_types.push_back(table.bind_type_in(table.module_type(core), etok));
        }

        for (auto tid : valid_value_types) {
            const auto ex = table.instantiate_method(owner, ex_gen_tok, {tid});
            const auto cas = table.instantiate_method(owner, cas_gen_tok, {tid});
            check_plan(table, ex, "generic Exchange<T> failed");
            check_plan(table, cas, "generic CompareExchange<T> failed");
        }

        // Reference types (<string>, <object>, <int[]>): when Exchange<T>/CompareExchange<T>
        // is entered standalone with an unknown ByRef arg, 0x06003dfb/0x06003dff retain the
        // cold null-byref throw path (0x060039e8); verify 0x06003e16/0x06003e21 themselves
        // never reject on AtomicReferenceView or TypeIsValue.
        const types::TypeId ref_types[] = {
            table.primitive(0x0e), table.primitive(0x1c), table.szarray(table.primitive(0x08))
        };
        for (auto rtid : ref_types) {
            for (Id gtok : {ex_gen_tok, cas_gen_tok}) {
                const auto mid = table.instantiate_method(owner, gtok, {rtid});
                try {
                    check_plan(table, mid, "generic ref Interlocked");
                } catch (const Failure& f) {
                    check(f.token != gtok, "generic ref Interlocked must not fail inside Exchange<T>/CompareExchange<T>");
                }
            }
        }

        // 2. All 16 non-generic primitive Exchange & CompareExchange managed wrappers
        //    (sbyte, short, uint, ulong, float, double, nint, nuint). The 8 leaf intrinsics
        //    (byte, ushort, int, long) are verified directly via catalog + execute_service +
        //    as callees of these wrappers and of generic Exchange<T>/CompareExchange<T>.
        const char* ng_ex_sigs[] = {
            "000204100404", "000206100606", "000209100909", "00020b100b0b",
            "00020c100c0c", "00020d100d0d", "000218101818", "000219101919"
        };
        for (const char* sig : ng_ex_sigs) {
            const Id tok = find_method(image, interlocked_tok, "Exchange", sig);
            check_plan(table, table.entry({core, tok}), "non-generic Exchange failed");
        }
        const char* ng_cas_sigs[] = {
            "00030410040404", "00030610060606", "00030910090909", "00030b100b0b0b",
            "00030c100c0c0c", "00030d100d0d0d", "00031810181818", "00031910191919"
        };
        for (const char* sig : ng_cas_sigs) {
            const Id tok = find_method(image, interlocked_tok, "CompareExchange", sig);
            check_plan(table, table.entry({core, tok}), "non-generic CompareExchange failed");
        }

        // 3. Invalid 4B/8B/16B non-primitive, non-enum structs must NOT match AtomicIntegerView
        //    and must prune all 4 width arms (routing cleanly to throw NotSupportedException).
        for (const char* sname : {"Index", "TimeSpan", "Decimal"}) {
            const auto st = table.core_type(sname);
            const auto ex = table.instantiate_method(owner, ex_gen_tok, {st});
            bool hit_throw_path = false;
            try {
                (void)prepare::plan_managed(table, ex);
            } catch (const Failure& f) {
                // Must NOT fail inside Interlocked::Exchange<T> on Unsafe.As/AtomicIntegerView!
                check(f.token != ex_gen_tok, "invalid struct failed inside width arms instead of throw path");
                hit_throw_path = true;
            }
            check(hit_throw_path, "invalid struct must not plan as valid atomic");
        }
    }

    // 4. Direct atomic_integer_view unit & Wasm32 pointer_bytes=4 & non-Interlocked isolation checks.
    {
        types::InstantiationTable table(scope);
        const auto owner = table.bind_type_in(table.module_type(core), interlocked_tok);
        const auto unsafe_tok = scope.find_type(core, "System.Runtime.CompilerServices", "Unsafe").token;
        const auto unsafe_owner = table.bind_type_in(table.module_type(core), unsafe_tok);
        const Id as_tok = find_method(image, unsafe_tok, "As", "100201101e01101e00");
        const auto ex_nint_mid = table.entry({core, find_method(image, interlocked_tok, "Exchange", "000218101818")});
        const auto obj_ctor = table.entry({core, find_method(image, scope.find_type(core, "System", "Object").token,
                                                             ".ctor", "200001")});

        const auto make_as = [&](types::TypeId from, types::TypeId to) {
            const auto sym = table.instantiate_method(unsafe_owner, as_tok, {from, to});
            ir::ManagedBinding b{};
            b.symbol = sym;
            b.parameters = {{Kind::ByRef, from}};
            b.value = {Kind::ByRef, to};
            return b;
        };

        const auto t_bool = table.primitive(0x02);
        const auto t_u8 = table.primitive(0x05);
        const auto t_i32 = table.primitive(0x08);
        const auto t_i64 = table.primitive(0x0a);
        const auto t_nint = table.primitive(0x18);
        const auto t_nuint = table.primitive(0x19);
        const auto t_index = table.core_type("Index");
        const auto t_timespan = table.core_type("TimeSpan");

        // Wasm32 pointer_bytes=4 vs Win-x64 pointer_bytes=8 soundness.
        check(atomic_integer_view(table, ex_nint_mid, make_as(t_nint, t_i64), 8), "x64 nint->long valid");
        check(!atomic_integer_view(table, ex_nint_mid, make_as(t_nint, t_i64), 4), "wasm32 nint->long rejected");
        check(!atomic_integer_view(table, ex_nint_mid, make_as(t_nuint, t_i64), 4), "wasm32 nuint->long rejected");
        check(atomic_integer_view(table, ex_nint_mid, make_as(t_nint, t_i32), 4), "wasm32 nint->int valid");
        check(!atomic_integer_view(table, ex_nint_mid, make_as(t_nint, t_i32), 8), "x64 nint->int rejected");

        // Non-primitive non-enum structs rejected even from Interlocked caller.
        check(!atomic_integer_view(table, ex_nint_mid, make_as(t_index, t_i32), 8), "Index->int rejected");
        check(!atomic_integer_view(table, ex_nint_mid, make_as(t_timespan, t_i64), 8), "TimeSpan->long rejected");

        // Non-Interlocked CoreLib caller must NEVER match atomic_integer_view (preserves ReadonlyBytes!).
        check(!atomic_integer_view(table, 0, make_as(t_bool, t_u8), 8), "caller=0 rejected");
        check(!atomic_integer_view(table, obj_ctor, make_as(t_bool, t_u8), 8), "non-Interlocked bool->byte rejected");
        check(!atomic_integer_view(table, obj_ctor, make_as(t_i32, t_i32), 8), "non-Interlocked int->int rejected");

        // Tamper checks on validate_atomic_views: Wasm32 pointer_bytes=4, readonly_byref, forged BitCast.
        auto nint_plan = prepare::plan_managed(table, ex_nint_mid);
        for (auto& m : nint_plan.methods) {
            if (m.id != ex_nint_mid) continue;
            validate_atomic_views(table, m.id, m.checked, 8);
            rejects([&] { validate_atomic_views(table, m.id, m.checked, 4); }, "wasm32 nint view");
            for (auto& site : m.checked.sites) {
                if (site.binding.service != static_cast<Id>(Service::AtomicIntegerView)) continue;
                const auto saved = site;
                site.binding.parameters[0].readonly_byref = true;
                rejects([&] { validate_atomic_views(table, m.id, m.checked, 8); }, "readonly atomic view");
                site = saved;
            }
        }

        // Tamper BitCast inside generic Exchange<bool>.
        const auto ex_bool = table.instantiate_method(owner, ex_gen_tok, {t_bool});
        auto bool_plan = prepare::plan_managed(table, ex_bool);
        bool tampered_bitcast = false;
        for (auto& m : bool_plan.methods) {
            if (m.id != ex_bool) continue;
            validate_atomic_views(table, m.id, m.checked, 8);
            for (auto& site : m.checked.sites) {
                if (site.op == ManagedOp::Call && !site.binding.service && site.count == 1 &&
                    site.binding.parameters.size() == 1 && site.binding.parameters[0].type == t_bool) {
                    const auto saved_sym = site.binding.symbol;
                    site.binding.symbol = ex_nint_mid;
                    rejects([&] { validate_atomic_views(table, m.id, m.checked, 8); }, "tampered BitCast");
                    site.binding.symbol = saved_sym;
                    tampered_bitcast = true;
                }
            }
        }
        check(tampered_bitcast, "expected BitCast site inside Exchange<bool>");

        // 5. FINDING 4B CallProgram::compile anti-tamper regression:
        //    Merge untampered Exchange<bool> into a static i32(i32) CallPlan, verify
        //    compile_calls accepts it, then forge Exchange(ref byte, byte) to int32 and
        //    assert compile_calls rejects it with Error::Unsupported.
        const auto math_tok = scope.find_type(core, "System", "Math").token;
        const auto sign_mid = table.entry({core, find_method(image, math_tok, "Sign", "00010808")});
        auto host_plan = prepare::plan_managed(table, sign_mid);
        bool saw_atomic_u8 = false;
        for (const auto& t : bool_plan.types) {
            bool dup = false;
            for (const auto& e : host_plan.types) {
                if (e.id == t.id) { dup = true; break; }
            }
            if (!dup) host_plan.types.push_back(t);
        }
        for (const auto& f : bool_plan.fields) {
            bool dup = false;
            for (const auto& e : host_plan.fields) {
                if (e.id == f.id) { dup = true; break; }
            }
            if (!dup) host_plan.fields.push_back(f);
        }
        for (const auto& m : bool_plan.methods) {
            bool duplicate = false;
            for (const auto& existing : host_plan.methods) {
                if (existing.id == m.id) {
                    duplicate = true;
                    break;
                }
            }
            if (!duplicate) {
                host_plan.methods.push_back(m);
            }
        }
        {
            vm::StaticState state;
            const auto ok_prog = runtime::compile_calls(host_plan, state);
            check(ok_prog.entry().id == sign_mid, "untampered Exchange<bool> plan must compile");
        }
        for (auto& m : host_plan.methods) {
            if (m.id != ex_bool) continue;
            for (auto& site : m.checked.sites) {
                if (site.binding.service != static_cast<Id>(Service::AtomicExchange)) continue;
                saw_atomic_u8 = true;
                const auto saved = site;

                // Coherent 1B->4B forgery (FINDING 4B).
                site.result = {Kind::I32, t_i32};
                site.binding.value = {Kind::I32, t_i32};
                site.binding.parameters[0] = {Kind::ByRef, t_i32};
                site.binding.parameters[1] = {Kind::I32, t_i32};
                {
                    vm::StaticState state;
                    rejects([&] { (void)runtime::compile_calls(host_plan, state); },
                            "FINDING 4B coherent 1B->4B CallProgram::compile tamper");
                }
                site = saved;

                // readonly_byref flag on AtomicExchange target parameter.
                site.binding.parameters[0].readonly_byref = true;
                {
                    vm::StaticState state;
                    rejects([&] { (void)runtime::compile_calls(host_plan, state); },
                            "readonly_byref CallProgram::compile tamper");
                }
                site = saved;

                // Divergent site.result vs site.binding.value.
                site.result.type = t_i32;
                {
                    vm::StaticState state;
                    rejects([&] { (void)runtime::compile_calls(host_plan, state); },
                            "divergent result vs binding.value CallProgram::compile tamper");
                }
                site = saved;
            }
        }
        check(saw_atomic_u8, "expected AtomicExchange(byte) site inside Exchange<bool>");
    }
}

void verify_self_recursive_intrinsic_refusals(const types::BindingScope& scope, Id core) {
    const auto& image = scope.image(core);
    const auto dbl_tok = scope.find_type(core, "System", "Double").token;
    const auto flt_tok = scope.find_type(core, "System", "Single").token;
    const auto vol_tok = scope.find_type(core, "System.Threading", "Volatile").token;

    // W14-1 (Tier-A1): Double/Single::ConvertToIntegerNative<T> for closed primitive integer T
    // binds the IL_0012 self-call branch to deterministic Service::FloatToIntegerNative cleanly.
    const Id dbl_conv_tok = find_method(image, dbl_tok, "ConvertToIntegerNative", "1001011e000d");
    const Id flt_conv_tok = find_method(image, flt_tok, "ConvertToIntegerNative", "1001011e000c");
    {
        types::InstantiationTable table(scope);
        const auto dbl_owner = table.bind_type_in(table.module_type(core), dbl_tok);
        const auto flt_owner = table.bind_type_in(table.module_type(core), flt_tok);
        const std::uint8_t prim_targets[] = {0x05, 0x08, 0x09, 0x0a};
        for (std::uint8_t e : prim_targets) {
            const auto tid = table.primitive(e);
            const auto d_mid = table.instantiate_method(dbl_owner, dbl_conv_tok, {tid});
            const auto f_mid = table.instantiate_method(flt_owner, flt_conv_tok, {tid});
            const auto d_plan = prepare::plan_managed(table, d_mid);
            const auto f_plan = prepare::plan_managed(table, f_mid);
            check(!d_plan.methods.empty() && !f_plan.methods.empty(),
                  "Double/Single::ConvertToIntegerNative<primitive_int> must plan cleanly");
        }
    }

    // ADR-0033 binds Double/Single::MultiplyAddEstimate as deterministic Service::MathIntrinsic.
    const Id dbl_mae = find_method(image, dbl_tok, "MultiplyAddEstimate", "00030d0d0d0d");
    const Id flt_mae = find_method(image, flt_tok, "MultiplyAddEstimate", "00030c0c0c0c");
    check(classify_service(scope, {core, dbl_mae}) == Service::MathIntrinsic,
          "Double::MultiplyAddEstimate must classify as Service::MathIntrinsic");
    check(classify_service(scope, {core, flt_mae}) == Service::MathIntrinsic,
          "Single::MultiplyAddEstimate must classify as Service::MathIntrinsic");

    // Wave 14 A2 binds Volatile::ReadBarrier / WriteBarrier to Service::AtomicBarrier.
    const Id vol_rb = find_method(image, vol_tok, "ReadBarrier", "000001");
    const Id vol_wb = find_method(image, vol_tok, "WriteBarrier", "000001");
    check(classify_service(scope, {core, vol_rb}) == Service::AtomicBarrier,
          "Volatile::ReadBarrier must classify as Service::AtomicBarrier");
    check(classify_service(scope, {core, vol_wb}) == Service::AtomicBarrier,
          "Volatile::WriteBarrier must classify as Service::AtomicBarrier");

    // Whole-body unbound CoreLib self-forwarding stubs must still refuse at Stage 8.
    const Id sh_tok = scope.find_type(core, "System.Runtime.CompilerServices", "StaticsHelpers").token;
    const Id sh_vread = find_method(image, sh_tok, "VolatileReadAsByref", "000110051018");
    rejects([&] { (void)classify_service(scope, {core, sh_vread}); },
            "unbound self-forwarding CoreLib intrinsic must refuse at Stage 8");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "usage: kernel_interlocked_generic <System.Private.CoreLib.dll>");
        const auto core_bytes = read_file(argv[1]);
        loader::FrameworkInput core_fw(view(core_bytes), "win-x64", loader::FrameworkRole::CoreLib);
        types::BindingScope scope({&core_fw.image()}, {&core_fw});
        const auto core = scope.core_library().value();

        verify_catalog(scope, core);

        std::vector<Id> enum_tokens;
        bool has_1b = false, has_2b = false, has_4b = false, has_8b = false;
        const std::uint8_t enum_elems[] = {0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b};
        for (std::uint8_t e : enum_elems) {
            const Id tok = find_enum_with_backing(scope, core, e);
            if (!tok) continue;
            enum_tokens.push_back(tok);
            if (e == 0x04u || e == 0x05u) has_1b = true;
            if (e == 0x06u || e == 0x07u) has_2b = true;
            if (e == 0x08u || e == 0x09u) has_4b = true;
            if (e == 0x0au || e == 0x0bu) has_8b = true;
        }
        check(has_1b && has_2b && has_4b && has_8b, "expected CoreLib enums for all 1B/2B/4B/8B widths");

        {
            types::InstantiationTable table(scope);
            types::LayoutTable layouts(table);
            verify_vm_atomics_and_gc_barrier(table, layouts);
            std::vector<types::TypeId> enum_ids;
            for (Id tok : enum_tokens) {
                enum_ids.push_back(table.bind_type_in(table.module_type(core), tok));
            }
            verify_is_primitive_folding(table, core, enum_ids);
        }

        verify_generic_and_nongeneric_plans(scope, core, enum_tokens);
        verify_self_recursive_intrinsic_refusals(scope, core);
        std::printf("Generic Interlocked + 1B/2B atomics + Type.IsPrimitive verified (%zu CoreLib enums)\n",
                    enum_tokens.size());
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Failure err=%d tok=0x%08x il=%u: %s\n",
                     static_cast<int>(failure.code), failure.token, failure.il_offset, failure.reason);
        return 1;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Error: %s\n", error.what());
        return 1;
    }
}
