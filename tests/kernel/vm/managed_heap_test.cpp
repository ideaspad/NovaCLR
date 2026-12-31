#include "vm/managed_heap.h"

#include "loader/framework_input.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

namespace {

using namespace novaclr;
using loader::FrameworkInput;
using loader::FrameworkRole;
using metadata::CliImage;
using vm::ManagedAccess;

void check(bool ok, const char* reason) {
    if (!ok) {
        throw reason;
    }
}

template<class Action>
void reject(Error expected, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return;
        }
        throw;
    }
    throw "Expected a rejection";
}

class Input {
public:
    explicit Input(const char* path) {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const auto length = file.tellg();
        check(length > 0 && length <= UINT32_MAX, "Invalid file length");
        bytes_.resize(static_cast<std::size_t>(length));
        file.seekg(0);
        file.read(reinterpret_cast<char*>(bytes_.data()), length);
        check(file.good(), "Read failed");
    }
    Bytes bytes() const {
        return {bytes_.data(), static_cast<std::uint32_t>(bytes_.size())};
    }
private:
    std::vector<std::uint8_t> bytes_;
};

// Only fixture assertions read these offsets. The VM receives ordinary TypeIds.
std::uint32_t operand(Bytes il, std::uint32_t offset, std::uint8_t opcode) {
    check(offset < il.size && il.size - offset >= 5 && il.data[offset] == opcode, "Fixture IL changed");
    std::uint32_t result;
    std::memcpy(&result, il.data + offset + 1, sizeof(result));
    return result;
}

void verify_string_construction(vm::ManagedHeap& heap, vm::StaticState& statics,
                                vm::ManagedValues& values) {
    const std::uint8_t bytes[] = {0x41, 0, 0, 0, 0xfe, 0xff, 0x42, 0, 0, 0xd8};
    auto& storage = heap.heap();
    auto& types = heap.instances();
    const auto string_type = types.primitive(0x0e);
    const auto array = types.szarray(string_type);
    reject(Error::BadArgument, [&] { heap.begin_string(0); });
    reject(Error::LimitExceeded, [&] { heap.begin_string(UINT32_MAX); });
    const auto pending = heap.begin_string(5);
    values.set_reference(1, pending);
    const auto holder = heap.allocate(array, 1);
    values.set_reference(2, holder);
    const auto slot = ManagedAccess::elements(storage, holder, 0, 1);
    check(storage.building_string(pending) && !storage.building_string(holder) &&
          storage.string_length(pending) == 5 && heap.type_id(pending) == string_type,
          "Constructor identity");
    reject(Error::Unsupported, [&] { slot.store_reference(pending); });
    check(slot.load_reference() == gc::ObjectRef{}, "Published incomplete string");
    reject(Error::Unsupported, [&] { storage.write_bytes(pending, 4, bytes, 2); });
    reject(Error::Unsupported, [&] { storage.write_string_bytes(pending, 4, bytes, 2); });
    reject(Error::Unsupported, [&] { heap.finish_string(pending); });
    storage.begin_string_write(pending);
    reject(Error::Unsupported, [&] { storage.begin_string_write(pending); });
    reject(Error::BadArgument, [&] { storage.write_string_bytes(pending, 3, bytes, 2); });
    reject(Error::BadArgument, [&] { storage.write_string_bytes(pending, 13, bytes, 2); });
    reject(Error::BadArgument, [&] { storage.write_string_bytes(pending, 4, bytes, UINT32_MAX); });
    reject(Error::BadArgument, [&] { storage.write_string_bytes(pending, 4, nullptr, 1); });
    // Count unique byte positions. An omitted zero must still prevent freeze.
    storage.write_string_bytes(pending, 8, bytes + 4, 6);
    storage.write_string_bytes(pending, 9, bytes + 5, 5);
    storage.write_string_bytes(pending, 4, bytes, 3);
    reject(Error::Unsupported, [&] { heap.finish_string(pending); });
    check(heap.collect(statics, values).objects_marked == 2 && storage.building_string(pending),
          "Construction lost at a managed stop");
    storage.write_string_bytes(pending, 7, bytes + 3, 1);
    reject(Error::InternalError, [&] {
        storage.collect_from([&](auto) { heap.finish_string(pending); });
    });
    heap.finish_string(pending);
    reject(Error::Unsupported, [&] { heap.finish_string(pending); });
    reject(Error::Unsupported, [&] { storage.begin_string_write(pending); });
    reject(Error::Unsupported, [&] { storage.write_string_bytes(pending, 4, bytes, 1); });
    reject(Error::Unsupported, [&] { storage.write_bytes(pending, 4, bytes, 2); });
    const auto raw = storage.data(pending);
    check(!storage.building_string(pending) && raw.size == 16 && raw.data[0] == 5 &&
          !std::memcmp(raw.data + 4, bytes, 10) && !raw.data[14] && !raw.data[15],
          "Mutable prefix, payload or terminator");
    slot.store_reference(pending);
    values.clear(1);
    check(heap.collect(statics, values).objects_marked == 2 && slot.load_reference() == pending,
          "Published string lost");
    values.clear(2);
    const auto abandoned = heap.begin_string(1);
    storage.begin_string_write(abandoned);
    check(heap.collect(statics, values).objects_freed == 3, "Construction state leaked an owner");
    reject(Error::StaleHandle, [&] { storage.write_string_bytes(abandoned, 4, bytes, 1); });

    vm::ManagedHeap small(types, heap.layouts(), 32, 1);
    const auto disposable = small.begin_string(5);
    check(!small.string_pressure(0) && !small.string_pressure(6) && small.string_pressure(5),
          "Dynamic string pressure");
    reject(Error::LimitExceeded, [&] { small.begin_string(5); });
    check(small.heap().alive(disposable) && small.heap().collect(nullptr, 0).objects_freed == 1,
          "Allocation caused an unpublished collection");
    const auto fresh = small.begin_string(5);
    reject(Error::StaleHandle, [&] { small.heap().begin_string_write(disposable); });
    check(fresh != disposable && small.heap().live_bytes() == 32, "Stale construction reused");
}

