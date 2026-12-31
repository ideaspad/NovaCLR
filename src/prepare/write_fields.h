#ifndef NOVACLR_PREPARE_WRITE_FIELDS_H
#define NOVACLR_PREPARE_WRITE_FIELDS_H

#include "il/write_summary.h"
#include "types/assignability.h"
#include "types/layout_table.h"

#include <algorithm>
#include <vector>

namespace novaclr::prepare::detail {

// These callbacks only describe closed operands to the local-output
// analysis. Ordinary verification, including service authorization,
// constructor rules and field access checks, is mandatory on every edge.
struct WriteFields {
    types::InstantiationTable& table;
    types::LayoutTable& layouts;
    types::MethodId method;
    std::uint32_t& remaining;

    void attach(il::WriteInput& input) {
        input.access = this;
        input.storage_element = [](void* context, types::TypeId type) -> std::uint8_t {
            auto& self = *static_cast<WriteFields*>(context);
            if (!self.plain(type)) return 0;
            const auto& storage = self.layouts.storage(type);
            if (storage.kind() == types::StorageKind::Reference) return 0x12;
            return self.layouts.integer_element(type);
        };
        input.field = [](void* context, std::uint32_t token, types::TypeId referent) {
            return static_cast<WriteFields*>(context)->field(token, referent);
        };
        input.plain_call = [](void* context, std::uint32_t token, bool constructor) {
            return static_cast<WriteFields*>(context)->call(token, constructor);
        };
    }

    // The caller supplies a closed field in the same instantiation table.
    // Ordinary typed verification independently checks access and usage.
    il::WriteField project(types::FieldId id, types::TypeId referent) {
        charge();
        const auto& field = table.field(id);
        if (field.flags & 0x10) return {};
        if (!referent) {
            const bool owner_byref_like = table.is_value_type(field.owner) &&
                                          types::is_byref_like(table, field.owner) &&
                                          !is_frame_handle(field.owner);
            if (!stack_field(field.value, owner_byref_like)) return {};
            il::WriteField result{0, 1};
            result.carries_borrow = has_borrows(field.value);
            return result;
        }
        if (field.owner != referent || !table.is_value_type(referent) || is_frame_handle(referent)) {
            return {};
        }
        const bool owner_byref_like = types::is_byref_like(table, referent);
        if (!stack_field(field.value, owner_byref_like)) return {};
        if (!plain(referent)) {
            const auto& type = table.type(referent);
            if (type.element || type.open_definition || !owner_byref_like) return {};
        }
        return describe(referent, id, 0);
    }


private:
    void charge(std::uint64_t amount = 1) {
        if (amount > remaining) {
            throw Failure{Error::LimitExceeded, "Write operand work limit exceeded"};
        }
        remaining -= static_cast<std::uint32_t>(amount);
    }

    bool is_frame_handle(types::TypeId id) const {
        const auto core = table.scope().core_library();
        if (!core) return false;
        const auto& type = table.type(id);
        if (type.element || !type.arguments.empty() || !type.definition.token ||
            type.definition.image != *core) {
            return false;
        }
        return id == table.core_type("RuntimeArgumentHandle") ||
               id == table.core_type("ArgIterator");
    }

    bool plain(types::TypeId id) {
        charge();
        const auto& type = table.type(id);
        switch (type.element) {
        case 0x0f: // pointer
        case 0x10: // byref
        case 0x16: // typed reference
        case 0x1b: // function pointer
            return false;
        default:
            return !type.open_definition && !types::is_byref_like(table, id);
        }
    }

    bool stack_field(types::TypeId id, bool allow_byref) {
        charge();
        const auto& type = table.type(id);
        switch (type.element) {
        case 0x0f: // pointer
        case 0x16: // typed reference
        case 0x1b: // function pointer
            return false;
        case 0x10: // direct ref field inside a byref-like value type
            return allow_byref && type.arguments.size() == 1 &&
                   !table.type(type.arguments[0]).open_definition;
        default:
            if (type.open_definition) return false;
            if (!types::is_byref_like(table, id)) return true;
            return allow_byref && table.is_value_type(id) && !is_frame_handle(id);
        }
    }

    bool has_borrows(types::TypeId id) {
        const auto& type = table.type(id);
        if (type.element == 0x10 || type.element == 0x16) return true;
        if (type.element || type.open_definition || !types::is_byref_like(table, id)) return false;
        return !layouts.stack(id).borrow_offsets.empty();
    }

    bool can_store_borrow_through(types::TypeId id, std::uint32_t depth = 0) {
        charge();
        if (depth >= 64) return true;
        if (plain(id)) return false;
        const auto& type = table.type(id);
        if (type.element == 0x10) {
            return type.arguments.size() != 1 || !plain(type.arguments[0]);
        }
        if (type.element || type.open_definition || !table.is_value_type(id) || is_frame_handle(id)) {
            return true;
        }
        try {
            const auto& stack = layouts.stack(id);
            if (stack.layout.kind() != types::StorageKind::Value ||
                stack.layout.rule() == types::LayoutRule::Explicit) {
                return true;
            }
            if (stack.borrow_offsets.empty()) return false;
            const auto fields = table.instance_fields(id);
            if (fields.size() != stack.layout.field_offsets().size()) return true;
            charge(fields.size());
            for (const auto fid : fields) {
                if (can_store_borrow_through(table.field(fid).value, depth + 1)) return true;
            }
            return false;
        } catch (const Failure& failure) {
            if (failure.code == Error::LimitExceeded || failure.code == Error::InternalError) throw;
            return true;
        }
    }

