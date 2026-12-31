#include "types/dispatch_map.h"

#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "interp/slot_code.h"
#include "loader/framework_input.h"
#include "prepare/dispatch_plan.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "types/static_dispatch.h"
#include "vm/static_state.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::types;

void require(bool ok, const char* reason) {
    if (!ok) {
        throw std::runtime_error(reason);
    }
}

std::vector<std::uint8_t> read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    require(file.good(), "missing dispatch test input");
    return {std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
}

Bytes view(const std::vector<std::uint8_t>& bytes) {
    require(bytes.size() <= UINT32_MAX, "dispatch image too large");
    return {bytes.data(), static_cast<std::uint32_t>(bytes.size())};
}

struct Enumerators {
    TypeId boxed = 0;
    TypeId empty = 0;
};

// Read both receiver types from the actual explicit IEnumerable<T> implementation.
// A successful binding only proves target selection. Neither branch runs here.
Enumerators enumerators(InstantiationTable& instances, MethodId factory, TypeId list) {
    const auto def = instances.method(factory).definition;
    const auto& core = instances.scope().image(def.image);
    Enumerators result;
    for (const auto& op : il::decode(core.body(def.token).il)) {
        if (op.code == il::Code::Box) {
            result.boxed = instances.bind_type(factory, op.operand);
        } else if (op.code == il::Code::Ldsfld) {
            result.empty = instances.field(instances.bind_field(factory, op.operand)).value;
        }
    }
    require(result.boxed && result.empty, "missing nonempty or empty enumerator");
    const auto& boxed = instances.type(result.boxed);
    const auto& empty = instances.type(result.empty);
    require(instances.scope().enclosing(boxed.definition) == instances.type(list).definition.token &&
            boxed.arguments == instances.type(list).arguments && empty.arguments == boxed.arguments &&
            instances.is_value_type(result.boxed) && !instances.is_value_type(result.empty),
            "wrong closed enumerator type or representation");
    return result;
}

void exercise(const BindingScope& scope) {
    InstantiationTable instances(scope);
    const auto& cases = scope.image(0);
    const auto token = cases.resolve_i32("Nova.Tests.KernelCases", "Dispatch", "i32(i32)");
    const auto root = instances.entry({0, token});
    const auto core_index = scope.core_library().value();
    const auto& core = scope.image(core_index);
    constexpr std::array<std::uint32_t, 6> offsets{0x17, 0x1d, 0x23, 0x2c, 0x3c, 0x49};
    constexpr std::array<std::string_view, 6> names{
        "Add", "get_Count", "System.Collections.Generic.IEnumerable<T>.GetEnumerator",
        "get_Current", "MoveNext", "Dispose"
    };
    TypeId list = 0;
    Enumerators iterators;
    std::size_t site = 0;
    for (const auto& op : il::decode(cases.body(token).il)) {
        if (op.code == il::Code::Newobj) {
            list = instances.method(instances.bind_method(root, op.operand)).owner;
            require(instances.type(list).definition ==
                    scope.find_type(core_index, "System.Collections.Generic", "List`1"),
                    "constructor did not bind to the framework list");
        }
        if (op.code != il::Code::Callvirt) {
            continue;
        }
        require(site < offsets.size() && op.il_offset == offsets[site], "unexpected Dispatch call site");
        const auto declaration = instances.bind_method(root, op.operand);
        const auto receiver = site < 3 ? list : iterators.boxed;
        const auto target = resolve_virtual(instances, declaration, receiver);
        const auto& impl = instances.method(target.method);
        require(impl.definition.image == core_index && impl.owner == receiver &&
                core.method(impl.definition.token).name == names[site] &&
                !il::decode(core.body(impl.definition.token).il).empty(),
                "wrong or empty CoreLib implementation");
        require(target.explicit_implementation == (site == 2) &&
                target.receiver == (site < 3 ? ReceiverAction::Object : ReceiverAction::Unbox),
                "incorrect interface binding or receiver adjustment");
        const auto alias = resolve_virtual(instances, declaration, receiver, instances.method(declaration).owner);
        require(alias.method == target.method &&
                alias.receiver == (site < 3 ? ReceiverAction::Dereference : ReceiverAction::Unbox),
                "constrained interface reference lost the actual receiver");
        std::printf("IL_%04x %08x -> %08x\n", op.il_offset,
                    instances.method(declaration).definition.token, impl.definition.token);
        if (site == 2) {
            iterators = enumerators(instances, target.method, list);
        } else if (site >= 3) {
            const auto borrowed = resolve_virtual(instances, declaration, receiver, receiver);
            require(borrowed.method == target.method && borrowed.receiver == ReceiverAction::BorrowValue,
                    "constrained value dispatch did not preserve the address");
            const auto other = resolve_virtual(instances, declaration, iterators.empty);
            const auto& empty = instances.method(other.method);
            require(other.receiver == ReceiverAction::Object && other.method != target.method &&
                    empty.definition.image == core_index && core.method(empty.definition.token).name == names[site],
                    "empty enumeration reused the boxed target");
            try {
                resolve_virtual(instances, declaration, iterators.empty, receiver);
                throw std::runtime_error("accepted false constrained receiver");
            } catch (const Failure& failure) {
                require(failure.code == Error::BadImage && failure.token == instances.method(declaration).definition.token,
                        "wrong constrained rejection");
            }
            require(resolve_virtual(instances, declaration, receiver).method == target.method,
                    "failure changed later target selection");
        }
        ++site;
    }
    require(site == offsets.size(), "missing Dispatch call sites");
}

MethodId find_method(InstantiationTable& instances, TypeId owner, std::string_view name,
                     std::size_t param_count) {
    const auto def = instances.type(owner).definition;
    const auto& image = instances.scope().image(def.image);
    const auto& rows = image.tables();
    const auto end = (def.token & 0xffffffu) == rows.rows(2)
        ? rows.rows(6) + 1 : rows.column(def.token + 1, 5);
    for (auto i = rows.column(def.token, 5); i < end; ++i) {
        const auto token = 0x06000000u | i;
        const auto info = image.method(token);
        if (info.name != name) continue;
        const auto id = instances.declared_method(owner, token);
        if (instances.method(id).parameters.size() == param_count) {
            return id;
        }
    }
    throw std::runtime_error("missing CoreLib dispatch method");
}

