#include "bcl/net10/service_catalog.h"
#include "bcl/net10/windows_locale_service.h"
#include "bcl/net10/windows_locale_site.h"
#include "il/verify.h"
#include "loader/framework_input.h"
#include "pal/windows_locale.h"
#include "prepare/managed_plan.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::bcl::net10;
using Index = std::uint32_t;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "Locale wrapper assertion at %d\n", line);
        std::exit(1);
    }
}

#define CHECK(condition) check((condition), __LINE__)

template<class F>
void rejects(F action, Error code = Error::Unsupported) {
    try {
        action();
    } catch (const Failure& f) {
        CHECK(f.code == code);
        return;
    }
    CHECK(false);
}

void projection(types::InstantiationTable& table) {
    const auto start = table.entry({0, 0x060034b4});
    CHECK(windows_locale_allocation(table, start, 6));
    CHECK(!windows_locale_allocation(table, start, 7));
    auto current = start;
    unsigned sites = 0;
    for (auto token : {0x060034b4u, 0x060034b6u, 0x06000052u}) {
        CHECK(table.method(current).definition.token == token);
        types::MethodId next = 0;
        const auto method = verify_windows_locale_wrapper(table, current, next);
        CHECK(method.instructions.size() == (current == start ? 16u : next ? 6u : 15u));
        for (auto site : method.sites) {
            if (!site.binding.service) {
                continue;
            }
            ++sites;
            CHECK(windows_locale_site(table, current, site));
            CHECK(!windows_locale_site(table, table.entry({0, 0x060034b6}), site));
            auto changed = site;
            ++changed.il_offset;
            CHECK(!windows_locale_site(table, current, changed));
            changed = site;
            changed.binding.parameters[0].kind = ir::Kind::NativeInt;
            CHECK(!windows_locale_site(table, current, changed));
            changed = site;
            changed.binding.symbol = start;
            CHECK(!windows_locale_site(table, current, changed));
        }
        current = next;
    }
    CHECK(!current && sites == 2);

    const auto integer = table.entry({0, 0x060034b5});
    CHECK(windows_locale_wrapper(table, integer));
    CHECK(!windows_locale_allocation(table, integer, 6));
    CHECK(!windows_locale_allocation(table, integer, 0x11));
    CHECK(!prove_windows_languages(table, integer));
    CHECK(classify_service(table.scope(), {0, 0x060034b5}) == Service::Managed);
    types::MethodId int_next = 1;
    const auto int_method = verify_windows_locale_wrapper(table, integer, int_next);
    CHECK(!int_next && int_method.instructions.size() == 15u && int_method.blocks.size() == 1u);
    unsigned int_sites = 0;
    for (const auto& site : int_method.sites) {
        if (!site.binding.service) {
            continue;
        }
        ++int_sites;
        CHECK(site.binding.service == static_cast<Index>(Service::WindowsLocaleInt));
        CHECK(site.il_offset == 0x11u && site.count == 4u && site.source == site.destination);
        CHECK(table.method(site.binding.symbol).definition.token == 0x060034b6u);
        CHECK(windows_locale_site(table, integer, site));
        CHECK(!windows_locale_site(table, start, site));
        CHECK(!windows_locale_site(table, table.entry({0, 0x060034b6}), site));
        CHECK(!windows_locale_site(table, table.entry({0, 0x06000052}), site));
        auto changed = site;
        ++changed.il_offset;
        CHECK(!windows_locale_site(table, integer, changed));
        changed = site;
        ++changed.destination;
        CHECK(!windows_locale_site(table, integer, changed));
        changed = site;
        changed.binding.parameters[0].kind = ir::Kind::NativeInt;
        CHECK(!windows_locale_site(table, integer, changed));
        changed = site;
        changed.binding.parameters[2].type = table.primitive(3);
        CHECK(!windows_locale_site(table, integer, changed));
        changed = site;
        changed.binding.parameters[2].readonly_byref = true;
        CHECK(!windows_locale_site(table, integer, changed));
        changed = site;
        changed.binding.symbol = start;
        CHECK(!windows_locale_site(table, integer, changed));
        changed = site;
        changed.binding.service = static_cast<Index>(Service::WindowsLocaleName);
        CHECK(!windows_locale_site(table, integer, changed));
        changed = site;
        changed.binding.transfer = ir::CallTransfer::Tail;
        CHECK(!windows_locale_site(table, integer, changed));
        changed = site;
        changed.binding.writes_last_argument = true;
        CHECK(!windows_locale_site(table, integer, changed));
        changed = site;
        changed.binding.host_callback = true;
        CHECK(!windows_locale_site(table, integer, changed));
        changed = site;
        changed.binding.unaligned = 1;
        CHECK(!windows_locale_site(table, integer, changed));
        changed = site;
        changed.binding.readonly_receiver = true;
        CHECK(!windows_locale_site(table, integer, changed));
    }
    CHECK(int_sites == 1u);

    const auto other = table.entry({0, 0x060034b7});
    CHECK(!windows_locale_wrapper(table, other));
    rejects([&] { verify_windows_locale_wrapper(table, other, current); });
    rejects([&] { classify_service(table.scope(), {0, 0x060000f7}); });
    rejects([&] { classify_service(table.scope(), {0, 0x060009a1}); });

    const auto ui = table.entry({0, 0x06003525});
    CHECK(!prove_windows_languages(table, start));
    const auto proof = prove_windows_languages(table, ui);
    CHECK(proof && proof->locals.size() == 7 && proof->code.size() == 134);
    CHECK(windows_locale_allocation(table, ui, 0x31) && !windows_locale_allocation(table, ui, 6));
    for (bool sizing : {true, false}) {
        ir::ManagedSite language{};
        language.op = ir::ManagedOp::Call;
        language.count = 4;
        language.il_offset = sizing ? 0x1a : 0x62;
        language.binding = sizing ? proof->size : proof->data;
        language.result = language.binding.value;
        CHECK(windows_locale_site(table, ui, language));
        language.il_offset = sizing ? 0x62 : 0x1a;
        CHECK(!windows_locale_site(table, ui, language));
    }
    rejects([&] { classify_service(table.scope(), {0, 0x06000051}); });
}

