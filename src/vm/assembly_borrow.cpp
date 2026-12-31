#include "assembly_borrow.h"

#include "vm/managed_heap.h"

#include <algorithm>
#include <initializer_list>

namespace novaclr::vm {
namespace {

using Id = std::uint32_t;

[[noreturn]] void stale() {
    throw Failure{Error::StaleHandle, "Assembly binding or its local root is no longer valid"};
}

bool equal(Bytes value, std::initializer_list<std::uint8_t> expected) {
    return value.size == expected.size() && std::equal(expected.begin(), expected.end(), value.data);
}

// Only the authenticated win-x64 10.0.14 private ABI. The original ctor
// borrows a ref local via AsPointer, reads the object from that same local
// and, on the non-null path, captures GetUnderlyingNativeHandle(). The
// projection never exposes the pointer. No arbitrary QCall is authorized.
void validate_contract(const types::BindingScope& scope) {
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) {
        throw Failure{Error::ResolutionFailed, "Assembly handles require a verified CoreLib"};
    }
    const auto& image = scope.image(*core);
    const auto& rows = image.tables();
    const auto assembly = scope.find_type(*core, "System.Reflection", "RuntimeAssembly");
    const auto qcall = scope.find_type(*core, "System.Runtime.CompilerServices", "QCallAssembly");
    const auto getter = image.method(0x060085cf);
    const auto ctor = image.method(0x060083bd);
    const auto field = [&](Id owner, Id token, std::string_view name,
                           std::initializer_list<std::uint8_t> signature) {
        const auto rid = token & 0x00ffffff;
        return rows.column(owner, 4) <= rid && rid < rows.column(owner + 1, 4) &&
               rows.column(token, 0) == 1 && rows.string(rows.column(token, 1)) == name &&
               equal(rows.blob(rows.column(token, 2)), signature);
    };
    if (assembly.token != 0x020007ea || qcall.token != 0x020007c4 ||
        !field(assembly.token, 0x040017c1, "m_assembly", {6, 0x18}) ||
        !field(qcall.token, 0x04001706, "_ptr", {6, 0x0f, 1}) ||
        !field(qcall.token, 0x04001707, "_assembly", {6, 0x18}) ||
        getter.owner != assembly.token || getter.name != "GetUnderlyingNativeHandle" ||
        getter.flags != 0x83 || getter.impl_flags || !equal(getter.signature, {0x20, 0, 0x18}) ||
        !equal(image.body(getter.token).il, {2, 0x7b, 0xc1, 0x17, 0, 4, 0x2a}) ||
        ctor.owner != qcall.token || ctor.name != ".ctor" || ctor.flags != 0x1883 || ctor.impl_flags ||
        !equal(ctor.signature, {0x20, 1, 1, 0x10, 0x12, 0x9f, 0xa8}) ||
        !equal(image.body(ctor.token).il, {2, 3, 0x28, 0x21, 0x12, 0, 0x2b, 0x7d, 6, 0x17, 0, 4,
              2, 3, 0x50, 0x25, 0x2d, 8, 0x26, 0x7e, 0x54, 5, 0, 4, 0x2b, 5, 0x28, 0xcf, 0x85,
              0, 6, 0x7d, 7, 0x17, 0, 4, 0x2a})) {
        throw Failure{Error::Unsupported, "Unrecognized QCallAssembly contract"};
    }
}

ManagedAccess assembly_word(ManagedHeap& heap, gc::ObjectRef object) {
    auto& table = heap.instances();
    const auto id = heap.runtime_assembly_type();
    if (!heap.heap().alive(object) || heap.type_id(object) != id) {
        stale();
    }
    for (const auto field : table.instance_fields(id)) {
        if (table.field(field).definition.token == 0x040017c1) {
            return ManagedAccess::payload(heap.heap(), object).slice(heap.layouts().field_offset(field), 8);
        }
    }
    throw Failure{Error::Unsupported, "Missing RuntimeAssembly identity"};
}

ManagedAddress bind_local(ManagedHeap& heap, ManagedValues& values, Id local) {
    if (!values.belongs_to(heap.heap()) || !values.reference(local).address) {
        stale();
    }
    validate_contract(heap.instances().scope());
    return values.local(local, heap.layouts().storage(heap.runtime_assembly_type())).read_only();
}

}  // namespace

types::TypeId ManagedHeap::runtime_assembly_type() {
    const auto& scope = instances_.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) {
        throw Failure{Error::ResolutionFailed, "RuntimeAssembly requires an authenticated CoreLib"};
    }
    const auto def = scope.find_type(*core, "System.Reflection", "RuntimeAssembly");
    return instances_.bind_type_in(instances_.module_type(*core), def.token);
}

bool ManagedHeap::has_runtime_assembly(Id image) const {
    return runtime_assemblies_.count(image) != 0;
}

gc::ObjectRef ManagedHeap::runtime_assembly(Id image) {
    if (image >= instances_.scope().image_count()) {
        throw Failure{Error::BadArgument, "Unknown assembly image"};
    }
    const auto entry = runtime_assemblies_.try_emplace(image);
    if (entry.second) {
        try {
            validate_contract(instances_.scope());
            const auto object = allocate(runtime_assembly_type());
            // A nonzero, scope-local ordinal. It never suffices to reconstruct
            // an object or an image without a matching rooted identity.
            assembly_word(*this, object).store_bits(std::uint64_t{image} + 1);
            entry.first->second = object;
        } catch (...) {
            runtime_assemblies_.erase(entry.first);
            throw;
        }
    }
    return entry.first->second;
}

Id ManagedHeap::assembly_image(gc::ObjectRef object) {
    const auto word = assembly_word(*this, object).load_bits();
    if (!word || word > instances_.scope().image_count()) {
        stale();
    }
    const auto image = static_cast<Id>(word - 1);
    const auto found = runtime_assemblies_.find(image);
    if (found == runtime_assemblies_.end() || found->second != object) {
        stale();
    }
    return image;
}

Id ManagedHeap::type_image(types::TypeId type) const {
    while (instances_.type(type).element == 0x1d) {
        type = instances_.type(type).arguments.at(0);
    }
    const auto def = instances_.type(type).definition;
    if (!def.token) {
        throw Failure{Error::Unsupported, "No defining assembly for this type"};
    }
    return def.image;
}

Id ManagedHeap::represented_image(gc::ObjectRef runtime_type) const {
    return type_image(represented_type(runtime_type));
}

types::TypeId ManagedHeap::represented_type(gc::ObjectRef runtime_type) const {
    if (!heap_.alive(runtime_type)) {
        stale();
    }
    for (const auto& record : runtime_types_) {
        if (record.second == runtime_type) {
            return record.first;
        }
    }
    stale();
}

AssemblyBorrow::AssemblyBorrow(ManagedHeap& heap, ManagedValues& values, Id local)
    : heap_(heap), values_(values), root_(bind_local(heap, values, local)), object_(root_.load_reference()),
      image_(heap.assembly_image(object_)) {}

Id AssemblyBorrow::image(const types::BindingScope& scope) const {
    if (&heap_.instances().scope() != &scope || root_.load_reference() != object_ ||
        heap_.assembly_image(object_) != image_) {
        stale();
    }
    return image_;
}

}  // namespace novaclr::vm