void factory_binding(const BindingScope& scope) {
    InstantiationTable table(scope);
    const auto core = scope.core_library().value();
    const auto helpers = table.bind_type_in(table.module_type(core),
        scope.find_type(core, "System.Collections.Generic", "ComparerHelpers").token);
    const auto eq_factory = find_method(table, helpers, "CreateDefaultEqualityComparer", 1);
    const auto cmp_factory = find_method(table, helpers, "CreateDefaultComparer", 1);
    const auto str = table.primitive(0x0e);
    const auto i32 = table.primitive(0x08);
    const auto obj = table.primitive(0x1c);

    // String-only, then int, then duplicate checks.
    prepare::DispatchPlan string_first;
    require(string_first.bind_factory(table, eq_factory, {ir::Fact{ir::FactKind::Type, str}}),
            "string equality comparer factory proof rejected");
    const auto* proof = string_first.factory(eq_factory);
    require(proof && proof->reverse && proof->targets.empty(),
            "string equality comparer should not fabricate generic activation");
    require(!string_first.bind_factory(table, eq_factory, {ir::Fact{ir::FactKind::Type, str}}),
            "duplicate string factory proof reported change");
    require(string_first.bind_factory(table, eq_factory, {ir::Fact{ir::FactKind::Type, i32}}),
            "int equality comparer not added after string");
    require(proof->targets.size() == 1 && proof->targets.front().argument == i32,
            "missing int activation target after string");
    require(!string_first.bind_factory(table, eq_factory, {ir::Fact{ir::FactKind::Type, i32}}),
            "duplicate int activation reported change");

    // Reverse order: int first, then string (must not crash on empty proof.targets).
    prepare::DispatchPlan int_first;
    require(int_first.bind_factory(table, eq_factory, {ir::Fact{ir::FactKind::Type, i32}}),
            "int equality comparer rejected");
    require(!int_first.bind_factory(table, eq_factory, {ir::Fact{ir::FactKind::Type, str}}),
            "string after int should preserve existing activation list");
    const auto* rev = int_first.factory(eq_factory);
    require(rev && rev->targets.size() == 1 && rev->targets.front().argument == i32,
            "string corrupted int activation list");

    // Both factory slots (comparer + equality comparer) coexist independently,
    // and retained_bytes reflects the per-caller map growth.
    const auto before_cmp_bytes = int_first.retained_bytes();
    require(int_first.factory(0) == nullptr && int_first.factory(cmp_factory) == nullptr,
            "unexpected factory before binding");
    require(int_first.bind_factory(table, cmp_factory, {ir::Fact{ir::FactKind::Type, str}}),
            "string IComparable comparer rejected");
    const auto* cmp = int_first.factory(cmp_factory);
    require(cmp && !cmp->reverse && cmp->targets.size() == 1 && cmp->targets.front().argument == str &&
            int_first.retained_bytes() > before_cmp_bytes,
            "comparer slot collided with equality comparer slot or retained_bytes did not grow");

    // Nullable<int> remains rejected while object uses the ObjectEqualityComparer<T> fallback.
    const auto open_nullable = table.bind_type_token(
        eq_factory, scope.find_type(core, "System", "Nullable`1").token);
    const auto nullable_i32 = table.construct_unary(open_nullable, i32);
    try {
        int_first.bind_factory(table, eq_factory, {ir::Fact{ir::FactKind::Type, nullable_i32}});
        throw std::runtime_error("accepted unproved Nullable<int> equality comparer activation");
    } catch (const Failure& failure) {
        require(failure.code == Error::Unsupported, "wrong rejection for Nullable<int> factory");
    }
    {
        prepare::DispatchPlan fallback_plan;
        require(fallback_plan.bind_factory(table, eq_factory, {ir::Fact{ir::FactKind::Type, obj}}),
                "object equality comparer fallback rejected");
        const auto* fb = fallback_plan.factory(eq_factory);
        require(fb && fb->targets.size() == 1 && fb->targets.front().argument == obj &&
                fb->is_fallback_constructor(table, fb->targets.front().constructor),
                "object equality comparer did not bind ObjectEqualityComparer<T> fallback");
    }

    // ArraySortHelper<T>::CreateArraySortHelper (comparable & non-comparable constructor == 0)
    // coexists with ComparerHelpers in the same DispatchPlan and survives DispatchClosure::observe.
    const auto sort_proto = table.bind_type_token(
        eq_factory, scope.find_type(core, "System.Collections.Generic", "ArraySortHelper`1").token);
    const auto sort_int = table.construct_unary(sort_proto, i32);
    const auto sort_obj = table.construct_unary(sort_proto, obj);
    const auto sort_int_factory = find_method(table, sort_int, "CreateArraySortHelper", 0);
    const auto sort_obj_factory = find_method(table, sort_obj, "CreateArraySortHelper", 0);
    const auto before_sort_bytes = int_first.retained_bytes();
    require(int_first.bind_factory(table, sort_int_factory, {}),
            "comparable ArraySortHelper<int> factory rejected");
    require(!int_first.bind_factory(table, sort_int_factory, {}),
            "duplicate ArraySortHelper<int> factory reported change");
    require(int_first.bind_factory(table, sort_obj_factory, {}),
            "non-comparable ArraySortHelper<object> factory rejected");
    const auto* sort_int_proof = int_first.factory(sort_int_factory);
    const auto* sort_obj_proof = int_first.factory(sort_obj_factory);
    require(sort_int_proof && sort_int_proof->sort_helper && !sort_int_proof->reverse &&
            sort_int_proof->targets.size() == 1 && sort_int_proof->targets.front().constructor != 0,
            "comparable ArraySortHelper<int> missing constructor target");
    require(sort_obj_proof && sort_obj_proof->sort_helper && !sort_obj_proof->reverse &&
            sort_obj_proof->targets.size() == 1 && sort_obj_proof->targets.front().constructor == 0,
            "non-comparable ArraySortHelper<object> should record zero constructor");
    require(int_first.factory(eq_factory) == rev && int_first.factory(cmp_factory) == cmp &&
            int_first.retained_bytes() > before_sort_bytes,
            "existing factory pointers invalidated or retained_bytes did not grow");

    // DispatchClosure::observe must ignore constructor == 0 entries at ActivateGeneric sites.
    ir::CheckedMethod sort_checked{};
    ir::ManagedSite activate{};
    activate.op = ir::ManagedOp::Call;
    activate.il_offset = 0x39u;
    activate.binding.service = static_cast<std::uint32_t>(bcl::net10::Service::ActivateGeneric);
    sort_checked.sites.push_back(activate);
    prepare::DispatchClosure closure;
    require(closure.observe(table, sort_obj_factory, sort_checked, int_first).empty(),
            "zero-constructor ActivateGeneric emitted unexpected virtual edges");
    closure.finish(int_first);
}