void execute_leaf(types::InstantiationTable& table) {
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::CallStack stack(2, 12);
    stack.enter({1, 1, 6, 0}, nullptr, 0);
    vm::ManagedValues values(stack, heap.heap());
    values.push();
    rejects([&] { values.allocate_local(1060, 1059); }, Error::LimitExceeded);
    const auto local = values.allocate_local(1060, 1060);
    values.set_reference(0, {});
    values.set_bits(1, 0x5c);
    values.set_address(2, local);
    values.set_bits(3, 530);
    const auto query = [&] { return windows_locale_name(values, heap, 0); };
    for (auto source : {pal::WindowsLocale::User, pal::WindowsLocale::System}) {
        if (source == pal::WindowsLocale::System) {
            // The exact system-default name literal in the original CoreLib.
            values.set_reference(0, heap.literal(0, 0x7001693e));
        }
        const auto expected = pal::windows_default_locale(source);
        CHECK(!expected.empty() && query() == expected.size());
        CHECK(windows_locale_string(values, 2) == expected.substr(0, expected.size() - 1));
    }
    values.set_bits(1, 0x6d);
    rejects(query);
    values.set_bits(1, 0x5c);
    values.set_bits(3, 531);
    rejects(query);
    values.set_bits(3, 530);
    values.set_reference(0, heap.empty_string());
    rejects(query);
    values.set_reference(0, {});
    values.set_address(2, local.slice(0, 1058));
    rejects(query);
    values.set_address(2, local.read_only());
    rejects(query);
    values.set_address(2, local);
    for (Index i = 0; i < 530; ++i) {
        local.slice(i * 2, 2).store_bits(1);
    }
    rejects([&] { windows_locale_string(values, 2); });
    const auto array = heap.allocate(table.szarray(table.primitive(3)), 530);
    values.set_address(2, vm::ManagedAccess::elements(heap.heap(), array, 0, 530));
    rejects(query);
    rejects([&] { windows_locale_string(values, 2); });

    const auto count = values.allocate_local(4, 2048);
    const auto size = values.allocate_local(4, 2048);
    count.store_bits(0);
    size.store_bits(0);
    values.set_bits(0, 8);
    values.set_address(1, count);
    values.set_bits(2, 0);
    values.set_address(3, size);
    CHECK(windows_preferred_languages(values, 0, true));
    const auto units = static_cast<Index>(size.load_bits());
    const auto expected = pal::windows_ui_languages(units);
    CHECK(expected.success && units == expected.units && count.load_bits() == expected.count);
    // All destinations must be valid before the first visible write.
    count.store_bits(0);
    size.store_bits(0);
    values.set_address(3, size.read_only());
    rejects([&] { windows_preferred_languages(values, 0, true); });
    CHECK(!count.load_bits() && !size.load_bits());
    const auto pair = values.allocate_local(8, 2048);
    pair.store_bits(0);
    values.set_address(1, pair.slice(0, 4));
    values.set_address(3, pair.slice(2, 4));
    rejects([&] { windows_preferred_languages(values, 0, true); });
    CHECK(!pair.load_bits());
    values.set_address(3, pair.slice(4, 4));
    CHECK(windows_preferred_languages(values, 0, true));
    CHECK(pair.slice(0, 4).load_bits() == expected.count && pair.slice(4, 4).load_bits() == units);
    values.set_address(1, count);
    values.set_address(3, size);
    size.store_bits(units);
    const auto storage = heap.allocate(table.szarray(table.primitive(3)), units);
    const auto chars = values.view(vm::ManagedAccess::elements(heap.heap(), storage, 0, units));
    const auto read = [&] { return windows_preferred_languages(values, 0, false); };
    chars.slice(0, 2).store_bits(0xffff);
    values.set_address(2, chars);
    values.set_address(1, count.read_only());
    rejects(read);
    CHECK(chars.slice(0, 2).load_bits() == 0xffff && !count.load_bits() && size.load_bits() == units);
    values.set_address(1, count);
    values.set_address(3, size.read_only());
    rejects(read);
    CHECK(chars.slice(0, 2).load_bits() == 0xffff && !count.load_bits() && size.load_bits() == units);
    values.set_address(3, size);
    values.set_address(2, chars.read_only());
    rejects(read);
    const auto compare = [&](const vm::ManagedAddress& data) {
        values.set_address(2, data);
        CHECK(read());
        for (Index i = 0; i < units; ++i) {
            CHECK(data.slice(i * 2, 2).load_bits() == expected.data[i]);
        }
    };
    compare(chars);
    if (units <= 256) {
        compare(values.allocate_local(units * 2, 2048));
    }
    count.store_bits(0);
    const auto block = values.allocate_local(units * 2 + 4, UINT32_MAX);
    values.set_address(2, block.slice(2, units * 2));
    values.set_address(1, block.slice(0, 4));
    rejects(read);
    values.set_address(1, count);
    const auto tail = block.slice(units * 2, 4);
    tail.store_bits(units);
    values.set_address(3, tail);
    rejects(read);
    CHECK(!count.load_bits() && tail.load_bits() == units);
    values.set_address(3, size);
    // A live constructor-only writer is not a general PAL destination.
    const auto pending = heap.begin_string(units);
    values.set_address(2, vm::ManagedAccess::string_constructor(heap.heap(), pending));
    rejects(read);
    rejects([&] { heap.finish_string(pending); });
    CHECK(!count.load_bits() && size.load_bits() == units);
    constexpr auto too_many = max_transfer_bytes / 2 + 1;
    values.set_address(2, values.allocate_local(too_many * 2, UINT32_MAX));
    size.store_bits(too_many);
    rejects(read, Error::LimitExceeded);
    CHECK(!count.load_bits() && size.load_bits() == too_many);
    size.store_bits(units);
    count.store_bits(expected.count);
    values.set_address(2, chars.slice(0, 2));
    rejects(read);
    size.store_bits(1);
    CHECK(!read() && size.load_bits() == 1 && count.load_bits() == expected.count);
    values.set_bits(0, 4);
    rejects(read);
    values.set_bits(0, 8);
    values.set_address(3, count);
    rejects(read);
}

