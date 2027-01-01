#include "object_ops.h"

#include "base/kernel.h"
#include "block_ops.h"
#include "ir/checked.h"
#include "managed_heap.h"
#include "managed_values.h"
#include "types/assignability.h"
#include "types/layout_table.h"

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace novaclr::vm {

const char* ObjectFault::type_name() const noexcept {
    switch (kind) {
    case FaultKind::NullReference: return "NullReferenceException";
    case FaultKind::IndexOutOfRange: return "IndexOutOfRangeException";
    case FaultKind::Overflow: return "OverflowException";
    case FaultKind::DivideByZero: return "DivideByZeroException";
    case FaultKind::ArrayTypeMismatch: return "ArrayTypeMismatchException";
    case FaultKind::InvalidCast: return "InvalidCastException";
    case FaultKind::SynchronizationLock: return "Threading.SynchronizationLockException";
    }
    return "Exception";
}

// Apply truncation first. A signed small integer then extends to exactly
// 32 bits, leaving the high half of the physical VM slot clear.
std::uint32_t static_bits(ManagedHeap& heap, std::uint32_t type, std::uint32_t bits) {
    switch (heap.layouts().integer_element(type)) {
    case 0x02: case 0x05: return bits & 0xffu;
    case 0x03: case 0x07: return bits & 0xffffu;
    case 0x04: return ((bits & 0xffu) ^ 0x80u) - 0x80u;
    case 0x06: return ((bits & 0xffffu) ^ 0x8000u) - 0x8000u;
    case 0x08: case 0x09: return bits;
    default: throw Failure{Error::InternalError, "Unexpected integer storage type"};
    }
}

std::uint32_t boxing_type(ManagedHeap& heap, ManagedValues& values, std::uint32_t type, std::uint32_t slot) {
    const auto nullable = heap.layouts().nullable(type);
    if (!nullable) {
        return type;
    }
    const auto source = values.local(slot, heap.layouts().storage(type));
    return source.slice(nullable->has_value_offset, 1).load_bits() ? nullable->underlying : 0;
}

namespace {

using ir::Kind;
using ir::ManagedOp;
using ir::ManagedSite;
using ir::ValueType;

gc::ObjectRef require_object(const ManagedValues& values, std::uint32_t slot) {
    const auto object = values.reference(slot);
    if (!object.address) {
        throw ObjectFault{FaultKind::NullReference};
    }
    return object;
}

void load(ManagedValues& values, ManagedHeap& heap, std::uint32_t dst,
          const ManagedAddress& source, ValueType type) {
    switch (type.kind) {
    case Kind::Ref:
        values.set_reference(dst, source.load_reference());
        return;
    case Kind::ByRef: {
        const auto address = source.load_address_or_null();
        values.set_address(dst, type.readonly_byref ? address.read_only() : address);
        return;
    }
    case Kind::I32:
        if (source.contains_function()) {
            throw Failure{Error::Unsupported, "numeric load overlaps a managed function pointer"};
        }
        values.set_bits(dst, static_bits(heap, type.type, static_cast<std::uint32_t>(source.load_bits())));
        return;
    // Floating-point fields and boxed payloads copy the exact storage bits.
    // A four-byte read clears the upper half of the numeric slot.
    case Kind::F32:
    case Kind::F64:
    case Kind::NativeInt:
    case Kind::I64:
        if (source.contains_function()) {
            throw Failure{Error::Unsupported, "numeric load overlaps a managed function pointer"};
        }
        values.set_bits(dst, source.load_bits());
        return;
    case Kind::Function:
        if (!source.is_exact_function_slot()) {
            throw Failure{Error::Unsupported, "function pointer load requires an exact function slot"};
        }
        values.set_bits(dst, source.load_bits());
        return;
    case Kind::Value:
        values.load_value(dst, heap.layouts().stack(type.type), source);
        return;
    default:
        throw Failure{Error::Unsupported, "Unsupported managed load"};
    }
}

void store(ManagedValues& values, std::uint32_t src, const ManagedAddress& target, Kind kind) {
    switch (kind) {
    case Kind::Ref:
        target.store_reference(values.reference(src));
        return;
    case Kind::ByRef:
        target.store_address(values.address(src));
        return;
    case Kind::I32:
    case Kind::F32:
    case Kind::F64:
    case Kind::NativeInt:
    case Kind::I64:
        if (target.contains_function()) {
            throw Failure{Error::Unsupported, "numeric store overlaps a managed function pointer"};
        }
        target.store_bits(values.load_bits(src));
        return;
    case Kind::Function:
        if (!target.is_exact_function_slot()) {
            throw Failure{Error::Unsupported, "function pointer store requires an exact function slot"};
        }
        target.store_bits(values.load_bits(src));
        return;
    case Kind::Value:
        target.copy_from(values.borrow(src, 0, target.size_bytes()));
        return;
    default:
        throw Failure{Error::Unsupported, "Unsupported managed store"};
    }
}

bool is_frame_handle(const types::InstantiationTable& table, types::TypeId id) {
    const auto core = table.scope().core_library();
    if (!core) return false;
    const auto& t = table.type(id);
    if (t.element || !t.arguments.empty() || !t.definition.token || t.definition.image != *core) {
        return false;
    }
    const auto& rows = table.scope().image(*core).tables();
    const auto ns = rows.string(rows.column(t.definition.token, 2));
    const auto name = rows.string(rows.column(t.definition.token, 1));
    return ns == "System" && (name == "RuntimeArgumentHandle" || name == "ArgIterator");
}

std::uint32_t plain_active_span(types::InstantiationTable& table, types::LayoutTable& layouts,
                                types::TypeId type, unsigned depth = 0) {
    if (!type || depth > 32u) return 0;
    const auto& t = table.type(type);
    if (t.open_definition) return 0;
    if (t.element) {
        if (t.element < 2u || t.element > 13u) return 0;
        return layouts.stack(type).layout.size_bytes();
    }
    if (!t.arguments.empty() || !t.definition.token || !table.is_value_type(type) ||
        types::is_byref_like(table, type) || is_frame_handle(table, type)) {
        return 0;
    }
    if (const auto under = types::enum_underlying_element(table, type)) {
        if (under < 2u || under > 11u) return 0;
        return layouts.stack(type).layout.size_bytes();
    }
    if (!types::core_type_attributes(table, type, "System.Runtime.CompilerServices",
                                     "InlineArrayAttribute").empty()) {
        return 0;
    }
    const auto& sk = layouts.stack(type);
    const auto total = sk.layout.size_bytes();
    if (sk.layout.kind() != types::StorageKind::Value || !total ||
        sk.layout.rule() == types::LayoutRule::Auto ||
        !sk.layout.reference_offsets().empty() || sk.layout.contains_functions() ||
        !sk.borrow_offsets.empty()) {
        return 0;
    }
    const auto fields = table.instance_fields(type);
    if (fields.empty()) return 0;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> ranges;
    ranges.reserve(fields.size());
    for (const auto fid : fields) {
        const auto& fl = table.field(fid);
        const auto child_active = plain_active_span(table, layouts, fl.value, depth + 1u);
        if (!child_active) return 0;
        const auto off = layouts.field_offset(fid);
        const auto fsz = layouts.stack(fl.value).layout.size_bytes();
        if (!fsz || child_active > fsz || off > total || fsz > total - off) return 0;
        ranges.emplace_back(off, off + child_active);
    }
    std::sort(ranges.begin(), ranges.end());
    std::uint32_t cursor = 0;
    for (const auto& [start, stop] : ranges) {
        if (start > cursor) return 0;
        if (stop > cursor) cursor = stop;
    }
    return (cursor > 0 && cursor <= total) ? cursor : 0;
}

void field_op(const ManagedSite& site, ManagedValues& values, ManagedHeap& heap,
              bool allow_finalizable) {
    if (values.is_null(site.source) || values.is_null_byref(site.source)) {
        throw ObjectFault{FaultKind::NullReference};
    }
    const auto field = site.binding.symbol;
    const auto value = site.binding.value;
    const auto& definition = heap.instances().field(field);
    const auto& owner = heap.instances().type(definition.owner);
    bool lifetime = false;
    if (site.binding.owner.kind == Kind::Ref && !owner.element) {
        const auto receiver = require_object(values, site.source);
        lifetime = heap.heap().type(receiver).requires_finalization ||
                   heap.heap().has_finalizer(receiver);
        if (lifetime && !allow_finalizable) {
            throw Failure{Error::Unsupported,
                          "Finalizable object field access requires active lifetime runtime"};
        }
    }
    const auto offset = lifetime ? heap.layouts().finalizable_field_offset(field)
                                 : heap.layouts().field_offset(field);
    const auto size = heap.layouts().stack(definition.value).layout.size_bytes();
    if (heap.instances().type(definition.owner).element == 0x0e) {
        // The verified field keeps its actual declaring type and storage.
        // A separately authorized character borrow cannot write or move
        // backwards into the length word.
        const auto receiver = require_object(values, site.source);
        if (value.kind != Kind::I32 || definition.value != value.type ||
            heap.type_id(receiver) != definition.owner) {
            throw Failure{Error::InternalError, "unverified string field operation"};
        }
        const auto access = ManagedAccess::string_field(heap.heap(), receiver, offset, size);
        if (site.op == ManagedOp::LoadField) {
            if (site.binding.unaligned) {
                check_alignment(values.view(access), site.binding.unaligned);
            }
            load(values, heap, site.destination, values.view(access), value);
        } else if (site.op == ManagedOp::FieldAddress && site.result.kind == Kind::ByRef &&
                   site.result.type == value.type && heap.instances().type(value.type).element == 0x03) {
            values.set_address(site.destination, ManagedAccess::string_units(heap.heap(), receiver));
        } else {
            throw Failure{Error::InternalError, "unverified string field access mode"};
        }
        return;
    }
    const auto part = values.borrow(site.source, offset, size);
    if (site.binding.unaligned) {
        check_alignment(part, site.binding.unaligned);
    }
    if (site.op == ManagedOp::FieldAddress) {
        values.set_address(site.destination, site.result.readonly_byref ? part.read_only() : part);
    } else if (site.op == ManagedOp::StoreField) {
        store(values, site.source + 1, part, value.kind);
    } else {
        load(values, heap, site.destination, part, value);
    }
}

ManagedAddress indirect(ManagedValues& values, std::uint32_t slot, types::LayoutTable& layouts,
                        ValueType target) {
    if (values.is_null(slot) || values.is_null_byref(slot)) {
        throw ObjectFault{FaultKind::NullReference};
    }
    // The authority of an address may cover the remaining array. A single
    // ldobj/stobj/initobj is limited to one cell at the current position.
    const auto size = layouts.stack(target.type).layout.size_bytes();
    return values.address(slot).slice(0, size);
}

// A signed load may name a different primitive than its unsigned storage.
// It cannot consume a wider cell, even if the borrow spans multiple cells.
void check_cell(types::LayoutTable& layouts, std::uint32_t storage, ValueType access) {
    if (storage == access.type) {
        return;
    }
    switch (access.kind) {
    case Kind::I32:
    case Kind::I64:
    case Kind::NativeInt:
    case Kind::F32:
    case Kind::F64:
        if (layouts.stack(storage).layout.size_bytes() != layouts.stack(access.type).layout.size_bytes()) {
            throw Failure{Error::InternalError, "Numeric access width disagrees with storage"};
        }
        break;
    default:
        break;
    }
}

void element_op(const ManagedSite& site, ManagedValues& values, ManagedHeap& heap) {
    const auto array = require_object(values, site.source);
    const auto index = values.load_bits(site.source + 1);
    if (index >= heap.heap().length(array)) {
        throw ObjectFault{FaultKind::IndexOutOfRange};
    }
    auto& table = heap.instances();
    const auto& array_type = table.type(heap.type_id(array));
    if (array_type.element != 0x1d || array_type.arguments.size() != 1) {
        throw Failure{Error::InternalError, "Array operation lacks element identity"};
    }
    const auto actual = array_type.arguments.front();
    const auto element = site.binding.value;
    const auto range = ManagedAccess::elements(heap.heap(), array, static_cast<std::uint32_t>(index), 1);
    if (site.op == ManagedOp::ElementAddress) {
        // Writable addresses into a covariant array cannot use the more
        // general element type through which the reference was obtained.
        const bool read_only = site.binding.readonly_element;
        if (actual != site.result.type &&
            !(read_only && !table.is_value_type(actual) && !table.is_value_type(site.result.type) &&
              types::can_cast(table, actual, site.result.type))) {
            throw ObjectFault{FaultKind::ArrayTypeMismatch};
        }
        const auto address = values.view(range);
        values.set_address(site.destination, read_only ? address.read_only() : address);
    } else if (site.op == ManagedOp::StoreElement) {
        check_cell(heap.layouts(), actual, element);
        if (element.kind == Kind::Ref) {
            const auto object = values.reference(site.source + 2);
            if (object.address && !types::can_cast(table, heap.type_id(object), actual)) {
                throw ObjectFault{FaultKind::ArrayTypeMismatch};
            }
        }
        store(values, site.source + 2, values.view(range), element.kind);
    } else {
        check_cell(heap.layouts(), actual, site.result);
        load(values, heap, site.destination, values.view(range), site.result);
    }
}

void cast_op(const ManagedSite& site, ManagedValues& values, ManagedHeap& heap) {
    auto object = values.reference(site.source);
    if (object.address && !types::can_cast(heap.instances(), heap.type_id(object), site.binding.symbol)) {
        if (site.op != ManagedOp::IsInstance) {
            throw ObjectFault{FaultKind::InvalidCast};
        }
        object = {};
    }
    values.set_reference(site.destination, object);
}

void box_op(const ManagedSite& site, ManagedValues& values, ManagedHeap& heap) {
    const auto type = site.binding.symbol;
    if (!heap.instances().is_value_type(type)) {
        if (site.op == ManagedOp::Unbox) {
            throw Failure{Error::Unsupported, "Unbox requires a closed value type"};
        }
        if (site.op == ManagedOp::Box) {
            values.copy(site.destination, site.source);
        } else {
            cast_op(site, values, heap);
        }
        return;
    }
    if (const auto shape = heap.layouts().nullable(type)) {
        const auto& layout = heap.layouts().storage(type);
        if (site.op == ManagedOp::Box) {
            // The pre-allocation check may have collected. Recover the source
            // from the current frame instead of retaining an address across it.
            const auto source = values.local(site.source, layout);
            if (!source.slice(shape->has_value_offset, 1).load_bits()) {
                values.set_reference(site.destination, {});
                return;
            }
            const auto size = heap.layouts().storage(shape->underlying).size_bytes();
            const auto payload = source.slice(shape->value_offset, size);
            const auto object = heap.allocate(shape->underlying);
            values.view(ManagedAccess::payload(heap.heap(), object)).copy_from(payload);
            values.set_reference(site.destination, object);
        } else {
            const auto object = values.reference(site.source);
            if (object.address && (heap.type_id(object) != shape->underlying ||
                                   heap.heap().type(object).shape != gc::HeapShape::Box)) {
                throw ObjectFault{FaultKind::InvalidCast};
            }
            if (site.op == ManagedOp::UnboxAny) {
                values.load_nullable(site.destination, layout, *shape, object);
            } else {
                if (site.result.kind != Kind::ByRef || site.result.type != type) {
                    throw Failure{Error::InternalError, "Invalid nullable address type"};
                }
                // A box of T has no HasValue field. The nullable borrow
                // therefore refers to a separate, initially zeroed value.
                // No object reference to the temporary carrier is exposed.
                const auto array = heap.instances().szarray(type);
                const auto storage = heap.allocate(array, 1, false);
                const auto cell = ManagedAccess::elements(heap.heap(), storage, 0, 1);
                if (object.address) {
                    const auto data = ManagedAccess::payload(heap.heap(), object);
                    cell.slice(shape->value_offset, data.size_bytes()).copy_from(data);
                    cell.slice(shape->has_value_offset, 1).store_bits(1);
                }
                values.set_address(site.destination, cell);
            }
        }
        return;
    }
    // No suspension between allocation, payload copy and publication.
    if (site.op == ManagedOp::Box) {
        const auto object = heap.allocate(type);
        const auto data = ManagedAccess::payload(heap.heap(), object);
        store(values, site.source, values.view(data), site.binding.value.kind);
        values.set_reference(site.destination, object);
    } else {
        const auto object = require_object(values, site.source);
        if (heap.type_id(object) != type || heap.heap().type(object).shape != gc::HeapShape::Box) {
            throw ObjectFault{FaultKind::InvalidCast};
        }
        const auto data = ManagedAccess::payload(heap.heap(), object);
        if (site.op == ManagedOp::Unbox) {
            if (site.result.kind != Kind::ByRef || site.result.type != type) {
                throw Failure{Error::InternalError, "Invalid unbox borrow type"};
            }
            // Register the box as the byref owner before this slot replaces
            // its previous direct object root. No copy or intervening poll.
            values.set_address(site.destination, data);
        } else {
            load(values, heap, site.destination, values.view(data), site.result);
        }
    }
}

}  // namespace

void execute_object(const ManagedSite& site, ManagedValues& values, ManagedHeap& heap,
                    types::LayoutTable& layouts, bool allow_finalizable) {
    if (!values.belongs_to(heap.heap()) || &layouts != &heap.layouts()) {
        throw Failure{Error::InternalError, "Mismatched object operation scope"};
    }
    const auto src = site.source;
    const auto dst = site.destination;
    switch (site.op) {
    case ManagedOp::Copy:
        if (site.result.readonly_byref) {
            values.set_address(dst, values.address(src).read_only());
        } else {
            values.copy(dst, src);
        }
        return;
    case ManagedOp::Address: {
        const auto& local = layouts.stack(site.result.type);
        if (!local.borrow_offsets.empty() && values.is_null(src)) {
            values.set_value(src, local);
        }
        values.set_address(dst, values.local(src, local.layout));
        return;
    }
    case ManagedOp::Null:
        values.set_reference(dst, {});
        return;
    case ManagedOp::NewArray: {
        const auto length = values.load_bits(src);
        if (length > INT32_MAX) {
            throw ObjectFault{FaultKind::Overflow};
        }
        values.set_reference(dst, heap.allocate(site.result.type, static_cast<std::uint32_t>(length)));
        return;
    }
    case ManagedOp::ArrayLength:
        values.set_bits(dst, heap.heap().length(require_object(values, src)));
        return;
    case ManagedOp::ElementAddress:
    case ManagedOp::LoadElement:
    case ManagedOp::StoreElement:
        element_op(site, values, heap);
        return;
    case ManagedOp::NewObject:
        if (site.result.kind == Kind::Value) {
            // The driver passes a borrow of this caller-owned slot as this.
            // Do not allocate a box or give the constructor a detached copy.
            values.set_value(dst, layouts.stack(site.result.type));
            return;
        }
        if (site.result.kind == Kind::NativeInt) {
            const auto& slot = layouts.stack(site.result.type);
            if (!slot.borrow_offsets.empty() || slot.layout.kind() != types::StorageKind::NativeInt ||
                slot.layout.size_bytes() != slot.layout.target().pointer_bytes) {
                throw Failure{Error::Unsupported, "Unsupported native-int constructor receiver"};
            }
            values.set_bits(dst, 0);
            return;
        }
        if (site.result.kind != Kind::Ref) {
            throw Failure{Error::Unsupported, "Unsupported constructor receiver"};
        }
        values.set_reference(dst, heap.allocate(site.result.type));
        return;
    case ManagedOp::LoadField:
    case ManagedOp::StoreField:
    case ManagedOp::FieldAddress:
        field_op(site, values, heap, allow_finalizable);
        return;
    case ManagedOp::LoadIndirect: {
        if (site.binding.value.type) {
            check_cell(layouts, site.binding.value.type, site.result);
        }
        const auto input = indirect(values, src, layouts, site.result);
        if (site.binding.unaligned) {
            check_alignment(input, site.binding.unaligned);
        }
        load(values, heap, dst, input, site.result);
        return;
    }
    case ManagedOp::StoreIndirect: {
        const auto output = indirect(values, src, layouts, site.binding.value);
        if (site.binding.unaligned) {
            check_alignment(output, site.binding.unaligned);
        } else if (site.binding.value.kind == Kind::NativeInt && output.only_zero()) {
            output.store_zero_word(values.load_bits(src + 1));
            return;
        }
        store(values, src + 1, output, site.binding.value.kind);
        return;
    }
    case ManagedOp::CopyObject: {
        const auto& layout = layouts.storage(site.binding.symbol);
        const auto target = values.address(src);
        const auto source = values.address(src + 1);
        if (target.ordinary_null() || source.ordinary_null()) {
            // A null operand must not hide a missing, retired or restricted
            // borrow on the other side of the copy.
            if (!target.ordinary_null()) check_copy_peer(target, layout, true);
            if (!source.ordinary_null()) check_copy_peer(source, layout, false);
            throw ObjectFault{FaultKind::NullReference};
        }
        copy_object(target, source, layout);
        return;
    }
    case ManagedOp::CopyBlock:
        copy_block(values.address(src), values.address(src + 1), values.load_bits(src + 2),
                   site.binding.unaligned);
        return;
    case ManagedOp::InitBlock:
        init_block(values.address(src), static_cast<std::uint8_t>(values.load_bits(src + 1)),
                   values.load_bits(src + 2), site.binding.unaligned);
        return;
    case ManagedOp::InitObject:
        indirect(values, src, layouts, site.binding.value).clear();
        return;
    case ManagedOp::IsInstance:
    case ManagedOp::CastClass:
        cast_op(site, values, heap);
        return;
    case ManagedOp::Box:
    case ManagedOp::Unbox:
    case ManagedOp::UnboxAny:
        box_op(site, values, heap);
        return;
    case ManagedOp::SizeOf:
        values.set_bits(dst, layouts.stack(site.binding.symbol).layout.size_bytes());
        return;
    case ManagedOp::AddressNull:
        if (values.load_bits(src) != 0) {
            throw Failure{Error::Unsupported, "Managed address conversion requires zero"};
        }
        values.set_address(dst, values.null_address());
        return;
    case ManagedOp::AddressCast: {
        auto& table = heap.instances();
        if (!plain_active_span(table, layouts, site.result.type)) {
            throw Failure{Error::Unsupported, "Checked address cast requires plain target storage"};
        }
        const auto addr = values.address(src);
        if (addr.ordinary_null()) {
            values.set_address(dst, site.result.readonly_byref
                ? values.null_address().read_only() : values.null_address());
            return;
        }
        if (addr.is_null() || addr.only_zero() || addr.staged_zero_window() ||
            addr.contains_reference() || addr.contains_function()) {
            throw Failure{Error::Unsupported, "Checked address cast requires plain storage"};
        }
        auto out = addr;
        for (const auto& root : site.roots) {
            if (root.slot != site.source) continue;
            if (root.value.kind != Kind::ByRef || !root.value.type) {
                throw Failure{Error::Unsupported, "Checked address cast requires byref source"};
            }
            const auto src_active = plain_active_span(table, layouts, root.value.type);
            if (!src_active) {
                throw Failure{Error::Unsupported, "Checked address cast requires plain source storage"};
            }
            const auto src_size = layouts.stack(root.value.type).layout.size_bytes();
            if (src_active < src_size && out.size_bytes() <= src_size &&
                out.size_bytes() > src_active) {
                out = out.slice(0, src_active);
            }
            break;
        }
        values.set_address(dst, site.result.readonly_byref ? out.read_only() : out);
        return;
    }
    case ManagedOp::AddressScale: {
        const auto left = static_cast<std::int64_t>(values.load_bits(src));
        const auto right = static_cast<std::int64_t>(
            static_cast<std::int32_t>(static_cast<std::uint32_t>(values.load_bits(src + 1))));
        bool overflow = false;
        if (left > 0) {
            if (right > 0) overflow = left > INT64_MAX / right;
            else if (right < 0) overflow = right < INT64_MIN / left;
        } else if (left < 0) {
            if (right > 0) overflow = left < INT64_MIN / right;
            else if (right < 0) overflow = left < INT64_MAX / right;
        }
        if (overflow) {
            throw Failure{Error::BadArgument, "Checked address scale overflow"};
        }
        values.set_bits(dst, static_cast<std::uint64_t>(left) * static_cast<std::uint64_t>(right));
        return;
    }
    case ManagedOp::AddressAdd:
    case ManagedOp::AddressSub: {
        const auto base = values.address(src);
        std::int64_t delta = site.binding.value.kind == Kind::I32
            ? static_cast<std::int64_t>(static_cast<std::int32_t>(
                  static_cast<std::uint32_t>(values.load_bits(src + 1))))
            : static_cast<std::int64_t>(values.load_bits(src + 1));
        if (site.op == ManagedOp::AddressSub) {
            if (delta == INT64_MIN) {
                throw Failure{Error::BadArgument, "Checked address offset underflow"};
            }
            delta = -delta;
        }
        if (base.ordinary_null()) {
            if (delta != 0) {
                throw ObjectFault{FaultKind::NullReference};
            }
            values.set_address(dst, values.null_address());
            return;
        }
        values.set_address(dst, base.advance(delta));
        return;
    }
    case ManagedOp::AddressLoad: {
        if (values.is_null(src) || values.is_null_byref(src)) {
            throw ObjectFault{FaultKind::NullReference};
        }
        const auto addr = values.address(src);
        if (!addr.is_read_only_plain()) {
            throw Failure{Error::Unsupported, "Checked address load requires read-only plain storage"};
        }
        const auto access_elem = layouts.integer_element(site.result.type);
        if (access_elem < 2 || access_elem > 11) {
            throw Failure{Error::InternalError, "Checked address load requires fixed primitive result"};
        }
        const auto size = layouts.stack(site.result.type).layout.size_bytes();
        const auto input = addr.slice(0, size);
        if (input.contains_reference() || input.contains_function()) {
            throw Failure{Error::Unsupported, "Checked address load overlaps a managed reference"};
        }
        load(values, heap, dst, input, site.result);
        return;
    }
    default:
        throw Failure{Error::Unsupported, "Unsupported managed object site", unknown_offset, site.il_offset};
    }
}

}  // namespace novaclr::vm