void cross_call_receivers(const BindingScope& scope) {
    InstantiationTable table(scope);
    const auto caller = table.entry({0, scope.image(0).resolve_i32("Nova.Tests.KernelCases", "Dispatch", "i32(i32)")});
    const auto caller_def = table.method(caller).definition;
    const auto ex = table.core_type("Exception");
    const auto atm = table.core_type("ArrayTypeMismatchException");
    const auto ice = table.core_type("InvalidCastException");
    const auto arg_ex = table.core_type("ArgumentException");
    const auto tie = table.core_type("TypeInitializationException");
    const auto str = table.primitive(0x0e);
    const auto i32_arr = table.szarray(table.primitive(0x08));
    const auto u32_arr = table.szarray(table.primitive(0x09));
    const auto rt = table.core_type("RuntimeType");
    const auto get_message = find_method(table, ex, "get_Message", 0);
    const auto arg_get_message = find_method(table, arg_ex, "get_Message", 0);
    require(get_message != arg_get_message, "ArgumentException must override get_Message");

    const auto make_load_static = [](TypeId type, std::uint32_t offset) {
        ir::ManagedSite site{};
        site.op = ir::ManagedOp::LoadStatic;
        site.il_offset = offset;
        site.binding.value = {ir::Kind::Ref, type};
        site.result = {ir::Kind::Ref, type};
        return site;
    };
    const auto make_callvirt = [&](MethodId decl, TypeId bound, std::uint32_t offset) {
        ir::ManagedSite site{};
        site.op = ir::ManagedOp::CallVirt;
        site.il_offset = offset;
        site.count = 1;
        site.binding.symbol = decl;
        site.binding.owner = {ir::Kind::Ref, table.method(decl).owner};
        site.binding.receiver_type = bound;
        site.result = {ir::Kind::Ref, str};
        return site;
    };
    const auto make_newobj = [&](TypeId type, std::uint32_t offset) {
        ir::ManagedSite site{};
        site.op = ir::ManagedOp::NewObject;
        site.il_offset = offset;
        site.binding.owner = {ir::Kind::Ref, type};
        site.result = {ir::Kind::Ref, type};
        return site;
    };

    // Case A: LoadStatic Exception + CallVirt Exception::get_Message across calls.
    ir::CheckedMethod reader;
    reader.sites.push_back(make_load_static(ex, 0));
    reader.sites.push_back(make_callvirt(get_message, ex, 6));

    // Empty known set still rejects at preparation with exact site attribution.
    {
        std::set<TypeId> empty;
        prepare::DispatchPlan plan;
        prepare::DispatchClosure closure(&empty, caller);
        closure.observe(table, caller, reader, plan);
        try {
            closure.finish(plan);
            throw std::runtime_error("empty known set accepted open virtual call");
        } catch (const Failure& failure) {
            require(failure.code == Error::Unsupported && failure.il_offset == 6 &&
                    failure.token == caller_def.token && failure.image_index == caller_def.image,
                    "wrong attribution for unmatched cross-call virtual site");
        }
    }

    // Prior call allocated ArrayTypeMismatchException alongside unrelated types.
    std::set<TypeId> known{atm, str, i32_arr};
    prepare::DispatchPlan first_plan;
    {
        prepare::DispatchClosure closure(&known, caller);
        const auto edges = closure.observe(table, caller, reader, first_plan);
        closure.finish(first_plan);
        require(edges.size() == 1 && edges.front().receiver == atm &&
                edges.front().target.method == get_message,
                "cross-call admission admitted unrelated types or wrong target");
    }
    require(first_plan.targets().size() == 1, "unexpected cross-call target count");
    require(first_plan.supports_receivers(table, known), "plan rejected its own known set");

    // Adding unrelated types must NOT invalidate the cached plan.
    known.insert(rt);
    known.insert(u32_arr);
    require(first_plan.supports_receivers(table, known),
            "unrelated runtime types spuriously invalidated cached dispatch plan");

    // Adding a new compatible exception subtype MUST invalidate the cached plan.
    known.insert(arg_ex);
    require(!first_plan.supports_receivers(table, known),
            "new compatible receiver failed to invalidate cached dispatch plan");

    // Rebuilding with {atm, arg_ex, ...} prepares both overrides and alternates cleanly.
    prepare::DispatchPlan rebuilt;
    {
        prepare::DispatchClosure closure(&known, caller);
        const auto edges = closure.observe(table, caller, reader, rebuilt);
        closure.finish(rebuilt);
        require(edges.size() == 2 && rebuilt.targets().size() == 2,
                "rebuilt plan missed one of the cross-call exception receivers");
    }
    require(rebuilt.supports_receivers(table, known), "rebuilt plan rejected current known set");
    require(rebuilt.select(caller, 6, get_message, atm).method == get_message &&
            rebuilt.select(caller, 6, get_message, arg_ex).method == arg_get_message &&
            rebuilt.select(caller, 6, get_message, atm).method == get_message,
            "alternating cross-call receivers did not select distinct overrides");
    require(rebuilt.retained_bytes() > first_plan.retained_bytes(),
            "retained_bytes did not account for grown open dispatch state");

    // Case B: Mixed local allocation + external static bound must still invalidate on new subtype.
    ir::CheckedMethod mixed;
    mixed.sites.push_back(make_newobj(atm, 0));
    mixed.sites.push_back(make_load_static(ex, 5));
    mixed.sites.push_back(make_callvirt(get_message, ex, 10));
    {
        std::set<TypeId> empty;
        prepare::DispatchPlan plan;
        prepare::DispatchClosure closure(&empty, caller);
        closure.observe(table, caller, mixed, plan);
        closure.finish(plan);
        require(plan.targets().size() == 1, "mixed site lost local receiver");
        require(plan.supports_receivers(table, {atm, str}), "mixed site rejected already-prepared local receiver");
        require(!plan.supports_receivers(table, {atm, ice}),
                "mixed local+external site failed to invalidate on new external subtype");
    }

    // Case C: Self-contained plan (no static/external source) stays completely isolated.
    ir::CheckedMethod isolated;
    isolated.sites.push_back(make_newobj(atm, 0));
    isolated.sites.push_back(make_callvirt(get_message, ex, 6));
    {
        prepare::DispatchPlan plan;
        prepare::DispatchClosure closure(&known, caller);
        closure.observe(table, caller, isolated, plan);
        closure.finish(plan);
        require(plan.targets().size() == 1 && plan.select(caller, 6, get_message, atm).method == get_message,
                "self-contained plan pulled in external receivers");
        require(plan.supports_receivers(table, {atm, ice, arg_ex}),
                "self-contained plan was invalidated by unrelated external receivers");
    }

    // Case D: Sealed static string (no ref fields) and primitive int[] static do not activate unrelated fields.
    ir::CheckedMethod sealed_and_prim;
    sealed_and_prim.sites.push_back(make_load_static(str, 0));
    sealed_and_prim.sites.push_back(make_load_static(i32_arr, 5));
    {
        ir::ManagedSite fld{};
        fld.op = ir::ManagedOp::LoadField;
        fld.il_offset = 10;
        fld.binding.value = {ir::Kind::Ref, ex};
        fld.result = {ir::Kind::Ref, ex};
        sealed_and_prim.sites.push_back(fld);
    }
    sealed_and_prim.sites.push_back(make_newobj(atm, 15));
    sealed_and_prim.sites.push_back(make_callvirt(get_message, ex, 20));
    {
        prepare::DispatchPlan plan;
        prepare::DispatchClosure closure(&known, caller);
        closure.observe(table, caller, sealed_and_prim, plan);
        closure.finish(plan);
        require(plan.targets().size() == 1,
                "primitive array or sealed string static activated unrelated LoadField bound");
        require(plan.supports_receivers(table, {atm, ice, arg_ex}),
                "primitive array static caused spurious Exception invalidation");
    }

    // Case E: Pending TypeInitializationException catch + indirect field read invalidates when TIE appears.
    ir::CheckedMethod catch_tie;
    catch_tie.regions.push_back({0, 0, 10, 10, 10, ex});
    catch_tie.sites.push_back(make_newobj(atm, 0));
    {
        ir::ManagedSite inner{};
        inner.op = ir::ManagedOp::LoadField;
        inner.il_offset = 12;
        inner.binding.value = {ir::Kind::Ref, ex};
        inner.result = {ir::Kind::Ref, ex};
        catch_tie.sites.push_back(inner);
    }
    catch_tie.sites.push_back(make_callvirt(get_message, ex, 18));
    {
        std::set<TypeId> before{str, rt};
        prepare::DispatchPlan plan;
        prepare::DispatchClosure closure(&before, caller);
        closure.observe(table, caller, catch_tie, plan);
        closure.finish(plan);
        require(plan.supports_receivers(table, {str, rt, i32_arr}),
                "pending TIE catch spuriously invalidated on unrelated type");
        require(!plan.supports_receivers(table, {str, rt, tie}),
                "pending TIE catch failed to invalidate when TypeInitializationException appeared");
    }

    // Case F: External admission charges remaining_pairs_ and attributes LimitExceeded.
    {
        prepare::DispatchPlan plan;
        prepare::DispatchClosure limited(&known, caller);
        limited.restrict_budget({0, 1024});
        try {
            limited.observe(table, caller, reader, plan);
            throw std::runtime_error("zero pair budget admitted external receiver");
        } catch (const Failure& failure) {
            require(failure.code == Error::LimitExceeded && failure.token == caller_def.token &&
                    failure.image_index == caller_def.image && failure.il_offset == 0,
                    "wrong attribution for external receiver budget limit");
        }
    }

    // Case G: Same-block StoreStatic overwriting the exact field keeps LoadStatic
    // isolated, whereas an intervening Call or block boundary activates external bounds.
    const auto make_store_static = [](TypeId type, std::uint32_t field_id, std::uint32_t il) {
        ir::ManagedSite site{};
        site.op = ir::ManagedOp::StoreStatic;
        site.il_offset = il;
        site.binding.symbol = field_id;
        site.binding.value = {ir::Kind::Ref, type};
        return site;
    };
    const auto make_load_static_id = [](TypeId type, std::uint32_t field_id, std::uint32_t il) {
        ir::ManagedSite site{};
        site.op = ir::ManagedOp::LoadStatic;
        site.il_offset = il;
        site.binding.symbol = field_id;
        site.binding.value = {ir::Kind::Ref, type};
        site.result = {ir::Kind::Ref, type};
        return site;
    };
    {
        // Use a real non-initonly field id (any nonzero FieldId works when flags aren't initonly).
        const auto ex_fields = table.instance_fields(ex);
        require(!ex_fields.empty(), "missing Exception field for static overwrite test");
        const auto field_id = ex_fields.front();
        const std::set<TypeId> two{atm, ice};

        ir::CheckedMethod same_block;
        same_block.sites.push_back(make_newobj(atm, 0));
        same_block.sites.push_back(make_store_static(ex, field_id, 5));
        same_block.sites.push_back(make_load_static_id(ex, field_id, 10));
        same_block.sites.push_back(make_callvirt(get_message, ex, 15));
        for (std::uint32_t i = 0; i < 4; ++i) {
            same_block.instructions.push_back({ir::Op::Managed, 0, i, 0, i * 5});
        }
        same_block.blocks.push_back({0, 4, 0});
        prepare::DispatchPlan iso;
        prepare::DispatchClosure iso_closure(&two, caller);
        iso_closure.observe(table, caller, same_block, iso);
        iso_closure.finish(iso);
        require(iso.targets().size() == 1 && iso.supports_receivers(table, {atm, ice, arg_ex}),
                "same-block overwritten static load spuriously activated external bounds");

        ir::CheckedMethod split_block = same_block;
        split_block.blocks = {{0, 2, 0}, {2, 2, 0}};
        prepare::DispatchPlan split;
        prepare::DispatchClosure split_closure(&two, caller);
        split_closure.observe(table, caller, split_block, split);
        split_closure.finish(split);
        require(split.targets().size() == 2 && !split.supports_receivers(table, {atm, ice, arg_ex}),
                "cross-block static load failed to activate external bounds");

        ir::CheckedMethod with_call;
        with_call.sites.push_back(make_newobj(atm, 0));
        with_call.sites.push_back(make_store_static(ex, field_id, 5));
        {
            ir::ManagedSite call_site{};
            call_site.op = ir::ManagedOp::Call;
            call_site.il_offset = 8;
            with_call.sites.push_back(call_site);
        }
        with_call.sites.push_back(make_load_static_id(ex, field_id, 10));
        with_call.sites.push_back(make_callvirt(get_message, ex, 15));
        for (std::uint32_t i = 0; i < 5; ++i) {
            with_call.instructions.push_back({ir::Op::Managed, 0, i, 0, with_call.sites[i].il_offset});
        }
        with_call.blocks.push_back({0, 5, 0});
        prepare::DispatchPlan called;
        prepare::DispatchClosure called_closure(&two, caller);
        called_closure.observe(table, caller, with_call, called);
        called_closure.finish(called);
        require(called.targets().size() == 2 && !called.supports_receivers(table, {atm, ice, arg_ex}),
                "static load after intervening call failed to activate external bounds");
    }
}