void verify(const CliImage& cases, const types::BindingScope& scope) {
    types::InstantiationTable instances(scope);
    types::LayoutTable layouts(instances);
    vm::ManagedHeap objects(instances, layouts);
    auto& heap = objects.heap();
    const auto token = cases.resolve_i32("Nova.Tests.KernelCases", "Interior", "i32(i32)");
    const auto il = cases.body(token).il;
    const auto method = instances.entry({0, token});
    const auto cell = instances.bind_type(method, operand(il, 1, 0x8d));
    const auto value = instances.bind_field(method, operand(il, 0x19, 0x7d));
    const auto node = instances.field(value).value;
    const auto id = instances.bind_field(method, operand(il, 0x14, 0x7d));
    const auto reader = instances.bind_method(method, operand(il, 0x29, 0x28));
    const auto array = instances.szarray(cell);
    const auto value_offset = layouts.field_offset(value);
    const auto id_offset = layouts.field_offset(id);
    check(value_offset == 0 && id_offset == 0 && instances.field(id).owner == node, "Field layout");
    check(instances.field(value).owner == cell && objects.descriptor(array).layout.size_bytes() == 8,
          "Generic field binding");

    vm::StaticState statics;
    vm::CallStack stack(8, 32);
    vm::ManagedValues values(stack, heap);
    const vm::Slot argument = 37;
    stack.enter({method, token, 5, 1}, &argument, 1);
    values.push();
    const auto storage = objects.allocate(array, 2);
    values.set_reference(1, storage);
    auto field = ManagedAccess::elements(heap, storage, 1, 1).slice(value_offset, 8);
    values.set_address(2, field);
    values.clear(1);
    check(objects.collect(statics, values).objects_marked == 1, "Uninitialized interior slot lost its owner");
    const auto child = objects.allocate(node);
    values.set_reference(3, child);
    ManagedAccess::payload(heap, child).slice(id_offset, 4).store_bits(argument);
    values.address(2).store_reference(child);
    values.clear(3);
    check(objects.type_id(storage) == array && objects.type_id(child) == node, "Lost exact type");
    const auto garbage = objects.allocate(node);
    values.set_bits(4, garbage.address);
    stack.call({reader, instances.method(reader).definition.token, 2, 1}, 2, 1, 0);
    values.enter(2, 1);
    values.clear_at(0, 2);
    // All direct references and the caller's byref are dead. The only root
    // remaining is the callee's interior owner, not its current field value.
    const auto live = objects.collect(statics, values);
    check(live.roots == 1 && live.objects_marked == 2 && live.references_scanned == 2 &&
          live.objects_freed == 1 && !heap.alive(garbage), "Incorrect cross-frame root set");
    const auto reached = values.address(0).load_reference();
    check(reached == child && ManagedAccess::payload(heap, reached).slice(id_offset, 4).load_bits() == 37,
          "Lost nested reference");
    const auto replacement = objects.allocate(node);
    field.store_reference(replacement);
    check(objects.collect(statics, values).objects_freed == 1 && !heap.alive(child) &&
          values.address(0).load_reference() == replacement, "Alias replacement retained an old target");
    values.set_bits(1, 37);
    values.returned(1, 0);
    stack.ret(1);
    const auto dead = objects.collect(statics, values);
    check(dead.roots == 0 && dead.objects_freed == 2 && heap.live_bytes() == 0, "Owner outlived return");
    reject(Error::StaleHandle, [&] { field.load_reference(); });

    // An inline value, a static and an EH/service temporary are independent
    // roots. Removing any one source must not change the other two.
    const auto embedded = objects.allocate(node);
    const auto permanent = objects.allocate(node);
    const auto extra = objects.allocate(node);
    values.set_value(1, layouts.storage(cell));
    values.local(1, layouts.storage(cell)).slice(value_offset, 8).store_reference(embedded);
    statics.prepare_type(node, 0, 0, false);
    statics.prepare_reference(1, node);
    check(statics.begin(node, vm::StaticTrigger::Field).method == 0, "Synthetic static trigger");
    statics.store_reference(node, 1, permanent);
    const auto all = objects.collect(statics, values, &extra, 1);
    check(all.roots == 3 && all.objects_marked == 3, "Root source omitted");
    const gc::ObjectRef stale{extra.address, child.generation};
    reject(Error::InternalError, [&] { objects.collect(statics, values, &stale, 1); });
    check(heap.live_objects() == 3, "Swept on invalid extra root");
    check(objects.collect(statics, values).objects_freed == 1 && !heap.alive(extra), "Extra root leak");
    values.clear(1);
    check(objects.collect(statics, values).objects_freed == 1 && !heap.alive(embedded), "Inline root leak");
    statics.store_reference(node, 1, {});
    check(objects.collect(statics, values).objects_freed == 1 && !heap.alive(permanent), "Static root leak");

    const auto i4 = instances.primitive(8);
    const auto u4 = instances.primitive(9);
    const auto boxed_i4 = objects.allocate(i4);
    const auto boxed_u4 = objects.allocate(u4);
    check(objects.type_id(boxed_i4) == i4 && objects.type_id(boxed_u4) == u4 &&
          &heap.type(boxed_i4) != &heap.type(boxed_u4), "Equal-width nominal identities collapsed");
    reject(Error::Unsupported, [&] { objects.allocate(instances.byref(node)); });
    types::InstantiationTable other(scope);
    reject(Error::BadArgument, [&] { vm::ManagedHeap wrong(other, layouts); });
    vm::ManagedHeap isolated(instances, layouts);
    reject(Error::InternalError, [&] { isolated.collect(statics, values); });
    reject(Error::InternalError, [&] {
        heap.collect_from([&](auto visit) {
            visit(boxed_i4);
            heap.collect(nullptr, 0);
        });
    });
    check(objects.collect(statics, values).objects_freed == 2, "Failed trace retained mark bits");
    // A pressure check must not intern strings, nor repeatedly collect for a
    // hit in a full pool. Exercise both the empty sentinel and real #US data.
    for (const auto source : {0u, 1u}) {
        const auto literal_token = source ? 0x70000001u : 0u;
        vm::ManagedHeap pool(instances, layouts, 1u << 20, 1);
        check(!pool.literal_pressure(source, literal_token), "Pressure on empty heap");
        const auto disposable = pool.allocate(node);
        check(pool.literal_pressure(source, literal_token) && pool.heap().alive(disposable),
              "Pool prediction altered heap");
        vm::CallStack inactive(1, 1);
        vm::ManagedValues stopped(inactive, pool.heap());
        check(pool.collect(statics, stopped).objects_freed == 1, "Pool pressure reclamation");
        const auto interned_string = source ? pool.literal(source, literal_token) : pool.empty_string();
        check(pool.heap().should_collect() && !pool.literal_pressure(source, literal_token),
              "Repeated pool hit suggested a redundant collection");
        check(pool.collect(statics, stopped).objects_freed == 0 && pool.heap().alive(interned_string),
              "Interned literal not rooted");
    }
    const auto string_type = instances.primitive(0x0e);
    verify_string_construction(objects, statics, values);
    const std::uint8_t units[] = {0x41, 0x00, 0x00, 0x00, 0x34, 0x12};
    reject(Error::Unsupported, [&] { objects.allocate(string_type); });
    reject(Error::BadArgument, [&] { objects.allocate_string(string_type, {units, 5}); });
    reject(Error::BadArgument, [&] { objects.allocate_string(string_type, {nullptr, 6}); });
    const auto text = objects.allocate_string(string_type, {units, 6});
    check(heap.live_bytes() == 32 && heap.string_length(text) == 3, "String block or length");
    const auto raw = heap.data(text);
    check(raw.size == 12 && raw.data[0] == 3 && std::memcmp(raw.data + 4, units, 6) == 0 &&
          !raw.data[10] && !raw.data[11], "String prefix, embedded zero or trailing zero");
    reject(Error::Unsupported, [&] { heap.write_bytes(text, 4, units, 2); });
    reject(Error::BadArgument, [&] { heap.length(text); });
    reject(Error::Unsupported, [&] { heap.begin_string_write(text); });
    // Start with no roots. Every kind below first becomes visible at the
    // final stop. The string pool, static slot and borrowed array must not
    // depend on a stale snapshot captured before the mutator resumed.
    heap.prepare_incremental(4096);
    const auto start = objects.collect(statics, values, nullptr, 0, gc::CollectionPhase::Begin);
    check(start.roots == 0 && heap.mark_slice(1), "Expected empty initial mark");
    const auto late_array = objects.allocate(array, 2);
    const auto late_node = objects.allocate(node);
    values.set_address(1, ManagedAccess::elements(heap, late_array, 1, 1).slice(value_offset, 8));
    values.address(1).store_reference(late_node);
    values.set_reference(2, objects.allocate(node));
    values.set_value(3, layouts.storage(cell));
    values.local(3, layouts.storage(cell)).slice(value_offset, 8).store_reference(objects.allocate(node));
    statics.store_reference(node, 1, objects.allocate(node));
    const auto service = objects.allocate(node);
    const auto empty = objects.empty_string();
    const auto finish = objects.collect(statics, values, &service, 1, gc::CollectionPhase::Finish);
    check(!finish.fell_back && finish.roots == 6 && finish.objects_marked == 7 &&
          finish.objects_freed == 1 && !heap.alive(text), "Final root enumeration missed a late root");
    check(values.address(1).load_reference() == late_node && heap.alive(late_node), "Late interior root");
    values.clear(1);
    values.clear(2);
    values.clear(3);
    statics.store_reference(node, 1, {});
    check(heap.string_length(empty) == 0 && heap.data(empty).size == 6, "Empty string");
    const auto interned = objects.collect(statics, values);
    check(interned.objects_freed == 6 && interned.roots == 1 && interned.references_scanned == 0 &&
          !heap.alive(text) && heap.alive(empty) && empty == objects.empty_string(), "Pool root or leaked text");
    values.discard();
    stack.discard();
    check(!stack.at_stop(method, 0, unknown_offset), "Empty stack reported active stop");

    // Verify CallStack::at_stop, ManagedHeap scoped weak/dependent handles,
    // and known_receivers tracking.
    {
        vm::CallStack probe_stack(2, 8);
        auto& frame = probe_stack.enter({method, token, 4, 1}, &argument, 1);
        frame.pc = 3;
        frame.il_offset = 12;
        check(probe_stack.at_stop(method, 3, 12), "at_stop missed exact frame position");
        check(!probe_stack.at_stop(method + 1, 3, 12) && !probe_stack.at_stop(method, 4, 12) &&
              !probe_stack.at_stop(method, 3, 13), "at_stop accepted mismatched frame position");
        probe_stack.discard();
    }
    {
        vm::ManagedHeap weak_heap(instances, layouts);
        vm::ManagedHeap foreign_heap(instances, layouts);
        vm::CallStack ws(2, 8);
        vm::ManagedValues wv(ws, weak_heap.heap());
        ws.enter({method, token, 4, 0}, nullptr, 0);
        wv.push();

        // known_receivers tracks ordinary allocations and skips track_receiver=false.
        const auto tracked_array = instances.szarray(instances.primitive(8));
        const auto untracked_array = instances.szarray(instances.primitive(9));
        (void)weak_heap.allocate(tracked_array, 1, true);
        (void)weak_heap.allocate(untracked_array, 1, false);
        check(weak_heap.known_receivers().count(tracked_array) == 1 &&
              weak_heap.known_receivers().count(untracked_array) == 0,
              "known_receivers tracking mismatch");

        const auto a = weak_heap.allocate(node);
        const auto b = weak_heap.allocate(node);
        const auto c = weak_heap.allocate(node);
        const auto foreign = foreign_heap.allocate(node);
        wv.set_reference(0, a);

        const auto h_short = weak_heap.make_weak(gc::WeakKind::Short, a);
        const auto h_long = weak_heap.make_weak(gc::WeakKind::TrackResurrection, a);
        // Reverse-registered dependent chain: B -> C registered before A -> B.
        const auto h_bc = weak_heap.make_weak(gc::WeakKind::Dependent, b, c);
        const auto h_ab = weak_heap.make_weak(gc::WeakKind::Dependent, a, b);
        check(weak_heap.weak_kind(h_short) == gc::WeakKind::Short &&
              weak_heap.weak_kind(h_long) == gc::WeakKind::TrackResurrection &&
              weak_heap.weak_kind(h_bc) == gc::WeakKind::Dependent,
              "ManagedHeap weak_kind mismatch");

        // Foreign object, unfinished string, and bad null generation rejected.
        reject(Error::StaleHandle, [&] { (void)weak_heap.make_weak(gc::WeakKind::Short, foreign); });
        reject(Error::StaleHandle, [&] { (void)weak_heap.make_weak(gc::WeakKind::Short, {0, 1}); });
        const auto unfinished = weak_heap.begin_string(2);
        reject(Error::Unsupported, [&] { (void)weak_heap.make_weak(gc::WeakKind::Short, unfinished); });
        reject(Error::Unsupported, [&] { weak_heap.set_dependent_value(h_ab, unfinished); });
        reject(Error::InternalError, [&] {
            weak_heap.collect_from([&](auto) { (void)weak_heap.weak_targets(h_short); },
                                   gc::CollectionPhase::Full);
        });

        // A keeps B and C alive via the reverse-registered dependent chain.
        const auto live_chain = weak_heap.collect(statics, wv);
        check(live_chain.objects_marked == 3 &&
              weak_heap.weak_targets(h_short, gc::WeakKind::Short).primary == a &&
              weak_heap.weak_targets(h_ab, gc::WeakKind::Dependent).secondary == b &&
              weak_heap.weak_targets(h_bc, gc::WeakKind::Dependent).secondary == c,
              "ManagedHeap dependent chain lost target");

        // set_weak_target and compare_exchange_weak_target (kind-checked and kind-agnostic).
        weak_heap.set_weak_target(h_short, b);
        check(weak_heap.weak_targets(h_short).primary == b, "set_weak_target failed");
        check(weak_heap.compare_exchange_weak_target(h_short, a, b) == b &&
              weak_heap.weak_targets(h_short).primary == a,
              "compare_exchange_weak_target (kind-agnostic) failed");
        check(weak_heap.compare_exchange_weak_target(h_short, gc::WeakKind::Short, {}, b) == a &&
              weak_heap.weak_targets(h_short).primary == a,
              "compare_exchange_weak_target mismatched comparand updated target");
        reject(Error::BadArgument, [&] { weak_heap.set_weak_target(h_ab, a); });
        reject(Error::StaleHandle, [&] { weak_heap.set_weak_target(h_short, foreign); });

        // Retarget and clear dependent handle.
        const auto d = weak_heap.allocate(node);
        weak_heap.set_dependent_value(h_bc, d);
        check(weak_heap.weak_targets(h_bc, gc::WeakKind::Dependent).secondary == d,
              "set_dependent_value failed");
        check(weak_heap.collect(statics, wv).objects_marked == 3 &&
              !weak_heap.heap().alive(c) && weak_heap.heap().alive(d),
              "Retargeted dependent did not release old secondary");
        weak_heap.clear_dependent_target(h_bc);
        check(weak_heap.weak_targets(h_bc).primary == gc::ObjectRef{} &&
              weak_heap.weak_targets(h_bc).secondary == gc::ObjectRef{},
              "clear_dependent_target did not clear pair");
        check(weak_heap.collect(statics, wv).objects_marked == 2 && !weak_heap.heap().alive(d),
              "Cleared dependent leaked secondary");

        // Drop A -> A and B collected, all weak/dependent handles cleared.
        wv.clear(0);
        check(weak_heap.collect(statics, wv).objects_freed == 2 &&
              weak_heap.weak_targets(h_short).primary == gc::ObjectRef{} &&
              weak_heap.weak_targets(h_long).primary == gc::ObjectRef{} &&
              weak_heap.weak_targets(h_ab).primary == gc::ObjectRef{},
              "Unrooted weak/dependent graph leaked");
        weak_heap.release_weak(h_short, gc::WeakKind::Short);
        weak_heap.release_weak(h_long);
        weak_heap.release_weak(h_ab, gc::WeakKind::Dependent);
        weak_heap.release_weak(h_bc);
        reject(Error::StaleHandle, [&] { (void)weak_heap.weak_targets(h_short); });

        // Opaque low-tag-preserving lifetime handles (DependentHandle + GCHandle)
        // and opt-in framework finalizer boundary checks.
        const auto dep_a = weak_heap.allocate(node);
        const auto dep_b = weak_heap.allocate(node);
        const auto dep_c = weak_heap.allocate(node);
        const auto norm_obj = weak_heap.allocate(node);
        const auto weak_obj = weak_heap.allocate(node);
        wv.set_reference(0, dep_a);

        // Pinned and out-of-range GCHandleType always rejected.
        reject(Error::Unsupported, [&] { (void)weak_heap.alloc_gc_handle(norm_obj, vm::GcHandleKind::Pinned); });
        reject(Error::BadArgument, [&] {
            (void)weak_heap.alloc_gc_handle(norm_obj, static_cast<vm::GcHandleKind>(4));
        });
        reject(Error::BadArgument, [&] {
            (void)weak_heap.alloc_gc_handle(norm_obj, static_cast<vm::GcHandleKind>(-1));
        });
        const auto unfinished2 = weak_heap.begin_string(2);
        reject(Error::Unsupported, [&] { (void)weak_heap.alloc_gc_handle(unfinished2, vm::GcHandleKind::Normal); });
        reject(Error::Unsupported, [&] { (void)weak_heap.alloc_dependent_handle(dep_a, unfinished2); });

        const auto dh_bc = weak_heap.alloc_dependent_handle(dep_b, dep_c);
        const auto dh_ab = weak_heap.alloc_dependent_handle(dep_a, dep_b);
        const auto gh_weak = weak_heap.alloc_gc_handle(weak_obj, vm::GcHandleKind::Weak);
        const auto gh_long = weak_heap.alloc_gc_handle(dep_a, vm::GcHandleKind::WeakTrackResurrection);
        const auto gh_norm = weak_heap.alloc_gc_handle(norm_obj, vm::GcHandleKind::Normal);
        const auto foreign_gh = foreign_heap.alloc_gc_handle(foreign, vm::GcHandleKind::Weak);
        check(weak_heap.lifetime_handle_count() == 5, "Expected 5 active opaque lifetime handles");
        for (const auto h : {dh_bc, dh_ab, gh_weak, gh_long, gh_norm}) {
            check(h != 0 && (h & 3u) == 0 && static_cast<std::int64_t>(h) > 0,
                  "Opaque handle must be non-zero, positive, and 4-byte aligned for low tag bits");
        }

        // Low-tag violations, null, foreign, and cross-kind handles rejected.
        reject(Error::StaleHandle, [&] { (void)weak_heap.dependent_handle_target(0); });
        reject(Error::StaleHandle, [&] { (void)weak_heap.gc_handle_target(0); });
        reject(Error::StaleHandle, [&] { weak_heap.check_gc_handle(0); });
        reject(Error::BadArgument, [&] { (void)weak_heap.gc_handle_target(gh_weak | 1u); });
        reject(Error::BadArgument, [&] { (void)weak_heap.gc_handle_target(gh_weak | 2u); });
        reject(Error::BadArgument, [&] { (void)weak_heap.dependent_handle_target(dh_ab | 3u); });
        reject(Error::StaleHandle, [&] { (void)weak_heap.gc_handle_target(foreign_gh); });
        reject(Error::StaleHandle, [&] { (void)weak_heap.gc_handle_target(dh_ab); });
        reject(Error::StaleHandle, [&] { (void)weak_heap.dependent_handle_target(gh_weak); });
        reject(Error::StaleHandle, [&] { weak_heap.free_gc_handle(dh_ab); });
        reject(Error::StaleHandle, [&] { weak_heap.free_dependent_handle(gh_weak); });
        weak_heap.check_gc_handle(gh_weak);
        weak_heap.check_gc_handle(gh_norm);

        // GcNormal keeps norm_obj alive across full + incremental GC; Weak drops weak_obj.
        const auto gc1 = weak_heap.collect(statics, wv);
        check(gc1.objects_marked == 4 && weak_heap.heap().alive(norm_obj) &&
              !weak_heap.heap().alive(weak_obj) &&
              weak_heap.gc_handle_target(gh_weak) == gc::ObjectRef{} &&
              weak_heap.gc_handle_target(gh_norm) == norm_obj &&
              weak_heap.dependent_handle_target(dh_ab) == dep_a &&
              weak_heap.dependent_handle_value(dh_ab) == dep_b &&
              weak_heap.dependent_handle_targets(dh_bc).secondary == dep_c,
              "Opaque lifetime handle GC retention mismatch");

        // CompareExchange and Set on both Normal and Weak GCHandles.
        check(weak_heap.compare_exchange_gc_handle_target(gh_norm, dep_a, dep_b) == norm_obj &&
              weak_heap.gc_handle_target(gh_norm) == norm_obj,
              "Normal GCHandle CompareExchange updated on mismatched comparand");
        check(weak_heap.compare_exchange_gc_handle_target(gh_norm, dep_c, norm_obj) == norm_obj &&
              weak_heap.gc_handle_target(gh_norm) == dep_c,
              "Normal GCHandle CompareExchange did not swap target");
        weak_heap.set_gc_handle_target(gh_weak, dep_c);
        check(weak_heap.gc_handle_target(gh_weak) == dep_c, "Weak GCHandle Set failed");
        weak_heap.set_dependent_handle_value(dh_bc, norm_obj);
        check(weak_heap.dependent_handle_value(dh_bc) == norm_obj, "DependentHandle SetValue failed");
        weak_heap.clear_dependent_handle_target(dh_bc);
        check(weak_heap.dependent_handle_target(dh_bc) == gc::ObjectRef{} &&
              weak_heap.dependent_handle_value(dh_bc) == gc::ObjectRef{},
              "DependentHandle ClearTarget failed");

        // Dropping frame root collects dep_a, dep_b, norm_obj while gh_norm keeps dep_c alive.
        wv.clear(0);
        const auto gc2 = weak_heap.collect(statics, wv);
        check(gc2.objects_marked == 1 && weak_heap.heap().alive(dep_c) &&
              !weak_heap.heap().alive(dep_a) && !weak_heap.heap().alive(norm_obj) &&
              weak_heap.gc_handle_target(gh_weak) == dep_c,
              "Normal GCHandle did not retain swapped target exclusively");

        // Free handles and verify double-free and reuse rejection.
        weak_heap.free_gc_handle(gh_norm);
        weak_heap.free_gc_handle(gh_weak);
        weak_heap.free_gc_handle(gh_long);
        weak_heap.free_dependent_handle(dh_ab);
        weak_heap.free_dependent_handle(dh_bc);
        foreign_heap.free_gc_handle(foreign_gh);
        check(weak_heap.lifetime_handle_count() == 0, "Opaque lifetime handles leaked");
        reject(Error::StaleHandle, [&] { weak_heap.free_gc_handle(gh_norm); });
        reject(Error::StaleHandle, [&] { weak_heap.free_dependent_handle(dh_ab); });
        check(weak_heap.collect(statics, wv).objects_freed == 1 && !weak_heap.heap().alive(dep_c),
              "Freed Normal GCHandle retained target");

        // Framework finalizable class: default finalizer_method/allocate reject;
        // explicit allow_framework=true allocates finalizable shell while clone remains rejected.
        const auto core_id = *scope.core_library();
        const auto wr_def = scope.find_type(core_id, "System", "WeakReference");
        check(wr_def.token != 0, "Missing System.WeakReference in CoreLib");
        const auto wr_type = instances.bind_type_in(instances.module_type(core_id), wr_def.token);
        reject(Error::Unsupported, [&] { (void)weak_heap.descriptor(wr_type); });
        reject(Error::Unsupported, [&] { (void)weak_heap.allocate(wr_type); });
        reject(Error::Unsupported, [&] { (void)weak_heap.finalizer_method(wr_type); });
        const auto wr_fin = weak_heap.finalizer_method(wr_type, true);
        check(wr_fin != 0, "Expected opt-in framework finalizer method for System.WeakReference");
        reject(Error::Unsupported, [&] { (void)weak_heap.allocate_finalizable(wr_type, wr_fin); });
        (void)weak_heap.finalizable_pressure(wr_type, wr_fin, true);
        const auto wr_obj = weak_heap.allocate_finalizable(wr_type, wr_fin, true);
        check(weak_heap.heap().has_finalizer(wr_obj) &&
              weak_heap.heap().finalizer_method(wr_obj) == wr_fin,
              "Opt-in framework WeakReference allocation lacked finalizer registration");
        reject(Error::Unsupported, [&] { weak_heap.require_finalizable_clone_source(wr_obj); });
        reject(Error::Unsupported, [&] { (void)weak_heap.clone_finalizable(wr_obj, wr_fin); });

        wv.discard();
        ws.discard();
    }
    std::puts("Managed heap OK: closed metadata, sole interior root, alias, weak handles and last-root release");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 5, "Expected KernelCases, CoreLib, System.Runtime and System.Collections");
        const CliImage cases(Input(argv[1]).bytes());
        const FrameworkInput core(Input(argv[2]).bytes(), "win-x64", FrameworkRole::CoreLib);
        const FrameworkInput runtime(Input(argv[3]).bytes(), "win-x64", FrameworkRole::Runtime);
        const FrameworkInput collections(Input(argv[4]).bytes(), "win-x64", FrameworkRole::Collections);
        const types::BindingScope scope({&cases, &core.image(), &runtime.image(), &collections.image()},
                                        {&core, &runtime, &collections});
        verify(cases, scope);
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Failure: %s (token %08X)\n", failure.reason, failure.token);
    } catch (const char* message) {
        std::fprintf(stderr, "Failure: %s\n", message);
    }
    return 1;
}