    il::PlainCall call(std::uint32_t token, bool constructor) {
        charge();
        const auto& target = table.method(table.bind_method(method, token));
        if (target.vararg) return {};
        const bool instance = !(target.flags & 0x10);
        const auto result_element = table.type(target.result).element;
        const bool returns = result_element != 1;
        if (constructor && (!instance || returns)) return {};
        // Shape only. The IL analysis must prove all popped arguments are
        // unrelated to the caller's tracked regions (or already whole-written
        // when non_escaping_args holds) before using this fact.
        charge(target.parameters.size());
        const auto count = static_cast<std::uint32_t>(target.parameters.size());
        // A call can only be non-escaping if no receiver or parameter can
        // store a borrow into caller-visible storage, so no incoming byref
        // can escape except via a borrow-typed return (tracked as `derived`).
        bool non_escaping = !constructor;
        if (instance && !constructor) {
            if (!plain(target.owner)) {
                non_escaping = false;
            }
        }
        for (const auto param : target.parameters) {
            if (can_store_borrow_through(param)) {
                non_escaping = false;
            }
        }
        const bool returns_borrow = returns &&
            (result_element == 0x10 || result_element == 0x0f || result_element == 0x16 ||
             result_element == 0x1b || !plain(target.result));
        return {true, count + (instance && !constructor ? 1u : 0u), returns || constructor,
                non_escaping, returns_borrow};
    }

    il::WriteField field(std::uint32_t token, types::TypeId referent) {
        charge();
        return project(table.bind_field(method, token), referent);
    }

    il::WriteField describe(types::TypeId type, types::FieldId selected, std::uint32_t depth) {
        // Retain declaration order for leaf ordinals; auto layout can reorder
        // physical field offsets. Validate all physical ranges, GC reference
        // slots, and stack borrow slots independently of declaration order.
        charge();
        if (depth >= 64 || is_frame_handle(type)) return {};
        const bool owner_byref_like = types::is_byref_like(table, type);
        const auto& stack = layouts.stack(type);
        const auto& owner = stack.layout;
        const auto& offsets = owner.field_offsets();
        if (owner.kind() != types::StorageKind::Value || offsets.empty() || offsets.size() > 64 ||
            owner.rule() == types::LayoutRule::Explicit) return {};
        if (!owner_byref_like && !stack.borrow_offsets.empty()) return {};
        charge(offsets.size());
        const auto fields = table.instance_fields(type);
        if (fields.size() != offsets.size()) return {};
        const auto& roots = owner.reference_offsets();
        const auto& borrows = stack.borrow_offsets;
        il::WriteField result{};
        bool found = false;
        std::vector<std::uint32_t> order;
        for (std::uint32_t i = 0; i < fields.size(); ++i) {
            const auto& member = table.field(fields[i]);
            if (member.owner != type || !stack_field(member.value, owner_byref_like)) return {};
            order.push_back(i);
            const auto& part_stack = layouts.stack(member.value);
            const auto& part = part_stack.layout;
            std::uint32_t span = 1;
            if (part.kind() == types::StorageKind::Value) {
                const auto child = describe(member.value, 0, depth + 1);
                span = child.count;
                if (child.padded) result.padded = true;
            }
            if (!span || span > 64 - result.count) return {};
            if (fields[i] == selected) {
                found = true;
                result.ordinal = result.count;
                result.span = span;
                const auto elem = table.type(member.value).element;
                // Never expose a direct byref field for ldflda projection.
                result.value = elem == 0x10 ? 0u : member.value;
                result.element = elem;
                result.carries_borrow = elem == 0x10 || !part_stack.borrow_offsets.empty();
            }
            result.count += span;
        }
        if (selected && !found) return {};

        // Validate physical ranges, GC reference slots, and stack borrow slots
        // independently of the declaration order. Padding never earns a write witness.
        charge(order.size());
        std::sort(order.begin(), order.end(), [&](std::uint32_t a, std::uint32_t b) {
            return offsets[a] < offsets[b];
        });
        std::uint32_t next = 0;
        std::uint32_t root = 0;
        std::uint32_t borrow = 0;
        for (const auto i : order) {
            const auto& part_stack = layouts.stack(table.field(fields[i]).value);
            const auto& part = part_stack.layout;
            const auto start = offsets[i];
            if (start < next || start > owner.size_bytes() || !part.size_bytes() ||
                part.size_bytes() > owner.size_bytes() - start) return {};
            if (start != next) {
                const auto alignment = (std::min)(owner.alignment_bytes(), part.alignment_bytes());
                if (!next || !alignment || start - next >= alignment || start % alignment) return {};
                result.padded = true;
            }
            for (const auto slot : part.reference_offsets()) {
                charge();
                if (slot >= part.size_bytes() || root >= roots.size() || roots[root++] != start + slot) {
                    return {};
                }
            }
            for (const auto slot : part_stack.borrow_offsets) {
                charge();
                if (slot >= part.size_bytes() || borrow >= borrows.size() || borrows[borrow++] != start + slot) {
                    return {};
                }
            }
            next = start + part.size_bytes();
        }
        if (root != roots.size() || borrow != borrows.size()) return {};
        if (next != owner.size_bytes()) {
            if (order.size() == 1 || owner.size_bytes() - next >= owner.alignment_bytes()) return {};
            result.padded = true;
        }
        if (result.padded && result.count == 64) return {};
        return result;
    }
};

}  // namespace novaclr::prepare::detail

#endif