void execute_locale_int(types::InstantiationTable& table) {
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::CallStack stack(2, 12);
    stack.enter({1, 1, 6, 0}, nullptr, 0);
    vm::ManagedValues values(stack, heap.heap());
    values.push();

    // Bounded Win32 PAL + runtime service tests for GetLocaleInfoExInt.
    constexpr Index return_number = 0x20000000u;
    constexpr Index no_override = 0x80000000u;
    constexpr Index allowed_lctypes[] = {
        1, 11, 13, 17, 25, 27, 28, 91, 112, 116, 117, 125,
        4100, 4105, 4108, 4109, 4112, 4113, 4114, 4116
    };
    for (Index base : allowed_lctypes) {
        const auto a = pal::windows_locale_int(u"en-US", false, return_number | base);
        const auto b = pal::windows_locale_int(u"en-US", false, return_number | no_override | base);
        CHECK(a.length == 2u && b.length == 2u);
    }
    CHECK(pal::windows_locale_int(u"en-US", false, return_number | 1u).value == 0x0409u);
    CHECK(pal::windows_locale_int(u"en-US", false, return_number | no_override | 17u).value == 2u);
    CHECK(pal::windows_locale_int(u"en-US", false, return_number | no_override | 4100u).value == 1252u);
    CHECK(pal::windows_locale_int(u"en-US", false, return_number | no_override | 4105u).value == 1u);
    CHECK(pal::windows_locale_int(u"en-US", false, return_number | 125u).value == 0u);
    CHECK(pal::windows_locale_int(u"", false, return_number | 1u).value == 0x007fu);
    CHECK(pal::windows_locale_int(u"", false, return_number | no_override | 17u).value == 2u);
    CHECK(pal::windows_locale_int(u"fr-CA", false, return_number | 1u).value == 0x0c0cu);
    CHECK(pal::windows_locale_int(u"zh-CN", false, return_number | 1u).value == 0x0804u);
    const auto user_cal = pal::windows_locale_int(u"", true, return_number | 4105u);
    CHECK(user_cal.length == 2u && user_cal.value > 0u);
    const auto sys_cal = pal::windows_locale_int(u"!x-sys-default-locale", false, return_number | 4105u);
    CHECK(sys_cal.length == 2u && sys_cal.value > 0u);

    // Constructed BCP-47 tags report 1 for LCTYPE 125 (predefined en-US reports 0).
    CHECK(pal::windows_locale_int(u"zz-ZZ", false, return_number | 125u).value == 1u);

    // Native lookup failures and overlong names return {0, 0} without throwing.
    const auto missing = pal::windows_locale_int(u"invalid_locale!", false, return_number | 4105u);
    CHECK(missing.length == 0u && missing.value == 0u);
    const std::u16string max_invalid(84, u'!');
    const auto invalid84 = pal::windows_locale_int(max_invalid, false, return_number | 4105u);
    CHECK(invalid84.length == 0u && invalid84.value == 0u);
    const std::u16string overlong(85, u'a');
    const auto invalid85 = pal::windows_locale_int(overlong, false, return_number | 4105u);
    CHECK(invalid85.length == 0u && invalid85.value == 0u);

    // PAL security rejections.
    rejects([&] { pal::windows_locale_int(u"en-US", false, 4105u); });
    rejects([&] { pal::windows_locale_int(u"en-US", false, no_override | 4105u); });
    rejects([&] { pal::windows_locale_int(u"en-US", false, return_number | 0x40000000u | 4105u); });
    rejects([&] { pal::windows_locale_int(u"en-US", false, return_number | 0x5cu); });
    rejects([&] { pal::windows_locale_int(u"en-US", false, return_number | 0u); });
    rejects([&] { pal::windows_locale_int(u"en-US", false, return_number | 0x9999u); });
    rejects([&] { pal::windows_locale_int(u"en-US", true, return_number | 4105u); }, Error::BadArgument);
    const std::u16string nul_short(u"en\0US", 5);
    rejects([&] { pal::windows_locale_int(nul_short, false, return_number | 4105u); });
    std::u16string nul_long(u"en-US\0", 6);
    nul_long.append(90, u'a');
    rejects([&] { pal::windows_locale_int(nul_long, false, return_number | 4105u); });

    // Managed service execution and boundary rejections.
    const auto str_type = table.primitive(14);
    const auto make_string = [&](std::u16string_view text) -> gc::ObjectRef {
        if (text.empty()) {
            return heap.empty_string();
        }
        const Bytes bytes{reinterpret_cast<const std::uint8_t*>(text.data()),
                          static_cast<Index>(text.size() * 2)};
        return heap.allocate_string(str_type, bytes);
    };
    const auto out = values.allocate_local(4, 2048);
    const auto query_int = [&] { return windows_locale_int(values, heap, 0); };

    out.store_bits(0);
    values.set_reference(0, {});
    values.set_bits(1, return_number | 4105u);
    values.set_address(2, out);
    values.set_bits(3, 4);
    CHECK(query_int() == 2u && out.load_bits() == user_cal.value);

    out.store_bits(0);
    values.set_reference(0, heap.empty_string());
    values.set_bits(1, return_number | 1u);
    CHECK(query_int() == 2u && out.load_bits() == 0x007fu);

    // Verify sign-extended 64-bit I32 slot bits (matching interp Op::Or) work.
    out.store_bits(0);
    values.set_reference(0, make_string(u"en-US"));
    values.set_bits(1, UINT64_C(0xffffffffa0000011));
    CHECK(query_int() == 2u && out.load_bits() == 2u);

    out.store_bits(0x12345678u);
    values.set_bits(1, return_number | 125u);
    CHECK(query_int() == 2u && out.load_bits() == 0u);

    // Native failures must leave destination untouched.
    out.store_bits(0x12345678u);
    values.set_reference(0, make_string(u"invalid_locale!"));
    values.set_bits(1, return_number | 4105u);
    CHECK(query_int() == 0u && out.load_bits() == 0x12345678u);

    const std::u16string huge_name(200, u'x');
    values.set_reference(0, make_string(huge_name));
    CHECK(query_int() == 0u && out.load_bits() == 0x12345678u);

    // Reject bad cchData, bad LCType, embedded NUL, non-String, and bad dest.
    values.set_reference(0, make_string(u"en-US"));
    values.set_bits(3, 2);
    rejects(query_int);
    values.set_bits(3, 5);
    rejects(query_int);
    values.set_bits(3, UINT64_C(0x100000004));
    rejects(query_int);
    values.set_bits(3, 4);
    values.set_bits(1, return_number | 0x5cu);
    rejects(query_int);
    values.set_bits(1, 4105u);
    rejects(query_int);
    values.set_bits(1, return_number | 4105u);
    values.set_reference(0, make_string(nul_short));
    rejects(query_int);
    values.set_reference(0, make_string(nul_long));
    rejects(query_int);
    const auto ints = heap.allocate(table.szarray(table.primitive(8)), 1);
    values.set_reference(0, ints);
    rejects(query_int);
    values.set_reference(0, make_string(u"en-US"));
    values.set_address(2, out.read_only());
    rejects(query_int);
    values.set_address(2, out.slice(0, 2));
    rejects(query_int);
    values.set_address(2, values.allocate_local(8, 2048));
    rejects(query_int);
    values.set_address(2, vm::ManagedAccess::elements(heap.heap(), ints, 0, 1));
    rejects(query_int);
    CHECK(out.load_bits() == 0x12345678u);
}