void variant_and_constrained(const BindingScope& scope) {
    InstantiationTable table(scope);
    const auto core = scope.core_library().value();
    const auto obj = table.primitive(0x1c);
    const auto str = table.primitive(0x0e);
    const auto i32 = table.primitive(0x08);
    const auto obj_to_string = find_method(table, obj, "ToString", 0);

    const auto list_open = table.bind_type_token(obj_to_string,
        scope.find_type(core, "System.Collections.Generic", "List`1").token);
    const auto ienum_open = table.bind_type_token(obj_to_string,
        scope.find_type(core, "System.Collections.Generic", "IEnumerable`1").token);
    const auto icmp_open = table.bind_type_token(obj_to_string,
        scope.find_type(core, "System.Collections.Generic", "IComparer`1").token);
    const auto obj_cmp_open = table.bind_type_token(obj_to_string,
        scope.find_type(core, "System.Collections.Generic", "ObjectComparer`1").token);

    // Covariant interface: IEnumerable<object>.GetEnumerator on List<string>.
    const auto list_str = table.construct_unary(list_open, str);
    const auto ienum_obj = table.construct_unary(ienum_open, obj);
    const auto get_enum_obj = find_method(table, ienum_obj, "GetEnumerator", 0);
    const auto cov_target = resolve_virtual(table, get_enum_obj, list_str);
    require(cov_target.receiver == ReceiverAction::Object && cov_target.explicit_implementation &&
            table.method(cov_target.method).owner == list_str &&
            scope.image(core).method(table.method(cov_target.method).definition.token).name ==
                "System.Collections.Generic.IEnumerable<T>.GetEnumerator",
            "covariant IEnumerable<object>.GetEnumerator failed on List<string>");

    // Contravariant interface: IComparer<string>.Compare on ObjectComparer<object>.
    const auto obj_cmp = table.construct_unary(obj_cmp_open, obj);
    const auto icmp_str = table.construct_unary(icmp_open, str);
    const auto cmp_str = find_method(table, icmp_str, "Compare", 2);
    const auto contra_target = resolve_virtual(table, cmp_str, obj_cmp);
    require(contra_target.receiver == ReceiverAction::Object && !contra_target.explicit_implementation &&
            table.method(contra_target.method).owner == obj_cmp &&
            scope.image(core).method(table.method(contra_target.method).definition.token).name == "Compare",
            "contravariant IComparer<string>.Compare failed on ObjectComparer<object>");

    // Value type inheriting ValueType::ToString (not overridden) vs overriding Int32::ToString.
    const auto list_i32 = table.construct_unary(list_open, i32);
    const auto get_enum_i32 = find_method(table, list_i32, "GetEnumerator", 0);
    const auto enumerator = table.method(get_enum_i32).result;
    const auto vt = table.core_type("ValueType");

    const auto boxed_inherited = resolve_virtual(table, obj_to_string, enumerator);
    const auto constrained_inherited = resolve_virtual(table, obj_to_string, enumerator, enumerator);
    const auto ref_inherited = resolve_virtual(table, obj_to_string, enumerator, obj);
    require(table.method(boxed_inherited.method).owner == vt &&
            boxed_inherited.receiver == ReceiverAction::Object &&
            constrained_inherited.method == boxed_inherited.method &&
            constrained_inherited.receiver == ReceiverAction::Box &&
            ref_inherited.method == boxed_inherited.method &&
            ref_inherited.receiver == ReceiverAction::Dereference,
            "inherited ValueType::ToString dispatch actions mismatch across boxed/constrained/ref");

    const auto boxed_override = resolve_virtual(table, obj_to_string, i32);
    const auto constrained_override = resolve_virtual(table, obj_to_string, i32, i32);
    const auto ref_override = resolve_virtual(table, obj_to_string, i32, obj);
    require(table.method(boxed_override.method).owner == i32 &&
            boxed_override.receiver == ReceiverAction::Unbox &&
            constrained_override.method == boxed_override.method &&
            constrained_override.receiver == ReceiverAction::BorrowValue &&
            ref_override.method == boxed_override.method &&
            ref_override.receiver == ReceiverAction::Unbox,
            "overridden Int32::ToString dispatch actions mismatch across boxed/constrained/ref");
}

void runtime_type_and_array_allocation(const BindingScope& scope) {
    InstantiationTable table(scope);
    const auto core = scope.core_library().value();
    const auto obj = table.primitive(0x1c);
    const auto i32 = table.primitive(0x08);
    const auto str = table.primitive(0x0e);
    const auto i32_arr = table.szarray(i32);
    const auto rt = table.core_type("RuntimeType");
    const auto type_cls = table.core_type("Type");
    const auto rth = table.core_type("RuntimeTypeHandle");
    const auto get_handle = find_method(table, type_cls, "get_TypeHandle", 0);
    const auto obj_to_string = find_method(table, obj, "ToString", 0);
    const auto caller = find_method(table, obj, "GetType", 0);

    // FactKind::Type narrows Type::get_TypeHandle strictly to RuntimeType.
    ir::CheckedMethod type_check;
    {
        ir::ManagedSite tok{};
        tok.op = ir::ManagedOp::TypeToken;
        tok.il_offset = 0;
        type_check.sites.push_back(tok);
    }
    {
        ir::ManagedSite alloc_str{};
        alloc_str.op = ir::ManagedOp::LoadString;
        alloc_str.il_offset = 5;
        alloc_str.binding.value = {ir::Kind::Ref, str};
        type_check.sites.push_back(alloc_str);
    }
    {
        ir::ManagedSite call{};
        call.op = ir::ManagedOp::CallVirt;
        call.il_offset = 10;
        call.binding.symbol = get_handle;
        call.binding.receiver_type = type_cls;
        call.input_facts = {ir::Fact{ir::FactKind::Type}};
        type_check.sites.push_back(call);
    }
    {
        prepare::DispatchPlan plan;
        prepare::DispatchClosure closure;
        closure.observe(table, caller, type_check, plan);
        closure.finish(plan);
        require(plan.targets().size() == 1, "FactKind::Type failed to narrow Type::get_TypeHandle");
        const auto target = plan.select(caller, 10, get_handle, rt);
        require(table.method(target.method).owner == rt && target.receiver == ReceiverAction::Object,
                "wrong RuntimeType::get_TypeHandle target");
    }

    // Service::AllocateNewArray introduces binding.parameters[3].type (T[]) into receivers_.
    ir::CheckedMethod alloc_check;
    {
        ir::ManagedSite alloc{};
        alloc.op = ir::ManagedOp::Call;
        alloc.il_offset = 0;
        alloc.binding.service = static_cast<std::uint32_t>(bcl::net10::Service::AllocateNewArray);
        alloc.binding.parameters = {
            {ir::Kind::Value, rth},
            {ir::Kind::I32, i32},
            {ir::Kind::I32, i32},
            {ir::Kind::ByRef, i32_arr},
        };
        alloc_check.sites.push_back(alloc);
    }
    {
        ir::ManagedSite call{};
        call.op = ir::ManagedOp::CallVirt;
        call.il_offset = 8;
        call.binding.symbol = obj_to_string;
        call.binding.receiver_type = table.core_type("Array");
        alloc_check.sites.push_back(call);
    }
    {
        prepare::DispatchPlan plan;
        prepare::DispatchClosure closure;
        closure.observe(table, caller, alloc_check, plan);
        closure.finish(plan);
        require(plan.targets().size() == 1, "AllocateNewArray failed to introduce array receiver");
        const auto target = plan.select(caller, 8, obj_to_string, i32_arr);
        require(table.method(target.method).owner == obj && target.receiver == ReceiverAction::Object,
                "wrong array ToString target after AllocateNewArray");
    }

    // CoreLib INumberBase<TSelf> protected static abstract TryConvertTo* slots resolve cleanly.
    const auto inum_open = table.bind_type_token(caller,
        scope.find_type(core, "System.Numerics", "INumberBase`1").token);
    const auto i64 = table.primitive(0x0a);
    const auto f64 = table.primitive(0x0d);
    const auto dec = table.core_type("Decimal");
    for (const auto num : {i32, i64, f64, dec}) {
        const auto inum = table.construct_unary(inum_open, num);
        const auto& rows = scope.image(core).tables();
        const auto td = table.type(inum).definition.token;
        const auto begin = rows.column(td, 5);
        const auto end = (td & 0x00ffffffu) == rows.rows(2) ? rows.rows(6) + 1 : rows.column(td + 1, 5);
        unsigned checked_slots = 0;
        for (auto m = begin; m < end; ++m) {
            const auto md = 0x06000000u | m;
            const auto name = rows.string(rows.column(md, 3));
            if (name != "TryConvertToChecked" && name != "TryConvertToSaturating" &&
                name != "TryConvertToTruncating") {
                continue;
            }
            const auto flags = rows.column(md, 2);
            require((flags & 7u) == 4u && (flags & 0x10u) != 0u, "expected Family Static INumberBase slot");
            // Verify static interface witness binds cleanly for closed numeric receiver.
            std::uint32_t work = 65536;
            verify_static_witness(table, inum, md, num, work);
            ++checked_slots;
        }
        require(checked_slots == 3, "expected 3 protected static abstract TryConvertTo* slots on INumberBase`1");
    }
}