void plan_locale_int(types::InstantiationTable& table) {
    // 0x060034b5 must remain rejected as a top-level managed entry.
    rejects([&] { prepare::plan_managed(table, table.entry({0, 0x060034b5})); });

    // Certified CoreLib callers plan cleanly through 0x060034b5 without
    // enqueuing the char*-typed 0x060034b6 / 0x06000052 chain.
    for (Index caller_token : {0x060034b9u, 0x060034bbu, 0x060034bdu}) {
        const auto plan = prepare::plan_managed(table, table.entry({0, caller_token}));
        bool saw_int_wrapper = false;
        bool saw_int_site = false;
        bool saw_char_bridge = false;
        for (const auto& method : plan.methods) {
            if (method.definition.token == 0x060034b5u) {
                saw_int_wrapper = true;
                for (const auto& site : method.checked.sites) {
                    if (site.binding.service == static_cast<Index>(Service::WindowsLocaleInt)) {
                        saw_int_site = true;
                        CHECK(windows_locale_site(table, method.id, site));
                    }
                }
            }
            if (method.definition.token == 0x060034b6u || method.definition.token == 0x06000052u) {
                saw_char_bridge = true;
            }
        }
        CHECK(saw_int_wrapper && saw_int_site && !saw_char_bridge);
    }
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    std::ifstream input(argv[1], std::ios::binary | std::ios::ate);
    const auto length = static_cast<std::streamoff>(input.tellg());
    CHECK(length > 0 && length <= UINT32_MAX);
    std::vector<std::uint8_t> file(static_cast<std::size_t>(length));
    input.seekg(0);
    CHECK(input.read(reinterpret_cast<char*>(file.data()), length).good());
    try {
        const loader::FrameworkInput core({file.data(), static_cast<Index>(file.size())}, "win-x64");
        const types::BindingScope scope({&core.image()}, {&core});
        types::InstantiationTable table(scope);
        projection(table);
        execute_leaf(table);
        execute_locale_int(table);
        plan_locale_int(table);
    } catch (const Failure& f) {
        std::fprintf(stderr, "%s token=%08x IL=%08x\n", f.reason, f.token, f.il_offset);
        return 1;
    }
    std::puts("Windows locale sites and bounded service OK");
    return 0;
}