void szarray_generic_interfaces(const BindingScope& scope) {
    InstantiationTable table(scope);
    const auto core = scope.core_library().value();
    const auto caller = table.entry({0, scope.image(0).resolve_i32("Nova.Tests.KernelCases", "Dispatch", "i32(i32)")});
    const auto i32 = table.primitive(0x08);
    const auto u32 = table.primitive(0x09);
    const auto str = table.primitive(0x0e);
    const auto obj = table.primitive(0x1c);
    const auto i32_arr = table.szarray(i32);
    const auto str_arr = table.szarray(str);
    const auto obj_arr = table.szarray(obj);
    const auto helper = table.core_type("SZArrayHelper");
    const auto core_caller = find_method(table, table.core_type("Array"), "get_Length", 0);
    const auto& core_image = scope.image(core);

    const auto close_generic = [&](std::string_view ns, std::string_view name, TypeId arg) {
        const auto proto = table.bind_type_token(core_caller, scope.find_type(core, ns, name).token);
        return table.construct_unary(proto, arg);
    };

    // All 5 synthetic generic SZArray interfaces and all 15 slots map uniquely onto System.SZArrayHelper<T>.
    const auto ilist_i32 = close_generic("System.Collections.Generic", "IList`1", i32);
    const auto icoll_i32 = close_generic("System.Collections.Generic", "ICollection`1", i32);
    const auto ienum_i32 = close_generic("System.Collections.Generic", "IEnumerable`1", i32);
    const auto irolist_i32 = close_generic("System.Collections.Generic", "IReadOnlyList`1", i32);
    const auto irocoll_i32 = close_generic("System.Collections.Generic", "IReadOnlyCollection`1", i32);

    struct SlotSpec {
        TypeId iface;
        std::string_view name;
        std::size_t params;
    };
    const std::array<SlotSpec, 15> specs{{
        {ilist_i32, "get_Item", 1},
        {ilist_i32, "set_Item", 2},
        {ilist_i32, "IndexOf", 1},
        {ilist_i32, "Insert", 2},
        {ilist_i32, "RemoveAt", 1},
        {icoll_i32, "get_Count", 0},
        {icoll_i32, "get_IsReadOnly", 0},
        {icoll_i32, "Add", 1},
        {icoll_i32, "Clear", 0},
        {icoll_i32, "Contains", 1},
        {icoll_i32, "CopyTo", 2},
        {icoll_i32, "Remove", 1},
        {ienum_i32, "GetEnumerator", 0},
        {irolist_i32, "get_Item", 1},
        {irocoll_i32, "get_Count", 0},
    }};
    MethodId ilist_get_item = 0;
    MethodId irolist_get_item = 0;
    MethodId icoll_get_count = 0;
    MethodId irocoll_get_count = 0;
    for (const auto& spec : specs) {
        const auto decl = find_method(table, spec.iface, spec.name, spec.params);
        const auto target = resolve_virtual(table, decl, i32_arr);
        const auto& body = table.method(target.method);
        require(body.owner == helper && body.arguments.size() == 1 && body.arguments.front() == i32 &&
                core_image.method(body.definition.token).name == spec.name &&
                target.receiver == ReceiverAction::Object && target.explicit_implementation &&
                is_szarray_helper_dispatch(table, decl, target.method),
                "SZArray generic interface slot failed to map to System.SZArrayHelper<int>");
        if (spec.iface == ilist_i32 && spec.name == "get_Item") ilist_get_item = target.method;
        if (spec.iface == irolist_i32 && spec.name == "get_Item") irolist_get_item = target.method;
        if (spec.iface == icoll_i32 && spec.name == "get_Count") icoll_get_count = target.method;
        if (spec.iface == irocoll_i32 && spec.name == "get_Count") irocoll_get_count = target.method;
    }
    require(ilist_get_item && ilist_get_item == irolist_get_item &&
            icoll_get_count && icoll_get_count == irocoll_get_count,
            "IList/IReadOnlyList or ICollection/IReadOnlyCollection diverged on SZArrayHelper");

    // Constrained reference dispatch preserves Dereference receiver action.
    const auto irolist_i32_get = find_method(table, irolist_i32, "get_Item", 1);
    const auto constrained_exact = resolve_virtual(table, irolist_i32_get, i32_arr, i32_arr);
    const auto constrained_iface = resolve_virtual(table, irolist_i32_get, i32_arr, irolist_i32);
    require(constrained_exact.method == irolist_get_item &&
            constrained_exact.receiver == ReceiverAction::Dereference &&
            constrained_iface.method == irolist_get_item &&
            constrained_iface.receiver == ReceiverAction::Dereference,
            "constrained SZArray interface dispatch lost Dereference action");

    // Covariant reference array dispatch (string[] -> IList<object> / IReadOnlyList<object>)
    // instantiates SZArrayHelper<object> while nested jagged arrays (int[][] -> IList<int[]>) work cleanly.
    const auto ilist_obj = close_generic("System.Collections.Generic", "IList`1", obj);
    const auto irolist_obj = close_generic("System.Collections.Generic", "IReadOnlyList`1", obj);
    const auto ilist_obj_get = find_method(table, ilist_obj, "get_Item", 1);
    const auto ilist_obj_set = find_method(table, ilist_obj, "set_Item", 2);
    const auto irolist_obj_get = find_method(table, irolist_obj, "get_Item", 1);
    const auto cov_get = resolve_virtual(table, ilist_obj_get, str_arr);
    const auto cov_set = resolve_virtual(table, ilist_obj_set, str_arr);
    const auto cov_ro = resolve_virtual(table, irolist_obj_get, str_arr, irolist_obj);
    require(cov_get.method == cov_ro.method && table.method(cov_get.method).owner == helper &&
            table.method(cov_get.method).arguments == std::vector<TypeId>{obj} &&
            cov_get.receiver == ReceiverAction::Object &&
            cov_ro.receiver == ReceiverAction::Dereference &&
            is_szarray_helper_dispatch(table, ilist_obj_get, cov_get.method) &&
            is_szarray_helper_dispatch(table, ilist_obj_set, cov_set.method),
            "covariant reference SZArray interface dispatch failed");

    // Covariant reference array dispatch to an interface element type (string[] -> IReadOnlyList<IComparable<string>>).
    const auto icomp_str = close_generic("System", "IComparable`1", str);
    const auto irolist_icomp_str = close_generic("System.Collections.Generic", "IReadOnlyList`1", icomp_str);
    const auto irolist_icomp_str_get = find_method(table, irolist_icomp_str, "get_Item", 1);
    const auto cov_iface_target = resolve_virtual(table, irolist_icomp_str_get, str_arr);
    require(table.method(cov_iface_target.method).owner == helper &&
            table.method(cov_iface_target.method).arguments == std::vector<TypeId>{icomp_str} &&
            is_szarray_helper_dispatch(table, irolist_icomp_str_get, cov_iface_target.method),
            "covariant interface-element SZArray dispatch failed");

    // Non-generic System.Collections.IList uses System.Array's explicit implementation, not SZArrayHelper.
    const auto nongeneric_ilist = table.bind_type_in(table.module_type(core),
        scope.find_type(core, "System.Collections", "IList").token);
    const auto nongeneric_get = find_method(table, nongeneric_ilist, "get_Item", 1);
    const auto nongeneric_target = resolve_virtual(table, nongeneric_get, i32_arr);
    require(table.method(nongeneric_target.method).owner == table.core_type("Array") &&
            !is_szarray_helper_dispatch(table, nongeneric_get, nongeneric_target.method),
            "non-generic IList unexpectedly routed to SZArrayHelper");

    // Negative controls for is_szarray_helper_dispatch.
    require(!is_szarray_helper_dispatch(table, 0, 0) &&
            !is_szarray_helper_dispatch(table, irolist_i32_get, icoll_get_count) &&
            !is_szarray_helper_dispatch(table, irolist_i32_get, cov_get.method),
            "is_szarray_helper_dispatch accepted mismatched slot/body");

    // Value-type reduced-element punning (int[] as IList<uint>, DayOfWeek[] as IList<int>) must fail closed.
    const auto ilist_u32 = close_generic("System.Collections.Generic", "IList`1", u32);
    const auto ilist_u32_get = find_method(table, ilist_u32, "get_Item", 1);
    try {
        resolve_virtual(table, ilist_u32_get, i32_arr);
        throw std::runtime_error("accepted int[] as IList<uint> punning");
    } catch (const Failure& failure) {
        require(failure.code == Error::Unsupported, "wrong error for int[] -> IList<uint> punning");
    }
    const auto day_arr = table.szarray(table.core_type("DayOfWeek"));
    try {
        resolve_virtual(table, irolist_i32_get, day_arr);
        throw std::runtime_error("accepted DayOfWeek[] as IReadOnlyList<int> punning");
    } catch (const Failure& failure) {
        require(failure.code == Error::Unsupported, "wrong error for enum[] -> IReadOnlyList<int> punning");
    }

    // Incompatible element types (int[] as IList<object>, object[] as IList<string>) reject with ResolutionFailed.
    try {
        resolve_virtual(table, ilist_obj_get, i32_arr);
        throw std::runtime_error("accepted int[] as IList<object>");
    } catch (const Failure& failure) {
        require(failure.code == Error::ResolutionFailed, "wrong error for int[] -> IList<object>");
    }
    const auto ilist_str = close_generic("System.Collections.Generic", "IList`1", str);
    const auto ilist_str_get = find_method(table, ilist_str, "get_Item", 1);
    try {
        resolve_virtual(table, ilist_str_get, obj_arr);
        throw std::runtime_error("accepted object[] as IList<string>");
    } catch (const Failure& failure) {
        require(failure.code == Error::ResolutionFailed, "wrong error for object[] -> IList<string>");
    }

    // Unrelated generic interface (IComparable<int>) still rejects as lacking explicit array implementation.
    const auto icomp_i32 = close_generic("System", "IComparable`1", i32);
    const auto icomp_cmp = find_method(table, icomp_i32, "CompareTo", 1);
    try {
        resolve_virtual(table, icomp_cmp, i32_arr);
        throw std::runtime_error("accepted int[] as IComparable<int>");
    } catch (const Failure& failure) {
        require(failure.code == Error::Unsupported, "wrong error for unrelated generic array interface");
    }

    // Metadata budget exhaustion is enforced while scanning System.SZArrayHelper.
    try {
        resolve_virtual(table, irolist_i32_get, i32_arr, 0, 2);
        throw std::runtime_error("SZArrayHelper scan ignored dispatch work limit");
    } catch (const Failure& failure) {
        require(failure.code == Error::LimitExceeded, "wrong error for SZArrayHelper work limit");
    }

    // ldvirtftn on a synthetic SZArray generic interface must fail closed at preparation (zero writes).
    {
        ir::CheckedMethod ldvirt;
        ir::ManagedSite alloc{};
        alloc.op = ir::ManagedOp::NewArray;
        alloc.il_offset = 0;
        alloc.binding.owner = {ir::Kind::Ref, i32_arr};
        alloc.binding.value = {ir::Kind::I32, i32};
        alloc.result = {ir::Kind::Ref, i32_arr};
        ldvirt.sites.push_back(alloc);

        ir::ManagedSite load_fn{};
        load_fn.op = ir::ManagedOp::LoadVirtualFunction;
        load_fn.il_offset = 4;
        load_fn.binding.symbol = irolist_i32_get;
        load_fn.binding.receiver_type = irolist_i32;
        ldvirt.sites.push_back(load_fn);

        ir::ManagedSite make_del{};
        make_del.op = ir::ManagedOp::NewDelegate;
        make_del.il_offset = 8;
        make_del.binding.function = irolist_i32_get;
        make_del.binding.owner = {ir::Kind::Ref, table.core_type("Action")};
        ldvirt.sites.push_back(make_del);

        prepare::DispatchPlan plan;
        prepare::DispatchClosure closure;
        try {
            closure.observe(table, caller, ldvirt, plan);
            throw std::runtime_error("accepted ldvirtftn on SZArrayHelper slot");
        } catch (const Failure& failure) {
            require(failure.code == Error::Unsupported, "wrong rejection for SZArrayHelper ldvirtftn");
        }
    }

    // Cross-call SZArray interface receiver closure and cache invalidation.
    {
        ir::CheckedMethod cross;
        ir::ManagedSite load_static{};
        load_static.op = ir::ManagedOp::LoadStatic;
        load_static.il_offset = 0;
        load_static.binding.value = {ir::Kind::Ref, irolist_obj};
        load_static.result = {ir::Kind::Ref, irolist_obj};
        cross.sites.push_back(load_static);

        ir::ManagedSite call{};
        call.op = ir::ManagedOp::CallVirt;
        call.il_offset = 5;
        call.binding.symbol = irolist_obj_get;
        call.binding.receiver_type = irolist_obj;
        cross.sites.push_back(call);

        const std::set<TypeId> initial{str_arr};
        prepare::DispatchPlan plan;
        prepare::DispatchClosure closure(&initial, caller);
        closure.observe(table, caller, cross, plan);
        closure.finish(plan);
        const auto selected = plan.select(caller, 5, irolist_obj_get, str_arr);
        require(selected.method == cov_get.method && selected.receiver == ReceiverAction::Object,
                "cross-call SZArray interface receiver failed to bind");
        require(plan.supports_receivers(table, {str_arr, i32_arr}),
                "unrelated int[] spuriously invalidated IReadOnlyList<object> plan");
        require(!plan.supports_receivers(table, {str_arr, obj_arr}),
                "new covariant object[] failed to invalidate IReadOnlyList<object> plan");
    }
}

void constrained_readonly_dispatch(const BindingScope& scope) {
    InstantiationTable table(scope);
    const auto core = scope.core_library().value();
    const auto caller = table.entry({0, scope.image(0).resolve_i32("Nova.Tests.KernelCases", "Dispatch", "i32(i32)")});
    const auto core_caller = find_method(table, table.core_type("Array"), "get_Length", 0);
    const auto i32 = table.primitive(0x08);
    const auto i64 = table.primitive(0x0a);
    const auto f64 = table.primitive(0x0d);
    const auto str = table.primitive(0x0e);
    const auto obj = table.primitive(0x1c);
    const auto dec = table.core_type("Decimal");
    const auto guid = table.core_type("Guid");
    const auto day = table.core_type("DayOfWeek");
    const auto ex = table.core_type("Exception");
    const auto atm = table.core_type("ArrayTypeMismatchException");
    const auto ice = table.core_type("InvalidCastException");
    const auto i32_arr = table.szarray(i32);
    const auto i32_jagged = table.szarray(i32_arr);
    const auto ex_arr = table.szarray(ex);
    const auto obj_arr = table.szarray(obj);
    const auto obj_to_string = find_method(table, obj, "ToString", 0);
    const auto obj_equals = find_method(table, obj, "Equals", 1);
    const auto obj_get_type = find_method(table, obj, "GetType", 0);
    const auto get_message = find_method(table, ex, "get_Message", 0);

    const auto close_generic = [&](std::string_view ns, std::string_view name, TypeId arg) {
        const auto proto = table.bind_type_token(core_caller, scope.find_type(core, ns, name).token);
        return table.construct_unary(proto, arg);
    };

    // 1. Constrained value-type BorrowValue (int, long, double, Decimal): singleton closed
    //    target with body.owner == T and flags & 0x40 (confirming DispatchMember, not Fixed).
    for (const auto val : {i32, i64, f64, dec}) {
        const auto icomp = close_generic("System", "IComparable`1", val);
        const auto cmp = find_method(table, icomp, "CompareTo", 1);
        ir::CheckedMethod method{};
        ir::ManagedSite elem{};
        elem.op = ir::ManagedOp::ElementAddress;
        elem.il_offset = 0;
        elem.binding.owner = {ir::Kind::Ref, table.szarray(val)};
        elem.binding.value = {val == dec ? ir::Kind::Value : prepare::simple_element_kind(table.type(val).element), val};
        elem.binding.readonly_element = true;
        elem.result = {ir::Kind::ByRef, val, true};
        method.sites.push_back(elem);

        ir::ManagedSite call{};
        call.op = ir::ManagedOp::CallVirt;
        call.il_offset = 8;
        call.binding.symbol = cmp;
        call.binding.owner = {ir::Kind::Ref, icomp};
        call.binding.constrained_type = val;
        call.binding.readonly_receiver = true;
        method.sites.push_back(call);

        prepare::DispatchPlan plan;
        prepare::DispatchClosure closure;
        closure.observe(table, caller, method, plan);
        closure.finish(plan);
        require(plan.targets().size() == 1, "constrained value BorrowValue produced non-singleton targets");
        const auto target = plan.select(caller, 8, cmp, val);
        const auto& impl = table.method(target.method);
        require(target.receiver == ReceiverAction::BorrowValue && impl.owner == val &&
                (impl.flags & 0x50u) == 0x40u && plan.supports_receivers(table, {atm, ice, str}),
                "constrained value BorrowValue contract mismatch");
    }

    // 2. Constrained value-type Box (DayOfWeek -> Enum::Equals): singleton Box target plus
    //    transitive introduce(DayOfWeek) feeding a subsequent boxed interface dispatch; byref-like Box rejects.
    {
        const auto nongeneric_icomp = table.bind_type_in(table.module_type(core),
            scope.find_type(core, "System", "IComparable").token);
        const auto icomp_obj_cmp = find_method(table, nongeneric_icomp, "CompareTo", 1);

        ir::CheckedMethod method{};
        ir::ManagedSite box_call{};
        box_call.op = ir::ManagedOp::CallVirt;
        box_call.il_offset = 0;
        box_call.binding.symbol = obj_equals;
        box_call.binding.owner = {ir::Kind::Ref, obj};
        box_call.binding.constrained_type = day;
        box_call.binding.readonly_receiver = true;
        method.sites.push_back(box_call);

        ir::ManagedSite followup{};
        followup.op = ir::ManagedOp::CallVirt;
        followup.il_offset = 8;
        followup.binding.symbol = icomp_obj_cmp;
        followup.binding.owner = {ir::Kind::Ref, nongeneric_icomp};
        followup.binding.receiver_type = nongeneric_icomp;
        method.sites.push_back(followup);

        prepare::DispatchPlan plan;
        prepare::DispatchClosure closure;
        closure.observe(table, caller, method, plan);
        closure.finish(plan);
        const auto eq_target = plan.select(caller, 0, obj_equals, day);
        const auto cmp_target = plan.select(caller, 8, icomp_obj_cmp, day);
        require(eq_target.receiver == ReceiverAction::Box &&
                table.method(eq_target.method).owner == table.core_type("Enum") &&
                cmp_target.receiver == ReceiverAction::Object &&
                table.method(cmp_target.method).owner == table.core_type("Enum"),
                "constrained value Box or transitive introduce(DayOfWeek) failed");

        const auto arg_handle = table.core_type("RuntimeArgumentHandle");
        try {
            (void)resolve_virtual(table, obj_to_string, arg_handle, arg_handle);
            throw std::runtime_error("accepted constrained Box on byref-like RuntimeArgumentHandle");
        } catch (const Failure& failure) {
            require(failure.code == Error::BadImage, "wrong error for byref-like constrained Box");
        }
    }

    // 3. Constrained sealed reference (string): unique Dereference even with zero allocations in caller.
    {
        const auto icomp_str = close_generic("System", "IComparable`1", str);
        const auto cmp_str = find_method(table, icomp_str, "CompareTo", 1);
        ir::CheckedMethod method{};
        ir::ManagedSite call{};
        call.op = ir::ManagedOp::CallVirt;
        call.il_offset = 6;
        call.binding.symbol = cmp_str;
        call.binding.owner = {ir::Kind::Ref, icomp_str};
        call.binding.constrained_type = str;
        call.binding.readonly_receiver = true;
        method.sites.push_back(call);

        prepare::DispatchPlan plan;
        prepare::DispatchClosure closure;
        closure.observe(table, caller, method, plan);
        closure.finish(plan);
        require(plan.targets().size() == 1, "sealed string constrained site did not close to singleton");
        const auto target = plan.select(caller, 6, cmp_str, str);
        require(target.receiver == ReceiverAction::Dereference && table.method(target.method).owner == str &&
                plan.supports_receivers(table, {atm, ice, i32}),
                "sealed string constrained Dereference mismatch");
    }

    // 4. Constrained open reference / covariant array (Exception[]): Dereference on all targets +
    //    cross-call supports_receivers() cache invalidation on newly allocated subclasses.
    {
        ir::CheckedMethod method{};
        ir::ManagedSite load_arr{};
        load_arr.op = ir::ManagedOp::LoadStatic;
        load_arr.il_offset = 0;
        load_arr.binding.value = {ir::Kind::Ref, ex_arr};
        load_arr.result = {ir::Kind::Ref, ex_arr};
        method.sites.push_back(load_arr);

        ir::ManagedSite elem{};
        elem.op = ir::ManagedOp::ElementAddress;
        elem.il_offset = 4;
        elem.binding.owner = {ir::Kind::Ref, ex_arr};
        elem.binding.value = {ir::Kind::Ref, ex};
        elem.binding.readonly_element = true;
        elem.result = {ir::Kind::ByRef, ex, true};
        method.sites.push_back(elem);

        ir::ManagedSite call{};
        call.op = ir::ManagedOp::CallVirt;
        call.il_offset = 10;
        call.binding.symbol = get_message;
        call.binding.owner = {ir::Kind::Ref, ex};
        call.binding.constrained_type = ex;
        call.binding.readonly_receiver = true;
        method.sites.push_back(call);

        const std::set<TypeId> first_known{atm};
        prepare::DispatchPlan plan;
        prepare::DispatchClosure closure(&first_known, caller);
        closure.observe(table, caller, method, plan);
        closure.finish(plan);
        const auto atm_target = plan.select(caller, 10, get_message, atm);
        require(atm_target.receiver == ReceiverAction::Dereference &&
                plan.supports_receivers(table, {atm, i32_arr}) &&
                !plan.supports_receivers(table, {atm, ice}),
                "open reference constrained Exception[] supports_receivers invalidation failed");

        const std::set<TypeId> both_known{atm, ice};
        prepare::DispatchPlan rebuilt;
        prepare::DispatchClosure closure2(&both_known, caller);
        closure2.observe(table, caller, method, rebuilt);
        closure2.finish(rebuilt);
        require(rebuilt.select(caller, 10, get_message, atm).receiver == ReceiverAction::Dereference &&
                rebuilt.select(caller, 10, get_message, ice).receiver == ReceiverAction::Dereference &&
                rebuilt.supports_receivers(table, {atm, ice}),
                "rebuilt open reference constrained Exception[] lost Dereference targets");
    }

    // 5. Constrained object[] holding references + boxed value types: strictly Dereference or Unbox,
    //    and a newly boxed Int64 in a later call invalidates supports_receivers().
    {
        ir::CheckedMethod method{};
        ir::ManagedSite load_arr{};
        load_arr.op = ir::ManagedOp::LoadStatic;
        load_arr.il_offset = 0;
        load_arr.binding.value = {ir::Kind::Ref, obj_arr};
        load_arr.result = {ir::Kind::Ref, obj_arr};
        method.sites.push_back(load_arr);

        ir::ManagedSite elem{};
        elem.op = ir::ManagedOp::ElementAddress;
        elem.il_offset = 4;
        elem.binding.owner = {ir::Kind::Ref, obj_arr};
        elem.binding.value = {ir::Kind::Ref, obj};
        elem.binding.readonly_element = true;
        elem.result = {ir::Kind::ByRef, obj, true};
        method.sites.push_back(elem);

        ir::ManagedSite call{};
        call.op = ir::ManagedOp::CallVirt;
        call.il_offset = 10;
        call.binding.symbol = obj_to_string;
        call.binding.owner = {ir::Kind::Ref, obj};
        call.binding.constrained_type = obj;
        call.binding.readonly_receiver = true;
        method.sites.push_back(call);

        const std::set<TypeId> initial{str, i32, day};
        prepare::DispatchPlan plan;
        prepare::DispatchClosure closure(&initial, caller);
        closure.observe(table, caller, method, plan);
        closure.finish(plan);
        require(plan.select(caller, 10, obj_to_string, str).receiver == ReceiverAction::Dereference &&
                plan.select(caller, 10, obj_to_string, i32).receiver == ReceiverAction::Unbox &&
                plan.select(caller, 10, obj_to_string, day).receiver == ReceiverAction::Dereference,
                "constrained object[] mixed ref/boxed receiver actions mismatch");
        for (const auto& entry : plan.targets()) {
            const auto action = entry.second.receiver;
            require(action == ReceiverAction::Dereference || action == ReceiverAction::Unbox,
                    "constrained object[] admitted non-Dereference/Unbox action");
        }
        require(!plan.supports_receivers(table, {str, i32, day, i64}),
                "newly boxed Int64 failed to invalidate constrained object[] plan");
    }

    // 6. Constrained SZArrayHelper dispatch (int[][] -> IReadOnlyCollection<int>::get_Count): Dereference.
    {
        const auto irocoll_i32 = close_generic("System.Collections.Generic", "IReadOnlyCollection`1", i32);
        const auto get_count = find_method(table, irocoll_i32, "get_Count", 0);

        ir::CheckedMethod method{};
        ir::ManagedSite alloc{};
        alloc.op = ir::ManagedOp::NewArray;
        alloc.il_offset = 0;
        alloc.binding.owner = {ir::Kind::Ref, i32_arr};
        alloc.binding.value = {ir::Kind::I32, i32};
        alloc.result = {ir::Kind::Ref, i32_arr};
        method.sites.push_back(alloc);

        ir::ManagedSite elem{};
        elem.op = ir::ManagedOp::ElementAddress;
        elem.il_offset = 4;
        elem.binding.owner = {ir::Kind::Ref, i32_jagged};
        elem.binding.value = {ir::Kind::Ref, i32_arr};
        elem.binding.readonly_element = true;
        elem.result = {ir::Kind::ByRef, i32_arr, true};
        method.sites.push_back(elem);

        ir::ManagedSite call{};
        call.op = ir::ManagedOp::CallVirt;
        call.il_offset = 10;
        call.binding.symbol = get_count;
        call.binding.owner = {ir::Kind::Ref, irocoll_i32};
        call.binding.constrained_type = i32_arr;
        call.binding.readonly_receiver = true;
        method.sites.push_back(call);

        prepare::DispatchPlan plan;
        prepare::DispatchClosure closure;
        closure.observe(table, caller, method, plan);
        closure.finish(plan);
        const auto target = plan.select(caller, 10, get_count, i32_arr);
        require(target.receiver == ReceiverAction::Dereference &&
                is_szarray_helper_dispatch(table, get_count, target.method),
                "constrained SZArrayHelper readonly dispatch failed");
    }

    // 7. End-to-end CoreLib Group C plan_host/plan_managed + interp::encode + compile_calls across
    //    0x0600A28C (int, long, double) and 0x0600A2CB (double), plus Guid::Equals fail-closed
    //    and 5 CallPlan tamper controls.
    {
        const auto wrap_for_compile = [&](prepare::CallPlan plan) {
            ir::CheckedMethod entry_code{};
            entry_code.argument_count = 1;
            entry_code.slot_count = 1;
            entry_code.returns_value = true;
            entry_code.blocks = {{0, 1, 0}};
            entry_code.instructions = {{ir::Op::Ret, 0, 0, 0, 0}};
            const auto entry_def = table.method(caller).definition;
            const auto entry_owner = table.method(caller).owner;
            const auto entry_module = table.module_type(entry_def.image);
            plan.entry = caller;
            plan.methods.push_back({caller, entry_owner, entry_def, std::move(entry_code)});
            const auto ensure_type = [&](TypeId id, TypeId mod) {
                for (const auto& t : plan.types) {
                    if (t.id == id) return;
                }
                const auto def = table.type(id).definition;
                const bool bfi = mod != 0 &&
                    (scope.image(def.image).tables().column(def.token, 0) & 0x100000u) != 0;
                plan.types.push_back({id, mod, table.initializer(id), bfi});
            };
            ensure_type(entry_module, 0);
            ensure_type(entry_owner, entry_owner == entry_module ? 0 : entry_module);
            return plan;
        };

        const auto check_corelib_ro_site = [&](TypeId owner_type, std::uint32_t method_token,
                                               std::uint32_t expected_il, TypeId expected_constraint,
                                               ReceiverAction expected_action) {
            const auto entry_id = table.declared_method(owner_type, method_token);
            const auto plan = prepare::plan_managed(table, entry_id);
            const ir::ManagedSite* matched_site = nullptr;
            for (const auto& planned : plan.methods) {
                if (planned.id != entry_id) continue;
                (void)interp::encode(planned.checked);
                for (const auto& site : planned.checked.sites) {
                    if (site.op == ir::ManagedOp::CallVirt && site.il_offset == expected_il) {
                        matched_site = &site;
                        break;
                    }
                }
            }
            require(matched_site != nullptr &&
                    matched_site->binding.constrained_type == expected_constraint &&
                    matched_site->binding.readonly_receiver,
                    "CoreLib Group C site missing constrained readonly_receiver flag");
            const auto dispatch = plan.dispatch.select(entry_id, expected_il,
                                                       matched_site->binding.symbol, expected_constraint);
            require(dispatch.receiver == expected_action &&
                    (expected_action != ReceiverAction::BorrowValue ||
                     table.method(dispatch.method).owner == expected_constraint),
                    "CoreLib Group C dispatch target action or owner mismatch");
            auto compilable = wrap_for_compile(plan);
            vm::StaticState state;
            (void)runtime::compile_calls(compilable, state);
            return compilable;
        };

        const auto bs_i32_plan = check_corelib_ro_site(
            close_generic("System.Collections.Generic", "GenericArraySortHelper`1", i32),
            0x0600a28cu, 0x39u, i32, ReceiverAction::BorrowValue);
        (void)check_corelib_ro_site(
            close_generic("System.Collections.Generic", "GenericArraySortHelper`1", i64),
            0x0600a28cu, 0x39u, i64, ReceiverAction::BorrowValue);
        (void)check_corelib_ro_site(
            close_generic("System.Collections.Generic", "GenericArraySortHelper`1", f64),
            0x0600a28cu, 0x39u, f64, ReceiverAction::BorrowValue);
        (void)check_corelib_ro_site(
            close_generic("System.Collections.Generic", "GenericEqualityComparer`1", f64),
            0x0600a2cbu, 0x47u, f64, ReceiverAction::BorrowValue);

        // Guid::Equals uses SIMD inside WriteAnalysis -> must fail closed at Stage 8 (BadImage).
        const auto eq_guid = close_generic("System.Collections.Generic", "GenericEqualityComparer`1", guid);
        const auto eq_guid_idx = table.declared_method(eq_guid, 0x0600a2cbu);
        try {
            (void)prepare::plan_managed(table, eq_guid_idx);
            throw std::runtime_error("Guid::Equals SIMD unexpectedly gained readonly receiver proof");
        } catch (const Failure& failure) {
            require(failure.code == Error::BadImage && failure.token == 0x0600a2cbu &&
                    failure.il_offset == 0x47u,
                    "wrong fail-closed diagnostic for Guid::Equals constrained readonly");
        }

        // Forged CallPlan / CheckedMethod tamper controls against interp::encode & runtime::compile_calls.
        const auto find_site = [](prepare::CallPlan& p) -> std::pair<ir::CheckedMethod*, ir::ManagedSite*> {
            for (auto& m : p.methods) {
                if (m.definition.token != 0x0600a28cu) continue;
                for (auto& s : m.checked.sites) {
                    if (s.op == ir::ManagedOp::CallVirt && s.il_offset == 0x39u) {
                        return {&m.checked, &s};
                    }
                }
            }
            throw std::runtime_error("missing IL_0039 site in cloned BinarySearch plan");
        };

        // Tamper A: readonly_receiver = true on unconstrained CallVirt (constrained_type = 0).
        {
            auto tampered = bs_i32_plan;
            auto [checked, site] = find_site(tampered);
            site->binding.constrained_type = 0;
            bool rejected = false;
            try {
                (void)interp::encode(*checked);
            } catch (const Failure& f) {
                rejected = f.code == Error::InternalError;
            }
            require(rejected, "interp::encode accepted unconstrained CallVirt with readonly_receiver");
            rejected = false;
            try {
                vm::StaticState state;
                (void)runtime::compile_calls(tampered, state);
            } catch (const Failure&) {
                rejected = true;
            }
            require(rejected, "compile_calls accepted unconstrained CallVirt with readonly_receiver");
        }

        // Tamper B: readonly_receiver = false while receiver root still carries readonly_byref = true.
        {
            auto tampered = bs_i32_plan;
            auto [checked, site] = find_site(tampered);
            site->binding.readonly_receiver = false;
            bool rejected = false;
            try {
                (void)interp::encode(*checked);
            } catch (const Failure& f) {
                rejected = f.code == Error::InternalError;
            }
            require(rejected, "interp::encode accepted readonly receiver root without readonly_receiver");
        }

        // Tamper C: non-virtual symbol (Object::GetType, !(flags & 0x40)) on constrained readonly CallVirt.
        {
            auto tampered = bs_i32_plan;
            auto [checked, site] = find_site(tampered);
            (void)checked;
            site->binding.symbol = obj_get_type;
            bool rejected = false;
            try {
                vm::StaticState state;
                (void)runtime::compile_calls(tampered, state);
            } catch (const Failure& f) {
                rejected = f.code == Error::Unsupported;
            }
            require(rejected, "compile_calls accepted non-virtual constrained readonly CallVirt");
        }

        // Tamper D: empty DispatchPlan (0 targets) for constrained readonly CallVirt.
        {
            auto tampered = bs_i32_plan;
            tampered.dispatch = prepare::DispatchPlan{};
            bool rejected = false;
            try {
                vm::StaticState state;
                (void)runtime::compile_calls(tampered, state);
            } catch (const Failure& f) {
                rejected = f.code == Error::Unsupported;
            }
            require(rejected, "compile_calls accepted 0-target DispatchPlan for constrained readonly CallVirt");
        }

        // Tamper E: disallowed flag (function != 0) on constrained readonly CallVirt.
        {
            auto tampered = bs_i32_plan;
            auto [checked, site] = find_site(tampered);
            site->binding.function = 1;
            bool rejected = false;
            try {
                (void)interp::encode(*checked);
            } catch (const Failure& f) {
                rejected = f.code == Error::InternalError;
            }
            require(rejected, "interp::encode accepted function != 0 on constrained readonly CallVirt");
            rejected = false;
            try {
                vm::StaticState state;
                (void)runtime::compile_calls(tampered, state);
            } catch (const Failure&) {
                rejected = true;
            }
            require(rejected, "compile_calls accepted function != 0 on constrained readonly CallVirt");
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 5, "expected KernelCases.dll, CoreLib, System.Runtime and System.Collections");
        const metadata::CliImage user(view(read_file(argv[1])));
        const loader::FrameworkInput core(view(read_file(argv[2])), "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput runtime(view(read_file(argv[3])), "win-x64", loader::FrameworkRole::Runtime);
        const loader::FrameworkInput collections(view(read_file(argv[4])), "win-x64", loader::FrameworkRole::Collections);
        const BindingScope scope({&user, &core.image(), &runtime.image(), &collections.image()},
                                 {&core, &runtime, &collections});
        exercise(scope);
        factory_binding(scope);
        cross_call_receivers(scope);
        variant_and_constrained(scope);
        runtime_type_and_array_allocation(scope);
        szarray_generic_interfaces(scope);
        constrained_readonly_dispatch(scope);
        std::puts("Framework dispatch binding OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "framework dispatch failed at image %u %08x IL_%04x: %s\n", failure.image_index,
                     failure.token, failure.il_offset, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
