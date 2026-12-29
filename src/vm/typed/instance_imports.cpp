#include "vm/typed/instance_imports.h"
#include "vm/typed/imported_static_value.h"
#include "vm/typed/property_signature.h"
#include "vm/typed/static_class_graph.h"
#include "vm/typed/imported_derived.h"
#include "vm/typed/imported_nested.h"
#include "vm/typed/array_identity.h"
#include "vm/typed/array_bind.h"
#include "vm/typed/int_map.h"
#include "vm/typed/observer.h"
#include "vm/typed/generic_field.h"

#include "metadata/generic_constraints.h"
#include "metadata/linked_generic.h"
#include "metadata/type_spec.h"
#include "metadata/user_string.h"
#include "vm/managed_calls.h"
#include "vm/typed/custom_exception.h"
#include "vm/typed/delegate_bind.h"
#include "vm/typed/dispatch.h"
#include "vm/typed/finalization.h"
#include "vm/typed/exception_extra.h"
#include "vm/typed/frame_map.h"
#include "vm/typed/generic.h"
#include "vm/typed/linked_list_item.h"
#include "vm/typed/linked_list_add.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/linked_method_spec.h"
#include "vm/typed/list_value.h"
#include "vm/typed/local_int_cursor.h"

#include <algorithm>
#include <optional>
#include <set>
#include <utility>

namespace novaclr::vm::typed {
namespace {

constexpr uint32_t rid_mask = 0x00ffffffu;

[[noreturn]] void invalid(const char* reason, int32_t status = 5) {
    throw metadata::ParseError{status, 0, reason};
}

uint32_t end_row(const Module& module, uint32_t owner, uint32_t table) {
    const auto row = owner & rid_mask;
    return row == module.tables.count(2) ? module.tables.count(table) + 1 :
        module.tables.get(2, row + 1, table == 4 ? 4 : 5);
}

// These scalar slots contain no image-relative tokens. Comparing arbitrary
// blobs would conflate different TypeDef/TypeRef RIDs in two images.
bool plain_slot(uint8_t tag) {
    return tag == 8 || tag == 10 || tag == 12 || tag == 13 || tag == 14 || tag == 28;
}

// Encode a method signature using canonical caller-side identities for
// imported classes/interfaces and standard generic delegate families.
template <class ResolveClass>
std::vector<uint8_t> rich_signature_key(const Module& module, uint32_t token,
                                        ResolveClass&& resolve_class,
                                        bool& has_delegate, bool& has_object) {
    has_delegate = false;
    has_object = false;
    const bool reference = token >> 24 == 10;
    const auto blob = module.tables.blob(module.tables.get(reference ? 10 : 6, token & rid_mask,
                                                           reference ? 2 : 4));
    if (blob.size < 3 || blob.size > 256) return {};
    const auto* bytes = module.image.bytes.data() + blob.offset;
    if ((bytes[0] != 0 && bytes[0] != 0x20) || bytes[1] > 32) return {};
    Shape reader(module, blob);
    if (!reader.take({bytes[0], bytes[1]})) return {};
    std::vector<uint8_t> key(bytes, bytes + 2);
    const auto append_u32 = [&](uint32_t value) {
        key.push_back(static_cast<uint8_t>(value >> 24));
        key.push_back(static_cast<uint8_t>(value >> 16));
        key.push_back(static_cast<uint8_t>(value >> 8));
        key.push_back(static_cast<uint8_t>(value));
    };
    const auto class_slot = [&](bool allow_exception) -> bool {
        if (!reader.take({0x12})) return false;
        uint32_t target = 0;
        auto probe = reader;
        if (probe.type_ref(target)) {
            if (!reader.type_ref(target)) return false;
            if (allow_exception && !bytes[0]) {
                if (runtime_type(module, target & rid_mask, "Exception")) {
                    key.push_back(0xfe);
                    key.push_back(1);
                    return true;
                }
                if (runtime_type(module, target & rid_mask, "ExceptionDispatchInfo",
                                 "System.Runtime.ExceptionServices")) {
                    key.push_back(0xfe);
                    key.push_back(2);
                    return true;
                }
            }
        } else if (!reader.type_def(target)) {
            return false;
        }
        const uint32_t canonical = resolve_class(target);
        if (!canonical) return false;
        key.push_back(0xfd);
        append_u32(canonical);
        has_object = true;
        return true;
    };
    for (uint8_t i = 0; i <= bytes[1]; ++i) {
        if (!reader.remaining()) return {};
        const auto tag = bytes[blob.size - reader.remaining()];
        key.push_back(tag);
        if ((plain_slot(tag) || tag == 2 || (!i && tag == 1)) && reader.take({tag})) continue;
        if (tag == 0x12) {
            if (!class_slot(i != 0)) return {};
            continue;
        }
        uint32_t owner = 0;
        if (!reader.take({0x15, 0x12}) || !reader.type_ref(owner) || !reader.remaining()) return {};
        const auto arity = bytes[blob.size - reader.remaining()];
        const auto family = delegate_family(module, owner, arity);
        const bool supported_family =
            family == DelegateFamily::Func || family == DelegateFamily::Action ||
            family == DelegateFamily::Converter || family == DelegateFamily::Comparison ||
            family == DelegateFamily::Predicate || family == DelegateFamily::Event;
        if (!supported_family || !reader.take({arity}) || arity > reader.remaining()) return {};
        key.push_back(static_cast<uint8_t>(family));
        key.push_back(arity);
        for (uint8_t j = 0; j < arity; ++j) {
            if (!reader.remaining()) return {};
            const auto element = bytes[blob.size - reader.remaining()];
            key.push_back(element);
            if (element == 0x12) {
                if (!class_slot(i != 0 && family == DelegateFamily::Func && j + 1 < arity)) return {};
            } else if (element == 2 && family == DelegateFamily::Func && j + 1 == arity && reader.take({2})) {
                continue;
            } else if (element == 0x1d &&
                       (family == DelegateFamily::Func || family == DelegateFamily::Converter) &&
                       reader.take({0x1d, 8})) {
                key.push_back(8);
            } else if ((element != 8 && element != 14 && element != 28) || !reader.take({element})) {
                return {};
            }
        }
        has_delegate = true;
    }
    if ((!has_delegate && !has_object) || !reader.end()) return {};
    return key;
}

template <class ResolveClass>
std::vector<uint8_t> canonical_delegate_blob_key(const Module& module, size_t start, size_t max_len,
                                                 bool exact_end, ResolveClass&& resolve_class,
                                                 size_t* consumed = nullptr) {
    if (start >= module.image.bytes.size() || max_len < 5) return {};
    const size_t limit = std::min(max_len, module.image.bytes.size() - start);
    const auto* bytes = module.image.bytes.data() + start;
    Shape reader(module, {start, limit});
    uint32_t owner = 0;
    if (!reader.take({0x15, 0x12}) || !reader.type_ref(owner) || !reader.remaining()) return {};
    const auto arity = bytes[limit - reader.remaining()];
    const auto family = delegate_family(module, owner, arity);
    const bool supported_family =
        family == DelegateFamily::Func || family == DelegateFamily::Action ||
        family == DelegateFamily::Converter || family == DelegateFamily::Comparison ||
        family == DelegateFamily::Predicate || family == DelegateFamily::Event;
    if (!supported_family || !reader.take({arity}) || arity > reader.remaining()) return {};
    std::vector<uint8_t> key;
    key.push_back(static_cast<uint8_t>(family));
    key.push_back(arity);
    const auto append_u32 = [&](uint32_t value) {
        key.push_back(static_cast<uint8_t>(value >> 24));
        key.push_back(static_cast<uint8_t>(value >> 16));
        key.push_back(static_cast<uint8_t>(value >> 8));
        key.push_back(static_cast<uint8_t>(value));
    };
    for (uint8_t j = 0; j < arity; ++j) {
        if (!reader.remaining()) return {};
        const auto element = bytes[limit - reader.remaining()];
        key.push_back(element);
        if (element == 0x12) {
            if (!reader.take({0x12})) return {};
            uint32_t target = 0;
            auto probe = reader;
            if (probe.type_ref(target)) {
                if (!reader.type_ref(target)) return {};
                if (family == DelegateFamily::Func && j + 1 < arity) {
                    if (runtime_type(module, target & rid_mask, "Exception")) {
                        key.push_back(0xfe);
                        key.push_back(1);
                        continue;
                    }
                    if (runtime_type(module, target & rid_mask, "ExceptionDispatchInfo",
                                     "System.Runtime.ExceptionServices")) {
                        key.push_back(0xfe);
                        key.push_back(2);
                        continue;
                    }
                }
            } else if (!reader.type_def(target)) {
                return {};
            }
            const uint32_t canonical = resolve_class(target);
            if (!canonical) return {};
            key.push_back(0xfd);
            append_u32(canonical);
        } else if (element == 2 && family == DelegateFamily::Func && j + 1 == arity && reader.take({2})) {
            continue;
        } else if (element == 0x1d &&
                   (family == DelegateFamily::Func || family == DelegateFamily::Converter) &&
                   reader.take({0x1d, 8})) {
            key.push_back(8);
        } else if ((element != 8 && element != 14 && element != 28) || !reader.take({element})) {
            return {};
        }
    }
    if (exact_end && !reader.end()) return {};
    if (consumed) *consumed = limit - reader.remaining();
    return key;
}

template <class ResolveCallerClass>
uint32_t match_caller_delegate(const Module& caller, const std::vector<uint8_t>& target_key,
                               ResolveCallerClass&& resolve_caller) {
    if (target_key.empty()) return 0;
    const auto& tables = caller.tables;
    const auto& bytes = caller.image.bytes;
    for (uint32_t rid = 1; rid <= tables.count(27); ++rid) {
        const auto blob = tables.blob(tables.get(27, rid, 0));
        if (canonical_delegate_blob_key(caller, blob.offset, blob.size, true, resolve_caller) == target_key)
            return 0x1b000000u | rid;
    }
    for (uint32_t row = 1; row <= tables.count(43); ++row) {
        const auto blob = tables.blob(tables.get(43, row, 1));
        if (blob.size >= 7 && bytes[blob.offset] == 0x0a && bytes[blob.offset + 1] == 1 &&
            canonical_delegate_blob_key(caller, blob.offset + 2, blob.size - 2, true, resolve_caller) == target_key)
            return embedded_delegate_tag | row;
    }
    constexpr uint32_t sources[4][2] = {{10, 2}, {17, 0}, {6, 4}, {4, 2}};
    for (const auto& src : sources) {
        const uint32_t count = tables.count(src[0]);
        for (uint32_t row = 1; row <= count; ++row) {
            const auto blob = tables.blob(tables.get(src[0], row, src[1]));
            if (blob.size < 5 || blob.offset + blob.size > bytes.size()) continue;
            for (size_t off = 0; off + 5 <= blob.size; ++off) {
                if (bytes[blob.offset + off] != 0x15 || bytes[blob.offset + off + 1] != 0x12) continue;
                size_t consumed = 0;
                if (canonical_delegate_blob_key(caller, blob.offset + off, blob.size - off, false,
                                                resolve_caller, &consumed) == target_key) {
                    return inline_delegate_key(caller, blob.offset + off, blob.offset + off + consumed);
                }
            }
        }
    }
    return 0;
}

std::vector<uint8_t> callback_signature(const Module& module, uint32_t token) {
    bool has_delegate = false;
    bool has_object = false;
    return rich_signature_key(module, token, [&](uint32_t target) -> uint32_t {
        const auto found = module.classes.find(target);
        if (found == module.classes.end()) return 0;
        const auto& info = found->second;
        if (info.value_type || info.generic || info.delegate) return 0;
        return target;
    }, has_delegate, has_object);
}

// A by-value EDI parameter is allowed only on an already matched callback
// contract. Keep the normal MemberRef and storage restrictions intact.
Signature callback_reference(const Module& module, uint32_t token, Signature bound) {
    if (std::find(bound.parameters.begin(), bound.parameters.end(), Type{Kind::ExceptionDispatch}) ==
        bound.parameters.end()) return module.signature(token);
    const auto tree = metadata::read_method_signature(module.pe, module.tables, token);
    const auto& slots = tree.signature.children;
    if (slots.size() != bound.parameters.size() + 1) invalid("invalid callback signature", 3);
    for (size_t i = 0; i < slots.size(); ++i) {
        auto& item = i ? bound.parameters[i - 1] : bound.result;
        if (item.kind == Kind::Exception || item.kind == Kind::ExceptionDispatch) {
            const auto local = module.type(slots[i].type_token);
            if (local.kind != item.kind) invalid("inconsistent callback handle", 3);
            item = local;
        } else if (item.kind == Kind::Delegate) {
            const auto limit = i + 1 < slots.size() ? slots[i + 1].file_offset :
                tree.origin.signature.offset + tree.origin.signature.size;
            item = delegate_spec(module, slots[i].file_offset, limit);
            Signature invocation;
            if (item.kind != Kind::Delegate || !delegate_invocation(module, item.token, invocation))
                invalid("unsupported callback delegate type");
        }
    }
    return bound;
}

bool plain_signature(const Module& module, const Method& method) {
    if (method.parameter_count > 64 || method.signature_size != 3u + method.parameter_count) return false;
    const auto* signature = module.image.bytes.data() + method.signature_offset;
    return signature[0] == method.calling_convention && signature[1] == method.parameter_count &&
        (signature[2] == 1 || plain_slot(signature[2])) &&
        std::all_of(signature + 3, signature + method.signature_size, plain_slot);
}

// A static delegate may carry an exception or EDI handle by value.
// Resolve each local TypeRef before comparing signatures across images.
Type exception_argument(const Module& module, uint32_t token) {
    const bool member = token >> 24 == 10;
    const auto blob = module.tables.blob(module.tables.get(member ? 10 : 6, token & rid_mask,
                                                          member ? 2 : 4));
    Shape shape(module, blob);
    if (!shape.take({0, 1, 8, 0x12})) return {};
    uint32_t error = 0;
    if (shape.runtime("Exception", "System", &error))
        return shape.end() ? Type{Kind::Exception, error} : Type{};
    if (shape.runtime("ExceptionDispatchInfo", "System.Runtime.ExceptionServices") && shape.end())
        return {Kind::ExceptionDispatch};
    return {};
}

bool plain_method(const Module& module, const Method& method, bool address, bool callback,
                  const Signature* contract = nullptr) {
    const bool is_static = (method.flags & 0x10u) != 0;
    const auto convention = is_static ? 0u : 0x20u;
    Signature list_slots;
    const bool list = is_static && !address && !callback && !contract &&
                      imported_list_signature(module, method.token, list_slots);
    if (is_static && ((!address && !callback && !list) || !linked_static_body(method))) return false;
    if (method.flags & 0x0400u) {
        if (address || callback || is_static || (method.flags & 0x60u) != 0x40u || method.rva || method.il_size ||
            !module.classes.at(module.owners.at(method.token)).abstract) return false;
    } else if (!method.il_size) return false;
    if (method.parameter_count > 64 ||
        method.calling_convention != convention ||
        (method.has_sections && !is_static && (callback || contract ||
         (address && ((method.flags & 7u) != 6 || !module.classes.at(module.owners.at(method.token)).sealed)) ||
         (method.flags & 0x40u) || method.name == ".ctor")) ||
        (method.impl_flags & 0x27u) || (method.flags & 0x2000u) ||
        ((method.flags & 0x40u) && (is_static || callback || method.name == ".ctor"))) return false;
    if (contract) {
        if (is_static || callback || address || !(method.flags & 0x40u)) return false;
        const auto actual = module.signature(method.token);
        return actual.instance && actual.result == contract->result && actual.parameters == contract->parameters;
    }
    if (callback) return !callback_signature(module, method.token).empty();
    const bool receiver_list = !is_static && !address && method.name != ".ctor" &&
        !(method.flags & 0x40u) && imported_list_instance(module, method.token, {}, list_slots);
    return list || receiver_list || plain_signature(module, method) ||
           (is_static && address && exception_argument(module, method.token) != Type{});
}

// A CLASS in a FieldDef is relative to its own PE. Project only an exact
// local definition already resolved as a public class by the caller.
uint32_t reference_field(const Module& module, uint32_t token,
                         const std::map<uint32_t, uint32_t>& types) {
    Shape shape(module, module.tables.blob(module.tables.get(4, token & rid_mask, 2)));
    uint32_t definition = 0;
    const bool vector = shape.take({6, 0x1d, 0x12});
    if ((!vector && !shape.take({6, 0x12})) || !shape.type_def(definition) || !shape.end()) return 0;
    const auto found = types.find(definition);
    if (found == types.end() || found->second >> 24 != 1) return 0;
    return vector ? imported_vector(found->second).token : found->second;
}

bool plain_field(const Module& module, uint32_t token) {
    const auto blob = module.tables.blob(module.tables.get(4, token & rid_mask, 2));
    if (blob.size != 2 || module.image.bytes[blob.offset] != 6) return false;
    const auto tag = module.image.bytes[blob.offset + 1];
    return (tag >= 2 && tag <= 14) || tag == 28;
}

bool same_signature(const Module& caller, uint32_t member, const Module& target,
                    uint32_t row, uint32_t table) {
    const auto from = caller.tables.blob(caller.tables.get(10, member & rid_mask, 2));
    const auto to = target.tables.blob(target.tables.get(table, row, table == 4 ? 2 : 4));
    return from.size == to.size && from.size <= 67 &&
           std::equal(caller.image.bytes.data() + from.offset,
                      caller.image.bytes.data() + from.offset + from.size,
                      target.image.bytes.data() + to.offset);
}

bool ordinary(const Class& type, bool source_layout = false) {
    return !(type.attributes & 0x1038u) && !type.is_interface && !type.generic && !type.value_type &&
           !type.delegate && type.handle_base == HandleBase::None &&
           std::all_of(type.interfaces.begin(), type.interfaces.end(), [source_layout](uint32_t key) {
               return key >> 24 == 1 || key >> 24 == 27 || (source_layout && key >> 24 == 2);
           });
}

bool importable_value(const Module& module, uint32_t owner, bool nested = false) {
    const auto found = module.classes.find(owner);
    if (found == module.classes.end()) return false;
    const auto& type = found->second;
    const auto layout = type.attributes & 0x18u;
    const auto visibility = type.attributes & 7u;
    return type.value_type && type.sealed && !type.abstract && !type.generic &&
           !type.is_interface && !type.initializer && !type.enclosing &&
           (nested ? visibility <= 1u : visibility == 1u) &&
           (layout == 0x08u || layout == 0x10u) &&
           !module.classes.at(0x02000001u).initializer;
}

bool signature_has_value(const Signature& signature) {
    const auto is_value = [](Type t) {
        return t.kind == Kind::Struct || t.kind == Kind::StructAddress || t.kind == Kind::StructArray;
    };
    if (is_value(signature.result)) return true;
    return std::any_of(signature.parameters.begin(), signature.parameters.end(), is_value);
}

bool value_type_opcode(uint32_t op) {
    return op == 0x70 || op == 0x71 || op == 0x74 || op == 0x75 || op == 0x79 || op == 0x81 ||
           op == 0x8c || op == 0x8d || op == 0x8f || op == 0xa3 || op == 0xa4 || op == 0xa5 ||
           op == 0xfe15 || op == 0xfe1c;
}

bool value_array_extension(const Call& call) {
    if (call.builtin != Builtin::ArrayExtension) return false;
    const auto op = static_cast<ArrayOp>(call.id);
    return op == ArrayOp::MatrixCtor || op == ArrayOp::MatrixGet || op == ArrayOp::MatrixSet ||
           op == ArrayOp::MatrixAddress || op == ArrayOp::Copy || op == ArrayOp::Clone ||
           matrix_dimension(op);
}

bool value_indirect_or_array_opcode(uint32_t op) {
    return (op >= 0x46 && op <= 0x57) || op == 0xdf || op == 0x8e || (op >= 0x90 && op <= 0xa2);
}

void charge_members(size_t& remaining, uint32_t first, uint32_t end) {
    if (end < first || end - first > remaining) invalid("imported member search limit", 7);
    remaining -= end - first;
}

bool importable(const Module& module, uint32_t owner, size_t& remaining) {
    for (size_t depth = 0; depth < 64 && owner >> 24 == 2; ++depth) {
        const auto& type = module.classes.at(owner);
        if (!depth && type.abstract && type.sealed)
            return ordinary(type) && type.extends_object && !type.initializer &&
                   (type.attributes & 7u) == 1 && !type.enclosing;
        if (!type.instance_supported || !ordinary(type, true) || type.initializer ||
            (type.attributes & 7u) != 1 || type.enclosing || (type.abstract && type.sealed)) return false;
        const auto end = end_row(module, owner, 6);
        const auto first = module.tables.get(2, owner & rid_mask, 5);
        charge_members(remaining, first, end);
        for (auto row = first; row < end; ++row) {
            const auto& method = module.image.methods.at(row - 1);
            if (method.name == "Finalize" && (method.flags & 0x40u)) return false;
        }
        if (type.extends_object) return true;
        owner = type.base;
    }
    return false;
}

bool internal_access(const Module& module, uint32_t caller, uint32_t token) {
    const auto flags = token >> 24 == 4 ? module.tables.get(4, token & rid_mask, 0)
                                        : module.image.methods.at((token & rid_mask) - 1).flags;
    const auto access = flags & 7u;
    const auto declaring = module.owners.at(token);
    if (!access || access == 7) return false;
    if (caller == declaring || access == 3 || access == 5 || access == 6) return true;
    // Family access to a base constructor is additionally constrained to
    // uninitialized this by the verifier. Reject other implicit family grants.
    return (access == 2 || access == 4) && token >> 24 == 6 &&
           module.image.methods.at((token & rid_mask) - 1).name == ".ctor" &&
           module.classes.at(caller).base == declaring;
}

uint32_t resolve_field(const Module& caller, uint32_t member, const Module& source, uint32_t definition,
                       const std::map<uint32_t, uint32_t>& types, size_t& remaining, bool allow_family = false) {
    const auto name = caller.tables.string(caller.tables.get(10, member & rid_mask, 1));
    const auto end = end_row(source, definition, 4);
    uint32_t token = 0;
    const auto first = source.tables.get(2, definition & rid_mask, 4);
    charge_members(remaining, first, end);
    Shape signature(caller, caller.tables.blob(caller.tables.get(10, member & rid_mask, 2)));
    uint32_t target = 0;
    const bool vector = signature.take({6, 0x1d, 0x12});
    if ((vector || signature.take({6, 0x12})) && (!signature.type_ref(target) || !signature.end()))
        invalid("unsupported imported reference signature");
    if (vector) target = imported_vector(target).token;
    for (auto row = first; row < end; ++row) {
        if (name != source.tables.string(source.tables.get(4, row, 1))) continue;
        const auto candidate = 0x04000000u | row;
        if (target ? reference_field(source, candidate, types) != target :
                     !same_signature(caller, member, source, row, 4)) continue;
        if (token) invalid("ambiguous imported field", 4);
        token = 0x04000000u | row;
    }
    if (!token) invalid("missing imported field", 4);
    const auto access = source.tables.get(4, token & rid_mask, 0) & 7u;
    if (access != 6 && !(allow_family && (access == 4 || access == 5)))
        invalid("inaccessible imported field", 3);
    return token;
}


// Only a value-local address, constrained IDisposable.Dispose and
// endfinally are accepted here. The frame verifier checks the protected
// edges and the actual stack receiver against this image's local signature.
bool list_cleanup(const Module& module, const Function& fn, const Handler& handler) {
    if (handler.handler_end > fn.code.size() || handler.handler_end - handler.handler != 3) return false;
    const auto& load = fn.code[handler.handler];
    const auto& dispose = fn.code[handler.handler + 1];
    Call target;
    return (load.op == 0x12 || load.op == 0xfe0d) && load.operand < fn.locals.size() &&
           fn.locals[load.operand] == Type{Kind::IntListEnumerator} &&
           dispose.op == 0x6f && dispose.constraint &&
           bind_imported_list_cursor(module, fn, dispose.operand, dispose.constraint, target) &&
           fn.code[handler.handler + 2].op == 0xdc;
}

// Follow only the local part of a chain. A TypeRef must subsequently
// resolve in this same module, never by matching a name or a raw RID.
uint32_t declared_base(const Module& source, uint32_t type) {
    for (size_t depth = 0; depth < 64 && type >> 24 == 2; ++depth) {
        const auto& current = source.classes.at(type);
        if (current.extends_object || current.generic || current.is_interface || current.value_type ||
            current.delegate || (depth && current.sealed)) return 0;
        type = current.base;
    }
    return type >> 24 == 1 ? type : 0;
}

bool external_exception_parent(const Module& source, uint32_t type, ManagedCalls& dependencies,
                               const std::map<std::string_view, uint32_t>& roots) {
    const auto base = declared_base(source, type);
    if (!base || roots.empty()) return false;
    uint32_t definition = 0;
    const Module* parent = nullptr;
    try {
        parent = dependencies.instance_class(source, base, definition);
    } catch (const metadata::ParseError& error) {
        if (error.status == 4 || error.status == 5) return false;
        throw;
    }
    if (!parent || parent->classes.at(definition).sealed) return false;
    const auto root = exception_base(*parent, definition);
    const auto* name = root ? framework_exception_name(*parent, root) : nullptr;
    return name && roots.count(name);
}

int exception_parameters(Shape shape, uint32_t* error = nullptr) {
    if (shape.end({0x20, 0, 1})) return 0;
    if (shape.end({0x20, 1, 1, 0x0e})) return 1;
    return shape.take({0x20, 2, 1, 0x0e, 0x12}) && shape.runtime("Exception", "System", error) &&
           shape.end() ? 2 : -1;
}

const Method& exception_definition(const Module& source, uint32_t owner, int count, size_t& remaining) {
    const auto first = source.tables.get(2, owner & rid_mask, 5);
    const auto last = end_row(source, owner, 6);
    charge_members(remaining, first, last);
    const Method* target = nullptr;
    for (auto i = first; i < last; ++i) {
        const auto& method = source.image.methods.at(i - 1);
        if (method.name != ".ctor" ||
            exception_parameters(Shape(source, {method.signature_offset, method.signature_size})) != count) continue;
        if (target) invalid("ambiguous imported exception constructor", 4);
        target = &method;
    }
    if (!target) invalid("missing imported exception constructor", 4);
    return *target;
}

// An application exception can be named only by the callee. Keep its
// TypeRef for checking the source frame and its resolved identity for the
// outer plan. A raw MemberRef RID is meaningful only in the source image.
struct ExceptionReference {
    uint32_t local = 0;
    uint32_t projected = 0;
};

ExceptionReference exception_reference(const Module& source, uint32_t member,
                                       const InstanceBindings& bindings) {
    if (member >> 24 != 10) return {};
    const auto parent = source.tables.get(10, member & rid_mask, 0);
    if ((parent & 7u) != 1) return {};
    const auto local = 0x01000000u | (parent >> 3);
    const auto projected = bindings.project(source.image, local);
    if (!projected || !exception_base(source, local)) return {};
    return {local, projected};
}

bool ordinary_instruction(uint32_t op) {
    // No token-bearing instructions outside the checked call and field cases.
    return op <= 0x23 || op == 0x25 || op == 0x26 || (op >= 0x2a && op <= 0x45) ||
           (op >= 0x58 && op <= 0x6e) || op == 0x76 || op == 0x7a || (op >= 0x82 && op <= 0x8b) ||
           (op >= 0xb3 && op <= 0xba) || (op >= 0xd1 && op <= 0xdb) || op == 0xe0 ||
           (op >= 0xfe01 && op <= 0xfe05) || (op >= 0xfe09 && op <= 0xfe0e);
}

bool valid_constructed_override(const Method& method);

}  // namespace

#include "vm/typed/instance_variance.inc"
#include "vm/typed/instance_generic.inc"
#include "vm/typed/imported_reference.inc"

#include "vm/typed/imported_instance.inc"
#include "vm/typed/imported_generic.inc"
#include "vm/typed/imported_derived.inc"
#include "vm/typed/imported_list.inc"

InstanceImports::InstanceImports(const Module& caller, ManagedCalls& dependencies) : module_(caller) {
    auto& templates = templates_;
    std::map<uint32_t, Owner> deferred_exceptions;
    std::map<const Module*, std::set<uint32_t>> definitions;
    // A caller may name both the old facade and the new assembly. Use
    // its first resolved TypeRef for all aliases of the same definition.
    std::map<const Module*, std::map<uint32_t, uint32_t>> array_aliases;
    if (caller.tables.count(1) > 65536) return;
    std::map<std::string_view, uint32_t> roots;
    for (uint32_t rid = 1; rid <= caller.tables.count(1); ++rid) {
        const auto token = 0x01000000u | rid;
        if (const auto* name = framework_exception_name(caller, token)) roots.emplace(name, token);
    }
    // Give each definition a single plan identity. First reserve all caller
    // TypeRefs, then assign private keys to ancestors with no visible TypeRef.
    for (uint32_t rid = 1; rid <= caller.tables.count(1); ++rid) {
        const auto key = 0x01000000u | rid;
        uint32_t type = 0;
        const Module* source = nullptr;
        try {
            source = dependencies.static_field_class(caller, key, type);
            if (source && source->classes.at(0x02000001u).initializer) {
                // Only static roots have a module guard. Keep these layouts
                // out of passive array and ordinary method resolution.
                if (!static_class_graph::supported(source->classes.at(type))) continue;
            } else {
                uint32_t element = type;
                const auto* target = source ? source : dependencies.array_class(caller, key, element);
                if (target && vector_reference_argument(target->classes, element)) {
                    if (elements_.size() >= 1024) invalid("array import limit", 7);
                    const auto canonical = array_aliases[target].emplace(element, key).first->second;
                    elements_.emplace(key, ImportedClosure::Element{target, element, canonical});
                }
            }
        } catch (const metadata::ParseError& e) {
            if (e.status == 4 || e.status == 5) continue; // Unresolved or unrelated TypeRef.
            throw;
        }
        if (!source || source->tables.count(2) > 65535 || source->tables.count(4) > 65535) continue;
        const bool generic = source->classes.at(type).generic;
        if (!generic && source->classes.at(type).is_interface) {
            if (!contracts_) contracts_ = std::make_shared<Contracts>(dependencies, member_budget_);
            contracts_->request_named(module_, key, *source, type);
            continue;
        }
        const auto root = generic ? 0 : exception_base(*source, type);
        const auto* base = root ? framework_exception_name(*source, root) : nullptr;
        const bool value_type = !generic && !root && importable_value(*source, type);
        bool deferred = false;
        if (root) {
            const auto& cls = source->classes.at(type);
            if (!base || !roots.count(base) || (cls.attributes & 7u) != 1 || cls.enclosing) continue;
        } else if (!generic && !value_type && !importable(*source, type, member_budget_)) {
            if (!external_exception_parent(*source, type, dependencies, roots)) continue;
            deferred = true;
        }
        const auto scope = caller.tables.get(1, rid, 0) >> 2;
        if (scope > 255) continue;
        auto& foreign = images_[source];
        foreign.module = source;
        if (!foreign.scope_id) foreign.scope_id = scope;
        foreign.scope.image = &source->image;
        if (root) foreign.types.emplace(root, roots.at(base));
        if (generic) {
            // As for ordinary imports, do not assign a second identity to
            // an alias TypeRef for the same definition.
            if (!definitions[source].insert(type).second) continue;
            templates.emplace(key, Owner{&foreign, type});
        } else if (value_type) {
            if (!foreign.types.emplace(type, key).second) continue;
            bindings_.projections_[&source->image].emplace(type, key);
            value_owners_.emplace(key, Owner{&foreign, type});
            auto info = source->classes.at(type);
            info.base = 0;
            info.instance_supported = false;
            info.interfaces.clear();
            module_.classes.emplace(key, std::move(info));
        } else {
            if (!foreign.types.emplace(type, key).second) continue;
            if (deferred) {
                // Reserve every visible leaf before projecting its ancestors.
                // The parent TypeRef is bound in index_exceptions below.
                deferred_exceptions.emplace(key, Owner{&foreign, type});
            } else {
                bindings_.projections_[&source->image].emplace(type, key);
                owners_.emplace(key, Owner{&foreign, type});
            }
        }
        if (owners_.size() + value_owners_.size() + templates.size() + deferred_exceptions.size() > 1024 ||
            images_.size() > 64)
            invalid("instance import limit", 7);
    }
    for (const auto& item : owners_) project_class(*item.second.foreign, item.second.definition);

    if (!templates.empty()) {
        // A closed receiver can implement an interface from a third image.
        // Resolve its declaration before projecting constructor signatures.
        if (!contracts_) contracts_ = std::make_shared<Contracts>(dependencies, member_budget_);
        project_instances();
        index_list_owners(templates);
        project_derived();
    }

    // Only the previously unresolved base edge may change eligibility. Preserve
    // independent ClassLayout/FieldLayout exclusions from Module construction.
    std::set<uint32_t> excluded;
    for (uint32_t row = 1; row <= caller.tables.count(15); ++row)
        excluded.insert(0x02000000u | caller.tables.get(15, row, 2));
    for (uint32_t row = 1; row <= caller.tables.count(16); ++row)
        excluded.insert(caller.owners.at(0x04000000u | caller.tables.get(16, row, 1)));
    for (const auto& item : caller.classes) {
        if (item.second.instance_supported) continue;
        auto token = item.first;
        bool projected_chain = true;
        for (size_t depth = 0; depth < 64; ++depth) {
            const auto& type = caller.classes.at(token);
            if (!ordinary(type, true) || excluded.count(token)) break;
            if (type.abstract || type.initializer || !type.interfaces.empty() || (depth && type.sealed))
                projected_chain = false;
            token = type.base;
            if (token >> 24 == 2) continue;
            if ((token >> 24) == 27 && projected_chain) {
                const auto base = specs_.find(token & rid_mask);
                if (base == specs_.end() || module_.classes.at(base->second).sealed) break;
                token = base->second;
                // Only rewrite the TypeSpec edge. Descendants must keep their
                // local parent so final, hidden and inherited slots stay distinct.
                if (!depth) module_.classes.at(item.first).base = token;
            }
            if (owners_.count(token) && module_.classes.at(token).instance_supported && !module_.classes.at(token).sealed)
                module_.classes.at(item.first).instance_supported = true;
            break;
        }
    }
    index_contracts(dependencies);
    if (!roots.empty()) {
        // Allocate transitive image scopes deterministically, after all
        // AssemblyRef rows. A callee may be the only one naming the class.
        uint32_t scope = caller.tables.count(35);
        std::map<uint32_t, Foreign*> order;
        for (auto& item : images_) order.emplace(item.second.scope_id, &item.second);
        for (const auto& item : order) index_exceptions(*item.second, dependencies, roots, scope);
    }
    for (const auto& [key, owner] : deferred_exceptions) {
        auto& foreign = *owner.foreign;
        const auto definition = owner.definition;
        if (!foreign.exception_view || !exception_base(*foreign.exception_view, definition)) {
            foreign.types.erase(definition);
            continue;
        }
        if (owners_.size() + templates.size() >= 1024) invalid("exception type limit", 7);
        project_class(foreign, definition);
        if (!exception_base(module_, key)) invalid("unresolved projected exception base");
        bindings_.projections_[&foreign.module->image].emplace(definition, key);
        owners_.emplace(key, owner);
    }
}

// Resolve a filter in its own assembly, then project to the same identities
// used by the outer caller. A Class in the registry is never modified.
void InstanceImports::index_exceptions(Foreign& foreign, ManagedCalls& dependencies,
                                       const std::map<std::string_view, uint32_t>& entry_roots,
                                       uint32_t& scope) {
    const auto& source = *foreign.module;
    std::map<uint32_t, uint32_t> refs;
    std::map<std::string_view, uint32_t> roots;
    charge_members(member_budget_, 0, source.tables.count(1));
    for (uint32_t rid = 1; rid <= source.tables.count(1); ++rid) {
        const auto local = 0x01000000u | rid;
        if (const auto* name = framework_exception_name(source, local)) {
            roots.emplace(name, local);
            continue;
        }
        uint32_t definition = 0;
        const Module* target = nullptr;
        try {
            target = dependencies.instance_class(source, local, definition);
        } catch (const metadata::ParseError& e) {
            if (e.status == 4 || e.status == 5) continue;
            throw;
        }
        if (!target || &target->image == &module_.image || target->tables.count(2) > 65535 ||
            target->tables.count(4) > 65535) continue;
        const auto root = exception_base(*target, definition);
        if (!root) continue;
        const auto* name = framework_exception_name(*target, root);
        if (!name || !entry_roots.count(name)) continue;
        auto key = bindings_.project(target->image, definition);
        if (!key) {
            if (!images_.count(target) && (scope >= 255 || images_.size() >= 64))
                invalid("exception import limit", 7);
            auto& owner = images_[target];
            if (!owner.scope_id) {
                owner.scope_id = ++scope;
                owner.module = target;
                owner.scope.image = &target->image;
            }
            owner.types.emplace(root, entry_roots.at(name));
            project_class(owner, definition);
            key = owner.types.at(definition);
            if (owners_.size() >= 1024) invalid("exception type limit", 7);
            owners_.emplace(key, Owner{&owner, definition});
            bindings_.projections_[&target->image].emplace(definition, key);
        }
        refs.emplace(key, local);
    }
    const auto relative = [&](uint32_t key) {
        const auto found = refs.find(key);
        return found != refs.end() ? found->second : 0xe1000000u | (key & rid_mask);
    };
    for (const auto& ref : refs) {
        const auto root = exception_base(module_, ref.first);
        const auto named = roots.find(framework_exception_name(module_, root));
        if (named == roots.end()) continue;
        if (!foreign.exception_view) foreign.exception_view = std::make_unique<Module>(source);
        auto& classes = foreign.exception_view->classes;
        for (auto key = ref.first; key != root; ) {
            auto type = module_.classes.at(key);
            const auto parent = type.base;
            type.base = parent == root ? named->second : relative(parent);
            if (!classes.emplace(relative(key), std::move(type)).second) break;
            key = parent;
        }
        foreign.types.emplace(ref.second, ref.first);
        bindings_.projections_[&source.image].emplace(ref.second, ref.first);
    }
}

void InstanceImports::project_class(Foreign& foreign, uint32_t owner, std::vector<uint32_t>* added) {
    const auto identify = [&](uint32_t token) {
        auto& key = foreign.types[token];
        if (!key) key = 0xe1000000u | (foreign.scope_id << 16) | (token & rid_mask);
        return key;
    };
    while (owner >> 24 == 2) {
        const auto key = identify(owner);
        if (module_.classes.count(key)) break;
        auto type = foreign.module->classes.at(owner);
        // Local interface RIDs belong to the defining module. Rebuild the
        // visible relation from InterfaceImpl during contract projection.
        type.interfaces.clear();
        const auto parent = type.base;
        type.base = type.extends_object ? 0 : identify(parent);
        if (added) {
            if (added->size() >= 1024) invalid("imported interface type limit", 7);
            added->push_back(owner);
        }
        module_.classes.emplace(key, std::move(type));
        owner = parent;
    }
}

uint32_t InstanceImports::project_value(Foreign& foreign, uint32_t definition, Plan* plan) {
    auto found = foreign.types.find(definition);
    uint32_t key = found != foreign.types.end() ? found->second : 0u;
    if (!key) {
        if (!foreign.scope_id || foreign.scope_id > 255 || (definition & rid_mask) > 65535)
            invalid("imported value key limit", 7);
        key = 0xe1000000u | (foreign.scope_id << 16) | (definition & rid_mask);
        foreign.types.emplace(definition, key);
        bindings_.projections_[&foreign.module->image].emplace(definition, key);
        value_owners_.emplace(key, Owner{&foreign, definition});
    }
    if (!module_.classes.count(key)) {
        auto info = foreign.module->classes.at(definition);
        info.base = 0;
        info.instance_supported = false;
        info.interfaces.clear();
        module_.classes.emplace(key, std::move(info));
    }
    if (plan) plan->classes.emplace(key, module_.classes.at(key));
    return key;
}

uint32_t InstanceImports::bind_value_field(Foreign& foreign, uint32_t token, Plan& plan) {
    const auto existing = foreign.fields.find(token);
    if (existing != foreign.fields.end()) return existing->second;
    const auto& source = *foreign.module;
    if ((token >> 24) != 4 || !(token & rid_mask) || (token & rid_mask) > 65535)
        invalid("expected imported value FieldDef", 3);
    const auto owner_def = source.owners.at(token);
    if (!importable_value(source, owner_def, true)) invalid("invalid imported value field owner", 3);
    const auto owner_key = project_value(foreign, owner_def, &plan);
    const auto flags = source.tables.get(4, token & rid_mask, 0);
    if (flags & 0x10u) invalid("static imported value field", 3);
    Field local_field{};
    const auto blob = source.tables.blob(source.tables.get(4, token & rid_mask, 2));
    const auto* bytes = source.image.bytes.data() + blob.offset;
    if (blob.size < 2 || bytes[0] != 6) invalid("invalid imported value field signature", 3);
    const auto shape = metadata::decode_type_spec(bytes + 1, blob.size - 1, blob.offset + 1,
                                                  {source.tables.count(2), source.tables.count(1), 0, 0});
    if (shape.kind == metadata::ElementType::ValueType && (shape.type_token >> 24) == 1 &&
        plan.dependencies) {
        uint32_t child_def = 0;
        const Module* child_mod = nullptr;
        try {
            child_mod = plan.dependencies->static_field_class(source, shape.type_token, child_def);
        } catch (const metadata::ParseError& e) {
            if (e.status != 4 && e.status != 5) throw;
        }
        if (child_mod && importable_value(*child_mod, child_def, true)) {
            if (flags & 0x7140u) invalid("unsupported external nested value field");
            auto& child_foreign = images_[child_mod];
            if (!child_foreign.module) {
                child_foreign.module = child_mod;
                child_foreign.scope.image = &child_mod->image;
                uint32_t next_scope = module_.tables.count(35);
                for (const auto& entry : images_)
                    if (entry.second.scope_id > next_scope) next_scope = entry.second.scope_id;
                if (next_scope >= 255) invalid("imported value scope limit", 7);
                child_foreign.scope_id = next_scope + 1;
            }
            const auto child_key = project_value(child_foreign, child_def, &plan);
            materialize_value_owner(plan, child_foreign, child_def);
            local_field = {{Kind::Struct, shape.type_token}, owner_def, false, (flags & 0x20u) != 0};
            auto projected = local_field;
            projected.owner = owner_key;
            projected.type = {Kind::Struct, child_key};
            projected.definition = token;
            const auto key = imported_static_value::field_tag | (foreign.scope_id << 16) | (token & rid_mask);
            foreign.scope.fields.emplace(token, local_field);
            foreign.fields.emplace(token, key);
            bindings_.fields_.emplace(key, projected);
            plan.fields.emplace(key, projected);
            return key;
        }
    }
    local_field = source.field(token);
    if (local_field.is_static || local_field.owner != owner_def)
        invalid("invalid imported value field", 3);
    auto projected = local_field;
    projected.owner = owner_key;
    projected.definition = token;
    if (projected.type.kind == Kind::Struct && (projected.type.token >> 24) == 2) {
        const auto child_def = projected.type.token;
        if (!importable_value(source, child_def, true))
            invalid("unsupported imported nested value type");
        projected.type.token = project_value(foreign, child_def, &plan);
        materialize_value_owner(plan, foreign, child_def);
    } else if (projected.type.kind == Kind::Object && (projected.type.token >> 24) == 2) {
        const auto child_def = projected.type.token;
        const auto found = foreign.types.find(child_def);
        if (found == foreign.types.end()) {
            if (!importable(source, child_def, member_budget_))
                invalid("unsupported imported value reference field");
            project_class(foreign, child_def);
            const auto cls_key = foreign.types.at(child_def);
            bindings_.projections_[&source.image].emplace(child_def, cls_key);
            owners_.emplace(cls_key, Owner{&foreign, child_def});
            plan.classes.emplace(cls_key, module_.classes.at(cls_key));
        }
        projected.type.token = foreign.types.at(child_def);
    } else if (projected.type.kind == Kind::ObjectArray && projected.type.token) {
        const auto elem_def = local_vector_element(projected.type.token);
        if (!elem_def || !foreign.types.count(elem_def))
            invalid("unsupported imported value vector field");
        projected.type = imported_vector(foreign.types.at(elem_def));
    } else if (projected.type.kind == Kind::Delegate && (projected.type.token >> 24) == 2) {
        invalid("unsupported imported value delegate field");
    } else if (projected.type.kind == Kind::WeakTarget && projected.type.token) {
        invalid("unsupported imported value weak target field");
    }
    if (bindings_.fields_.size() >= 65536) invalid("imported field limit", 7);
    const auto key = imported_static_value::field_tag | (foreign.scope_id << 16) | (token & rid_mask);
    foreign.scope.fields.emplace(token, local_field);
    foreign.fields.emplace(token, key);
    bindings_.fields_.emplace(key, projected);
    plan.fields.emplace(key, projected);
    return key;
}

void InstanceImports::materialize_value_owner(Plan& plan, Foreign& foreign, uint32_t definition) {
    const auto key = project_value(foreign, definition, &plan);
    if (!materialized_values_.insert(key).second) return;
    if (materialized_values_.size() > 256) invalid("imported value type limit", 7);
    const auto& source = *foreign.module;
    if (foreign.scope.classes.empty()) foreign.scope.classes = source.classes;
    if (!foreign.scope.dependencies) foreign.scope.dependencies = plan.dependencies;
    const auto begin = source.tables.get(2, definition & rid_mask, 4);
    const auto end = end_row(source, definition, 4);
    if (end - begin > 64) invalid("imported value field limit", 7);
    charge_members(member_budget_, begin, end);
    for (auto row = begin; row < end; ++row) {
        if (source.tables.get(4, row, 0) & 0x10u) continue;
        bind_value_field(foreign, 0x04000000u | row, plan);
    }
}

bool InstanceImports::materialize_value(Plan& plan, uint32_t key) {
    const auto found = value_owners_.find(key);
    if (found == value_owners_.end()) return false;
    materialize_value_owner(plan, *found->second.foreign, found->second.definition);
    return true;
}

bool InstanceImports::value_field(Plan& plan, Instruction& ins) {
    if (ins.op > 0x7d || (ins.operand >> 24) != 10) return false;
    const auto row = ins.operand & rid_mask;
    if (!row || row > module_.tables.count(10)) return false;
    const auto parent = module_.tables.get(10, row, 0);
    if ((parent & 7u) != 1) return false;
    const auto owner_key = 0x01000000u | (parent >> 3);
    const auto found = value_owners_.find(owner_key);
    if (found == value_owners_.end()) return false;
    auto& foreign = *found->second.foreign;
    const auto& source = *foreign.module;
    const auto definition = found->second.definition;
    materialize_value_owner(plan, foreign, definition);
    const auto name = module_.tables.string(module_.tables.get(10, row, 1));
    const auto sig = module_.tables.blob(module_.tables.get(10, row, 2));
    const auto* sig_bytes = module_.image.bytes.data() + sig.offset;
    if (sig.size < 2 || sig_bytes[0] != 6) invalid("invalid imported value field signature", 3);
    const auto shape = metadata::decode_type_spec(sig_bytes + 1, sig.size - 1, sig.offset + 1,
                                                  {module_.tables.count(2), module_.tables.count(1), 0, 0});
    const auto begin = source.tables.get(2, definition & rid_mask, 4);
    const auto end = end_row(source, definition, 4);
    charge_members(member_budget_, begin, end);
    uint32_t match = 0;
    for (auto frow = begin; frow < end; ++frow) {
        if (source.tables.get(4, frow, 0) & 0x10u) continue;
        if (source.tables.string(source.tables.get(4, frow, 1)) != name) continue;
        const auto ftoken = 0x04000000u | frow;
        const auto fkey = foreign.fields.at(ftoken);
        const auto& projected = plan.fields.at(fkey);
        const auto fblob = source.tables.blob(source.tables.get(4, frow, 2));
        const auto* fbytes = source.image.bytes.data() + fblob.offset;
        if (fblob.size < 2 || fbytes[0] != 6) continue;
        const auto fshape = metadata::decode_type_spec(fbytes + 1, fblob.size - 1, fblob.offset + 1,
                                                       {source.tables.count(2), source.tables.count(1), 0, 0});
        bool same = false;
        if (shape.kind != fshape.kind) {
            same = false;
        } else if (shape.kind == metadata::ElementType::ValueType) {
            same = projected.type.kind == Kind::Struct && projected.type.token == shape.type_token;
        } else if (shape.kind == metadata::ElementType::Class) {
            const auto expected = module_.type(shape.type_token);
            same = projected.type == expected;
        } else if (shape.kind == metadata::ElementType::SzArray && shape.children.size() == 1 &&
                   fshape.children.size() == 1 && shape.children[0].kind == fshape.children[0].kind) {
            const auto ek = shape.children[0].kind;
            if (ek == metadata::ElementType::I4) same = projected.type == Type{Kind::Array};
            else if (ek == metadata::ElementType::Object) same = projected.type == Type{Kind::ObjectArray};
            else if (ek == metadata::ElementType::Class) {
                same = projected.type == imported_vector(shape.children[0].type_token);
            }
        } else {
            same = same_signature(module_, ins.operand, source, frow, 4);
        }
        if (!same) continue;
        if (match) invalid("ambiguous imported value field", 4);
        match = ftoken;
    }
    if (!match) invalid("missing imported value field", 4);
    if ((source.tables.get(4, match & rid_mask, 0) & 7u) != 6)
        invalid("inaccessible imported value field", 3);
    ins.operand = foreign.fields.at(match);
    return true;
}

bool InstanceImports::value_member_signature(const Module& module, uint32_t token, Signature& out,
                                             const Foreign* project_from) const {
    const bool is_ref = (token >> 24) == 10;
    const auto row = token & rid_mask;
    const auto blob = module.tables.blob(module.tables.get(is_ref ? 10 : 6, row, is_ref ? 2 : 4));
    if (blob.size < 3 || blob.size > 256) return false;
    const uint8_t cc = module.image.bytes[blob.offset];
    if (cc != 0 && cc != 0x20) return false;
    metadata::MethodSignatureTree parsed;
    try {
        parsed = metadata::read_method_signature(module.pe, module.tables, token);
    } catch (const metadata::ParseError&) {
        return false;
    }
    if (parsed.generic_arity || parsed.signature.children.empty() || parsed.signature.children.size() > 65)
        return false;
    using E = metadata::ElementType;
    const auto map_slot = [&](const metadata::TypeNode& node, bool is_result, Type& target) -> bool {
        switch (node.kind) {
        case E::Void:
            if (!is_result) return false;
            target = {Kind::Void};
            return true;
        case E::Object: target = {Kind::Object}; return true;
        case E::String: target = {Kind::String}; return true;
        case E::I4: target = {Kind::I32}; return true;
        case E::I8: case E::U8: target = {Kind::I64}; return true;
        case E::R4: target = {Kind::F32}; return true;
        case E::R8: target = {Kind::F64}; return true;
        case E::NativeInt: case E::NativeUInt:
            target = {sizeof(void*) == 8 ? Kind::I64 : Kind::I32};
            return true;
        case E::Boolean: case E::U4:
            target = {Kind::I32, is_result ? 0u : static_cast<uint32_t>(node.kind)};
            return true;
        case E::I1: case E::U1: case E::I2: case E::U2: case E::Char:
            target = {Kind::I32, static_cast<uint32_t>(node.kind)};
            return true;
        case E::ValueType: {
            if (project_from) {
                const auto found = project_from->types.find(node.type_token);
                if (found != project_from->types.end() && value_owners_.count(found->second)) {
                    target = {Kind::Struct, found->second};
                    return true;
                }
                if ((node.type_token >> 24) == 2 && importable_value(*project_from->module, node.type_token, true) &&
                    project_from->scope_id && project_from->scope_id <= 255 && (node.type_token & rid_mask) <= 65535) {
                    target = {Kind::Struct, 0xe1000000u | (project_from->scope_id << 16) | (node.type_token & rid_mask)};
                    return true;
                }
                return false;
            }
            if (!value_owners_.count(node.type_token)) return false;
            target = {Kind::Struct, node.type_token};
            return true;
        }
        case E::Class: {
            if (project_from) {
                const auto found = project_from->types.find(node.type_token);
                if (found != project_from->types.end() && owners_.count(found->second)) {
                    target = {Kind::Object, found->second};
                    return true;
                }
                return false;
            }
            if (!owners_.count(node.type_token)) return false;
            target = {Kind::Object, node.type_token};
            return true;
        }
        case E::ByRef: {
            if (is_result || node.children.size() != 1) return false;
            const auto& inner = node.children[0];
            if (inner.kind == E::I4) { target = {Kind::ByRef}; return true; }
            if (inner.kind == E::I8 || inner.kind == E::U8 || inner.kind == E::R4 || inner.kind == E::R8 ||
                inner.kind == E::NativeInt || inner.kind == E::NativeUInt) {
                target = {Kind::NativeAddress, static_cast<uint32_t>(inner.kind)};
                return true;
            }
            if (inner.kind == E::ValueType) {
                Type pointee{};
                if (project_from) {
                    const auto found = project_from->types.find(inner.type_token);
                    if (found != project_from->types.end() && value_owners_.count(found->second))
                        pointee = {Kind::Struct, found->second};
                    else return false;
                } else {
                    if (!value_owners_.count(inner.type_token)) return false;
                    pointee = {Kind::Struct, inner.type_token};
                }
                target = {Kind::StructAddress, pointee.token};
                return true;
            }
            return false;
        }
        case E::Array:
        case E::SzArray: {
            if (node.children.size() != 1) return false;
            const bool matrix = node.kind == E::Array;
            if (matrix) {
                if (node.rank < 2 || node.rank > 32 || !node.sizes.empty() ||
                    node.lower_bounds.size() != node.rank) return false;
                for (const auto bound : node.lower_bounds) if (bound) return false;
                const auto kind = node.children[0].kind;
                if (kind == E::I4) { target = {Kind::SystemArray, node.rank}; return true; }
                if (kind == E::I8) { target = matrix_type(Kind::I64, node.rank); return true; }
                if (kind == E::U8) { target = matrix_type(Kind::U64, node.rank); return true; }
                if (kind != E::ValueType) return false;
            }
            const auto& elem = node.children[0];
            if (elem.kind == E::I4) { target = {Kind::Array}; return true; }
            if (elem.kind == E::Object) { target = {Kind::ObjectArray}; return true; }
            if (elem.kind == E::String) { target = {Kind::StringArray}; return true; }
            if (elem.kind == E::ValueType) {
                uint32_t projected = 0;
                if (project_from) {
                    const auto found = project_from->types.find(elem.type_token);
                    if (found != project_from->types.end() && value_owners_.count(found->second))
                        projected = found->second;
                    else return false;
                } else {
                    if (!value_owners_.count(elem.type_token)) return false;
                    projected = elem.type_token;
                }
                if (matrix && (projected >> 24) != 1) return false;
                target = matrix ? struct_matrix_type(projected, node.rank) : Type{Kind::StructArray, projected};
                return true;
            }
            return false;
        }
        default: return false;
        }
    };
    out = {};
    out.instance = (cc & 0x20u) != 0;
    if (!map_slot(parsed.signature.children[0], true, out.result)) return false;
    out.parameters.resize(parsed.signature.children.size() - 1);
    for (size_t i = 1; i < parsed.signature.children.size(); ++i) {
        if (!map_slot(parsed.signature.children[i], false, out.parameters[i - 1])) return false;
    }
    return true;
}

bool InstanceImports::value_method(const Module& source, const Method& method) const {
    const bool is_static = (method.flags & 0x10u) != 0;
    const auto convention = is_static ? 0u : 0x20u;
    if (!method.il_size || method.parameter_count > 64 || method.calling_convention != convention ||
        (method.flags & 0x2440u) || (method.impl_flags & 0x27u)) return false;
    if (is_static && !linked_static_body(method)) return false;
    const auto owner_def = source.owners.at(method.token);
    const bool on_value = importable_value(source, owner_def, true);
    const auto it = images_.find(&source);
    if (it == images_.end()) return false;
    Signature sig{};
    if (!value_member_signature(source, method.token, sig, &it->second)) return false;
    return on_value || signature_has_value(sig);
}

// Reuse the application's registered TypeRef bindings. Delegate definitions
// have no instance layout or user constructor to import.
ImportedClosure::Elements InstanceImports::delegate_types() const {
    ImportedClosure::Elements result;
    for (const auto& [ref, owner] : templates_) {
        const auto* source = owner.foreign->module;
        if (source->classes.at(owner.definition).delegate && !source->classes.at(0x02000001u).initializer)
            result.emplace(ref, ImportedClosure::Element{source, owner.definition, ref});
    }
    return result;
}

metadata::generic_detail::LinkedModules InstanceImports::constraints() const {
    auto resolve = [this](const metadata::PeView& pe, const metadata::Tables& tables,
                          uint32_t token, size_t at) -> metadata::generic_detail::GenericDefinition {
        const auto element = elements_.find(token);
        if (&pe == &module_.pe && &tables == &module_.tables && element != elements_.end()) {
            const auto& source = *element->second.module;
            return {source.pe, source.tables, element->second.definition & rid_mask};
        }
        const auto& selected = templates_.count(token) ? templates_ : owners_;
        const auto found = selected.find(token);
        if (&pe != &module_.pe || &tables != &module_.tables || found == selected.end())
            throw metadata::ParseError{5, at, "unresolved imported class argument"};
        const auto& source = *found->second.foreign->module;
        if (source.classes.at(0x02000001u).initializer)
            throw metadata::ParseError{5, at, "module-bound static class argument"};
        return {source.pe, source.tables, found->second.definition & rid_mask};
    };
    return {module_.pe, module_.tables, std::move(resolve), {}};
}

const InstanceImports::Owner* InstanceImports::owner(uint32_t member) const {
    if (member >> 24 != 10) return nullptr;
    const auto parent = module_.tables.get(10, member & rid_mask, 0);
    if ((parent & 7u) == 4) {
        const auto spec = specs_.find(parent >> 3);
        return spec == specs_.end() ? nullptr : &owners_.at(spec->second);
    }
    if ((parent & 7u) != 1) return nullptr;
    const auto key = 0x01000000u | (parent >> 3);
    const auto position = owners_.find(key);
    if (position != owners_.end()) return &position->second;
    const auto value = value_owners_.find(key);
    return value == value_owners_.end() ? nullptr : &value->second;
}

uint32_t InstanceImports::bind_method(Foreign& foreign, uint32_t token, bool address, bool callback,
                                      const Signature* contract) {
    if ((token >> 24) != 6 || !(token & rid_mask) || (token & rid_mask) > 65535)
        invalid("unsupported imported method identity");
    const auto& source = *foreign.module;
    const auto& method = source.image.methods.at((token & rid_mask) - 1);
    const auto declaring = source.owners.at(token);
    Signature signature{};
    const bool supported = foreign.closed_owner
        ? !callback && !contract &&
          (!address || ((method.flags & 0x57u) == 6 && source.classes.at(declaring).sealed &&
                        method.name != ".ctor" && declaring == foreign.closed_owner)) &&
          imported_instance_signature(source, method, foreign.declaring, signature)
        : (plain_method(source, method, address, callback, contract) ||
           (!address && !callback && !contract && value_method(source, method)));
    if (method.token != token || !foreign.types.count(declaring) || !supported)
        invalid("unsupported imported instance body");
    if (!foreign.closed_owner) return register_method(foreign, token, source.signature(token));
    return register_method(foreign, token, std::move(signature));
}

bool InstanceImports::ctor_method_supported(const Foreign& foreign, const Method& method) const {
    const auto& source = *foreign.module;
    if (method.name != ".ctor" || (method.flags & 0x10u) || (method.flags & 0x2440u) ||
        (method.impl_flags & 0x27u) || !method.il_size || method.has_sections ||
        method.calling_convention != 0x20 || method.parameter_count > 32)
        return false;
    try {
        const auto sig = source.signature(method.token);
        if (!sig.instance || sig.result != Type{}) return false;
        for (const auto& p : sig.parameters) {
            if (p.kind == Kind::I32 || p.kind == Kind::I64 || p.kind == Kind::F32 ||
                p.kind == Kind::F64 || p.kind == Kind::String) continue;
            if (p.kind == Kind::Object && (!p.token || foreign.types.count(p.token))) continue;
            if (p.kind == Kind::Struct && foreign.types.count(p.token)) continue;
            return false;
        }
        return true;
    } catch (const metadata::ParseError&) {
        return false;
    }
}

uint32_t InstanceImports::bind_ctor(Foreign& foreign, uint32_t token) {
    if ((token >> 24) != 6 || !(token & rid_mask) || (token & rid_mask) > 65535)
        invalid("unsupported imported constructor identity");
    const auto& source = *foreign.module;
    const auto& method = source.image.methods.at((token & rid_mask) - 1);
    const auto declaring = source.owners.at(token);
    if (method.token != token || !foreign.types.count(declaring) || !ctor_method_supported(foreign, method))
        invalid("unsupported imported constructor body");
    return register_method(foreign, token, source.signature(token));
}

void InstanceImports::constructors(Plan& plan) {
    if (ctor_imported_) return;
    ctor_imported_ = true;
    // Use the ordinary import projection for constructor targets and their fields.
    for (const auto& [ref, owner] : value_owners_) {
        if ((ref >> 24) != 1) continue;
        auto& foreign = *owner.foreign;
        const auto& source = *foreign.module;
        materialize_value_owner(plan, foreign, owner.definition);
        const auto first_m = source.tables.get(2, owner.definition & rid_mask, 5);
        const auto end_m = end_row(source, owner.definition, 6);
        charge_members(member_budget_, first_m, end_m);
        for (auto row = first_m; row < end_m; ++row) {
            const auto& method = source.image.methods.at(row - 1);
            if (ctor_method_supported(foreign, method)) bind_ctor(foreign, method.token);
        }
    }
    // Enqueue all supported instance constructors (public and non-public) on
    // every projected imported class so reflection can invoke them safely.
    for (const auto& [ref, owner] : owners_) {
        auto& foreign = *owner.foreign;
        const auto& source = *foreign.module;
        if (source.classes.at(0x02000001u).initializer) continue;
        const auto& cls = source.classes.at(owner.definition);
        if (!cls.instance_supported || cls.initializer || (cls.abstract && cls.sealed)) continue;
        const auto first_m = source.tables.get(2, owner.definition & rid_mask, 5);
        const auto end_m = end_row(source, owner.definition, 6);
        charge_members(member_budget_, first_m, end_m);
        for (auto row = first_m; row < end_m; ++row) {
            const auto& method = source.image.methods.at(row - 1);
            if (ctor_method_supported(foreign, method)) bind_ctor(foreign, method.token);
        }
    }
}

uint32_t InstanceImports::register_method(Foreign& foreign, uint32_t token, Signature signature) {
    const auto found = foreign.methods.find(token);
    if (found != foreign.methods.end()) {
        const auto& previous = foreign.scope.methods.at(token).signature;
        if (signature.instance != previous.instance || signature.parameters != previous.parameters ||
            signature.result != previous.result) invalid("inconsistent imported signature", 3);
        return found->second;
    }
    const auto& source = *foreign.module;
    const auto& method = source.image.methods.at((token & rid_mask) - 1);
    const auto declaring = source.owners.at(token);
    if (bindings_.methods_.size() >= 1024) invalid("imported method limit", 7);
    auto& body = foreign.scope.methods[token];
    body.owner = declaring;
    body.method = &method;
    body.signature = std::move(signature);
    if (foreign.iterator_types.count(declaring)) {
        body.owner_instance = declaring;
        body.declaring_arguments.push_back({Kind::I32});
    } else if (foreign.closed_owner || foreign.list_owner) {
        body.owner_instance = 1;
        body.declaring_arguments = foreign.declaring;
    }
    // As with projected fields, discovery order cannot identify a method
    // reachable from a previously published delegate in the same image heap.
    const auto key = foreign.closed_owner || foreign.list_owner
        ? imported_member_id(0xe7000000u, foreign.scope_id, token)
        : 0xe2000000u | (foreign.scope_id << 16) | (token & rid_mask);
    foreign.methods.emplace(token, key);
    bindings_.methods_.emplace(key, InstanceBindings::Definition{&method, &source.image});
    if (method.flags & 0x0400u) {
        // Keep the typed declaration for callvirt, never enqueue a bodyless
        // method or publish a fabricated frame map. Only concrete receivers
        // contribute executable targets to the enclosing plan.
        const Type owner{Kind::Object, foreign.types.at(declaring)};
        bindings_.abstract_.emplace(key, Call{body.signature, owner, key});
    } else {
        queue_.emplace_back(&foreign, token);
    }
    return key;
}

uint32_t InstanceImports::bind_field(Foreign& foreign, uint32_t token, Plan& plan) {
    if (foreign.closed_owner) return bind_closed_field(foreign, token, plan);
    const auto found = foreign.fields.find(token);
    if (found != foreign.fields.end()) return found->second;
    const auto& source = *foreign.module;
    if (token >> 24 != 4) invalid("expected imported FieldDef", 3);
    const auto projection = reference_field(source, token, foreign.types);
    auto field = source.field(token);
    const bool delegate_field = field.type.kind == Kind::Delegate && (field.type.token >> 24) == 0x1b;
    if (!projection && !delegate_field && !plain_field(source, token) && field.type != Type{Kind::IntList})
        invalid("unsupported imported field signature");
    if ((field.is_static && !delegate_field) || !foreign.types.count(field.owner))
        invalid("invalid imported field owner", 3);
    if (delegate_field && source.classes.at(field.owner).initializer)
        invalid("unsupported initialized imported delegate field");
    if (bindings_.fields_.size() >= 65536) invalid("imported field limit", 7);
    foreign.scope.fields.emplace(token, field);
    if (delegate_field) {
        const auto source_spec = field.type.token;
        const auto resolve_foreign_class = [&](uint32_t def) -> uint32_t {
            if (const auto hit = foreign.types.find(def); hit != foreign.types.end()) return hit->second;
            if (contracts_ && (def >> 24) == 2) {
                for (const auto& need : contracts_->requested) {
                    if (need.second->source == foreign.module && need.second->definition == def)
                        return need.first;
                }
            }
            return 0;
        };
        const auto resolve_caller_class = [&](uint32_t ref) -> uint32_t {
            if ((ref >> 24) != 1) return 0;
            if (owners_.count(ref) || (contracts_ && contracts_->requested.count(ref))) return ref;
            return 0;
        };
        uint32_t projected_delegate = 0;
        if (const auto existing = foreign.delegates.find(source_spec); existing != foreign.delegates.end()) {
            projected_delegate = existing->second;
        } else {
            const auto blob = source.tables.blob(source.tables.get(27, source_spec & rid_mask, 0));
            const auto key_bytes = canonical_delegate_blob_key(source, blob.offset, blob.size, true,
                                                               resolve_foreign_class);
            if (key_bytes.empty()) invalid("unsupported imported delegate field type");
            projected_delegate = match_caller_delegate(module_, key_bytes, resolve_caller_class);
            if (!projected_delegate) {
                if ((source_spec & rid_mask) > 0xffffu) invalid("imported delegate token limit", 7);
                projected_delegate = 0x6f000000u | (foreign.scope_id << 16) | (source_spec & 0xffffu);
            }
            foreign.delegates.emplace(source_spec, projected_delegate);
        }
        if (!plan.delegate_signatures.count(projected_delegate)) {
            Signature invoke;
            if (!reflective_delegate_signature(source, source_spec, invoke))
                invalid("unsupported imported delegate field signature");
            const auto rewrite = [&](Type& slot) {
                if (slot.kind == Kind::Object && slot.token) {
                    const auto mapped = resolve_foreign_class(slot.token);
                    if (!mapped) invalid("unprojected imported delegate argument", 3);
                    slot.token = mapped;
                }
            };
            rewrite(invoke.result);
            for (auto& p : invoke.parameters) rewrite(p);
            plan.delegate_signatures.emplace(projected_delegate, std::move(invoke));
        }
        field.type.token = projected_delegate;
        if (field.is_static) {
            foreign.scope.reference_statics = true;
            plan.reference_statics = true;
        }
    }
    field.owner = foreign.types.at(field.owner);
    if (const auto element = named_vector_element(projection)) {
        const auto definition = local_vector_element(field.type.token);
        if (field.type.kind != Kind::ObjectArray || !definition ||
            !static_class_graph::supported(source.classes.at(definition)) ||
            foreign.types.at(definition) != element) invalid("invalid imported vector field", 3);
        field.type = imported_vector(element);
    } else if (projection) {
        if (field.type.kind != Kind::Object || field.type.token >> 24 != 2 ||
            foreign.types.at(field.type.token) != projection) invalid("invalid imported reference", 3);
        field.type.token = projection;
    }
    // FieldDef RIDs are stable within each explicitly loaded image. The
    // caller scope distinguishes identical RIDs in different images.
    const auto key = 0xe3000000u | (foreign.scope_id << 16) | (token & rid_mask);
    field.definition = token;
    bindings_.fields_.emplace(key, field);
    foreign.fields.emplace(token, key);
    plan.fields.emplace(key, field);
    return key;
}

void InstanceImports::virtual_address(Plan& plan, Foreign& foreign, uint32_t token, uint32_t member) {
    // The MemberRef indexes the complete receiver table for both callvirt
    // and ldvirtftn. A previous callvirt may already have built that table
    // without preparing any of the MethodInfo rebinding tables below.
    virtual_call(plan, foreign, token, member);
    const auto& slots = plan.overrides.at(member);
    if (slots.empty()) invalid("missing imported delegate slot");
    for (const auto& item : slots) {
        const auto implementation = item.second;
        if (plan.overrides.count(implementation)) continue;
        const bool local = (implementation >> 24) == 6;
        const auto* method = local ? &module_.image.methods.at((implementation & rid_mask) - 1)
                                   : bindings_.method(implementation);
        if (!method || (method->flags & 7u) != 6)
            invalid("inaccessible imported delegate override", 3);
        const auto owner = local ? module_.owners.at(implementation)
                                 : foreign.types.at(foreign.module->owners.at(method->token));
        // A selected override can only bind receivers below its declaring
        // class. Never include a sibling or treat an imported key as a RID.
        if (slots.size() > member_budget_) invalid("imported dispatch search limit", 7);
        member_budget_ -= slots.size();
        auto& rebound = plan.overrides[implementation];
        for (const auto& candidate : slots) {
            if (module_.assignable({Kind::Object, owner}, {Kind::Object, candidate.first}))
                rebound.emplace(candidate);
        }
        if (!rebound.count(item.first)) invalid("invalid imported delegate receiver", 3);
    }
}

void InstanceImports::accessors(Plan& plan, bool write) {
    const auto mask = write ? 1u : 2u;
    if (!(pending_accessors_ & mask)) return;
    // A type with a .cctor is not an ordinary instance projection. Resolve
    // it only when binding reflected properties. Do not add it to owners_,
    // the caller's class map, or the direct method/field binding tables.
    if (pending_accessors_ == 3 && plan.dependencies && module_.tables.count(1) <= 65536) {
        size_t count = owners_.size() + templates_.size();
        charge_members(member_budget_, 0, module_.tables.count(1));
        for (uint32_t rid = 1; rid <= module_.tables.count(1); ++rid) {
            const auto ref = 0x01000000u | rid;
            const auto scope = module_.tables.get(1, rid, 0);
            if ((scope & 3u) != 2 || !(scope >> 2) || (scope >> 2) > 255 || owners_.count(ref)) continue;
            uint32_t type = 0;
            const Module* source = nullptr;
            try {
                source = plan.dependencies->static_field_class(module_, ref, type);
            } catch (const metadata::ParseError& error) {
                if (error.status == 4 || error.status == 5) continue;
                throw;
            }
            if (!source || source->tables.count(2) > 65535 || source->tables.count(4) > 65535 ||
                source->classes.at(0x02000001u).initializer) continue;
            const auto& cls = source->classes.at(type);
            if (!cls.initializer || cls.enclosing || !cls.extends_object || !ordinary(cls) ||
                (cls.attributes & 7u) != 1) continue;
            auto& foreign = images_[source];
            if (!foreign.types.emplace(type, ref).second) continue;
            if (++count > 1024 || images_.size() > 64) invalid("instance import limit", 7);
            foreign.module = source;
            if (!foreign.scope_id) foreign.scope_id = scope >> 2;
            foreign.scope.image = &source->image;
        }
    }
    // Public static classes have no receiver constructor. Intern each
    // closed scalar TypeSpec separately without registering it for newobj,
    // instance fields, direct calls or virtual dispatch.
    if (pending_accessors_ == 3 && plan.dependencies && !templates_.empty()) {
        const auto& tables = module_.tables;
        const auto last = std::min(tables.count(27), imported_member_mask);
        charge_members(member_budget_, 0, last);
        for (uint32_t row = 1; row <= last; ++row) {
            Shape shape(module_, tables.blob(tables.get(27, row, 0)));
            if (!shape.take({0x15})) continue;
            const auto spec = imported_instance(shape);
            if (!spec.key || !shape.end() || spec.arguments.size() != 1 || instances_.count(spec.key) ||
                (spec.arguments.front() != Type{Kind::I32} && spec.arguments.front() != Type{Kind::String})) continue;
            const auto found = templates_.find(spec.owner);
            if (found == templates_.end()) continue;
            const auto& source = *found->second.foreign->module;
            const auto definition = found->second.definition;
            const auto& cls = source.classes.at(definition);
            if (!cls.generic || !cls.abstract || !cls.sealed || !cls.extends_object || cls.enclosing ||
                cls.is_interface || cls.value_type || cls.delegate || !cls.interfaces.empty() ||
                (cls.attributes & 0x103fu) != 1 || source.classes.at(0x02000001u).initializer) continue;
            charge_members(member_budget_, 0, source.tables.count(42));
            charge_members(member_budget_, 0, source.tables.count(44));
            try {
                metadata::validate_generic_constraints(source.pe, source.tables, definition,
                                                       instance_argument_nodes(source, spec.arguments));
            } catch (const metadata::ParseError& error) {
                if (error.status == 5) continue;
                throw;
            }
            if (instances_.size() >= 256) invalid("closed instance import limit", 7);
            auto& scope = instances_[spec.key];
            scope.module = &source;
            scope.scope.image = &source.image;
            scope.scope_id = row;
            scope.closed_owner = definition;
            scope.declaring = spec.arguments;
            scope.projected_argument = spec.arguments.front();
            scope.types.emplace(definition, spec.key);
        }
    }
    pending_accessors_ &= ~mask;
    // Runtime lookup may select a method absent from the caller's MemberRef
    // table. Admit only property semantics on previously projected classes.
    // A local public subclass can hide a property declared in its imported
    // base. Queue each body for decoding and verification in its own image.
    const auto scan = [&](const Module& source, Foreign* foreign) {
        const auto& t = source.tables;
        charge_members(member_budget_, 0, t.count(24));
        for (uint32_t i = 1; i <= t.count(24); ++i) {
            if (t.get(24, i, 0) != mask || !(t.get(24, i, 2) & 1u)) continue;
            const auto rid = t.get(24, i, 1);
            if (!rid || rid > source.image.methods.size()) invalid("invalid property accessor", 3);
            const auto& fn = source.image.methods.at(rid - 1);
            const auto owner = source.owners.at(fn.token);
            const bool is_static = (fn.flags & 0x10u) != 0;
            auto* hierarchy = foreign;
            if (foreign) {
                if (!foreign->types.count(owner) || (!is_static && source.classes.at(owner).initializer))
                    continue;
            } else {
                const auto& local = source.classes.at(owner);
                if (!ordinary(local) || (!is_static && !local.instance_supported) ||
                    (local.attributes & 7u) != 1) continue;
                const auto* root = &local;
                for (size_t n = 0; n < 64 && root->base >> 24 == 2; ++n)
                    root = &source.classes.at(root->base);
                if (!root->extends_object) {
                    const auto base = owners_.find(root->base);
                    if (base == owners_.end()) continue;
                    hierarchy = base->second.foreign;
                }
            }
            if (foreign && foreign->closed_owner) {
                if (owner != foreign->closed_owner || !is_static || (fn.flags & 0x857u) != 0x816u ||
                    fn.parameter_count != static_cast<uint32_t>(write) || !linked_static_body(fn) ||
                    fn.calling_convention || fn.has_sections) continue;
                const auto argument = foreign->single_argument();
                const auto* sig = source.image.bytes.data() + fn.signature_offset;
                const auto value = property_signature::accessor(sig, fn.signature_size, write, true, argument.kind);
                if (value != Kind::I32 && value != Kind::String) continue;
                auto& local = foreign->scope;
                if (local.closed_owners.empty()) {
                    const auto& cls = source.classes.at(owner);
                    ClosedOwner binding{{owner, static_cast<uint64_t>(argument.kind) << 32},
                                        cls.initializer, (cls.attributes & 0x100000u) != 0};
                    if (cls.initializer) {
                        // check_owner needs the actual source MethodDef. This
                        // declaration is never queued or exported. The imported
                        // initializer graph compiles its body before execution.
                        auto& init = local.methods[cls.initializer];
                        init.owner = owner;
                        init.owner_instance = 1;
                        init.declaring_arguments = foreign->declaring;
                        init.method = &source.image.methods.at((cls.initializer & rid_mask) - 1);
                        init.signature = source.signature(cls.initializer);
                    }
                    local.closed_owners.emplace(1, std::move(binding));
                }
                Signature signature;
                if (write) signature.parameters.push_back({value});
                else signature.result = {value};
                register_method(*foreign, fn.token, std::move(signature));
                continue;
            }
            if ((hierarchy && hierarchy->closed_owner) || (fn.flags & 7u) != 6 ||
                !plain_method(source, fn, is_static, false) || fn.parameter_count > 32 ||
                (write && !fn.parameter_count)) continue;
            const auto* sig = source.image.bytes.data() + fn.signature_offset;
            if (property_signature::accessor(sig, fn.signature_size, write, is_static) == Kind::Void) continue;
            const auto key = foreign ? bind_method(*foreign, fn.token, is_static) : fn.token;
            if (!foreign && !(fn.flags & 0x400u)) local_targets_.push_back(fn.token);
            if (fn.flags & 0x40u) {
                // Accessor lookup supplies the declaration. The receiver is
                // unknown until invocation, exactly as for a callvirt.
                if (hierarchy) virtual_call(plan, *hierarchy, fn.token, key, !foreign);
                else if (!plan.overrides.count(key)) {
                    auto targets = virtual_targets(module_, fn.token);
                    for (const auto& target : targets)
                        if (!dispatch_fault(target.second)) local_targets_.push_back(target.second);
                    plan.overrides.emplace(key, std::move(targets));
                }
                const auto projected = foreign ? foreign->types.at(owner) : owner;
                plan.dependencies->register_property_slot(module_.image, fn, key, projected);
            }
        }
    };
    scan(module_, nullptr);
    for (auto& item : images_) scan(*item.second.module, &item.second);
    for (auto& item : instances_) {
        auto& scope = item.second;
        if (scope.closed_owner && !scope.constructor && scope.module->classes.at(scope.closed_owner).abstract)
            scan(*scope.module, &scope);
    }
}

void InstanceImports::reflected_fields(Plan& plan) {
    if (reflected_fields_) return;
    reflected_fields_ = true;
    // Discover imported classes referenced via TypeRef (including classes with
    // .cctor or static-only classes not constructed via newobj) so FieldInfo
    // GetValue/SetValue can access their static and instance field storage.
    if (plan.dependencies && module_.tables.count(1) <= 65536) {
        size_t count = owners_.size() + templates_.size();
        charge_members(member_budget_, 0, module_.tables.count(1));
        for (uint32_t rid = 1; rid <= module_.tables.count(1); ++rid) {
            const auto ref = 0x01000000u | rid;
            const auto scope = module_.tables.get(1, rid, 0);
            if ((scope & 3u) != 2 || !(scope >> 2) || (scope >> 2) > 255 || owners_.count(ref)) continue;
            uint32_t type = 0;
            const Module* source = nullptr;
            try {
                source = plan.dependencies->static_field_class(module_, ref, type);
            } catch (const metadata::ParseError& error) {
                if (error.status == 4 || error.status == 5) continue;
                throw;
            }
            if (!source || source->tables.count(2) > 65535 || source->tables.count(4) > 65535 ||
                source->classes.at(0x02000001u).initializer) continue;
            const auto& cls = source->classes.at(type);
            if (cls.enclosing || !cls.extends_object || !ordinary(cls) || (cls.attributes & 7u) != 1) continue;
            auto& foreign = images_[source];
            if (!foreign.types.emplace(type, ref).second) continue;
            if (++count > 1024 || images_.size() > 64) invalid("instance import limit", 7);
            foreign.module = source;
            if (!foreign.scope_id) foreign.scope_id = scope >> 2;
            foreign.scope.image = &source->image;
        }
    }
    for (auto& item : images_) {
        auto& foreign = item.second;
        const auto& source = *foreign.module;
        if (!foreign.scope_id) continue;
        for (const auto& mapped : foreign.types) {
            const auto def = mapped.first;
            if ((def >> 24) != 2) continue;
            const auto& cls = source.classes.at(def);
            if (cls.generic || cls.is_interface || cls.value_type || cls.delegate) continue;
            const auto first = source.tables.get(2, def & rid_mask, 4);
            const auto end = end_row(source, def, 4);
            charge_members(member_budget_, first, end);
            for (auto r = first; r < end; ++r) {
                const auto flags = source.tables.get(4, r, 0);
                if (flags & 0x40u) continue; // literal constants have no live storage
                const auto token = 0x04000000u | r;
                if (!(flags & 0x10u)) {
                    if (cls.initializer) continue;
                    try {
                        bind_field(foreign, token, plan);
                    } catch (const ir::Error& error) {
                        if (error.status != 5) throw;
                    } catch (const metadata::ParseError& error) {
                        if (error.status != 5) throw;
                    }
                    continue;
                }
                // Static field on an imported class: project into defining-image StaticState.
                const auto id = 0xe3000000u | (foreign.scope_id << 16) | (token & rid_mask);
                if (plan.fields.count(id)) continue;
                const auto projection = reference_field(source, token, foreign.types);
                if (!projection && !plain_field(source, token)) continue;
                if (projection && !owners_.count(projection)) continue;
                Field field;
                try {
                    field = source.field(token);
                } catch (const metadata::ParseError& error) {
                    if (error.status == 5) continue;
                    throw;
                }
                if (!field.is_static || field.owner != def) continue;
                if (projection) {
                    if (field.type.kind != Kind::Object) continue;
                    field.type.token = projection;
                }
                if (plan.fields.size() >= 65536) invalid("imported field limit", 7);
                charge_members(member_budget_, 0, static_cast<uint32_t>(plan.closed_owners.size()));
                for (const auto& owner : plan.closed_owners) {
                    const auto& value = owner.second;
                    if (value.defining_image == &source.image && value.identity.size() == 1 &&
                        value.identity.front() == def && value.generation == plan.dependencies.get()) {
                        field.owner_instance = owner.first;
                        break;
                    }
                }
                if (!field.owner_instance) {
                    field.owner_instance = static_cast<uint32_t>(plan.closed_owners.size()) + 1;
                    auto [it, added] = plan.closed_owners.try_emplace(field.owner_instance);
                    if (!added) invalid("duplicate static reflected field owner", 3);
                    auto& owner = it->second;
                    owner.identity = {def};
                    owner.initializer = cls.initializer;
                    owner.defining_image = &source.image;
                    owner.generation = plan.dependencies.get();
                    owner.before_field_init = (cls.attributes & 0x100000u) != 0;
                }
                field.definition = token;
                plan.fields.emplace(id, field);
            }
        }
    }
}

void InstanceImports::retain(Plan& plan, uint32_t key) {
    if (imported_default_method(key)) {
        // Replay the original contract and select its implementations again.
        // A retained id never authorizes a direct call to a private MethodImpl.
        const bool generic = (key & default_generic_bit) != 0;
        const auto row = (key >> 12) & imported_member_mask;
        Instruction site{};
        site.op = 0xfe07;
        site.operand = (generic ? 0x2b000000u : 0x0a000000u) | row;
        if (!contracts_ || row > module_.tables.count(generic ? 43 : 10) ||
            !(generic ? generic_call(plan, site) : interface_call(plan, site, site.operand, {})) ||
            !contracts_->defaults[site.operand].count(key))
            invalid("invalid retained imported default", 3);
        return;
    }
    if (derived_override(key)) {
        retain_derived(key);
        return;
    }
    if (projected_instance_method(key)) {
        const auto scope = (key >> 12) & imported_member_mask;
        auto& foreign = instance_scope(scope);
        const auto& source = *foreign.module;
        const auto& method = source.image.methods.at((key & imported_member_mask) - 1);
        if (scope != foreign.scope_id || source.owners.at(method.token) != foreign.closed_owner ||
            (method.flags & 7u) != 6 || method.name == ".ctor" || method.name == ".cctor" ||
            bind_method(foreign, method.token) != key)
            invalid("invalid retained imported instance method", 3);
        return;
    }
    if (constructed_instance_method(key) || constructed_instance_override(key)) {
        retain_constructed(key);
        return;
    }
    const auto scope = (key >> 16) & 0xffu;
    const auto token = 0x06000000u | (key & 0xffffu);
    for (auto& entry : images_) {
        auto& foreign = entry.second;
        if (scope != foreign.scope_id) continue;
        if (imported_closed_method(key)) {
            const auto argument = single_method_argument(key);
            if (argument == Type{} || bind_generic(foreign, token, argument) != key || bindings_.abstract_.count(key))
                invalid("invalid retained imported closure", 3);
            return;
        }
        const auto& target = foreign.module->image.methods.at((token & rid_mask) - 1);
        const bool hidden = (target.flags & 7u) != 6;
        if (target.token != token || (hidden && (!contracts_ || !contracts_->retained_body(foreign, target))) ||
            target.name == ".ctor" || target.name == ".cctor" || bind_method(foreign, token, true) != key)
            invalid("invalid retained imported delegate", 3);
        if (!hidden && (target.flags & 0x40u)) virtual_address(plan, foreign, token, key);
        return;
    }
    invalid("missing retained delegate assembly");
}

bool InstanceImports::local_virtual(Plan& plan, uint32_t method) {
    if (method >> 24 != 6) return false;
    const auto& declaration = module_.image.methods.at((method & rid_mask) - 1);
    // Only compare signatures with no image-relative type tokens. The body
    // itself remains a caller method, including any local exception clauses.
    if ((declaration.flags & 0x140u) != 0x40u || !plain_signature(module_, declaration)) return false;
    auto type = module_.owners.at(method);
    for (size_t depth = 0; depth < 64 && type >> 24 == 2; ++depth)
        type = module_.classes.at(type).base;
    const auto ancestor = owners_.find(type);
    if (ancestor == owners_.end()) return false;
    // A retained local override may reuse a slot introduced in another
    // assembly. Walk its actual prefix, including the declaring TypeRef.
    virtual_call(plan, *ancestor->second.foreign, method, method, true);
    return true;
}

void InstanceImports::virtual_call(Plan& plan, Foreign& foreign, uint32_t token, uint32_t member,
                                   bool local, Type argument) {
    const auto& source = *foreign.module;
    const auto& scope = local ? module_ : source;
    const auto& declaration = scope.image.methods.at((token & rid_mask) - 1);
    auto [position, inserted] = plan.overrides.try_emplace(member);
    if (!inserted || !(declaration.flags & 0x40u)) return;
    const bool generic = argument != Type{};
    if ((declaration.flags & 7u) != 6 || (!generic && !local && !plain_method(scope, declaration, false, false)))
        invalid("unsupported imported virtual declaration");
    auto& targets = position->second;
    const auto owner = local ? module_.owners.at(token) : foreign.types.at(source.owners.at(token));

    // The same projected ancestor can serve several caller-derived classes.
    // Compute each prefix once and retain its selected implementation even
    // when a newslot introduces a different nearest method of the same name.
    struct State {
        InstanceSlot slot;
        uint32_t implementation = 0;
    };
    std::map<uint32_t, State> prefixes;
    std::map<uint32_t, uint32_t> definitions;
    for (const auto& type : foreign.types) definitions.emplace(type.second, type.first);
    std::set<uint32_t> explicit_bodies;
    const Module* modules[] = {&module_, foreign.module};
    for (const auto* image : modules) {
        charge_members(member_budget_, 0, image->tables.count(25));
        for (uint32_t row = 1; row <= image->tables.count(25); ++row) {
            const auto type = 0x02000000u | image->tables.get(25, row, 0);
            if (image == &module_) explicit_bodies.insert(type);
            else if (foreign.types.count(type)) explicit_bodies.insert(foreign.types.at(type));
        }
    }
    for (const auto& entry : module_.classes) {
        charge_members(member_budget_, 0, 1);
        const auto receiver = entry.first;
        const auto& info = entry.second;
        if (info.abstract || !info.instance_supported ||
            !module_.assignable({Kind::Object, owner}, {Kind::Object, receiver})) continue;

        std::vector<uint32_t> chain;
        auto type = receiver;
        while (type && !prefixes.count(type)) {
            if (chain.size() == 64 || !module_.classes.count(type))
                invalid("invalid imported virtual hierarchy", 3);
            chain.push_back(type);
            type = module_.classes.at(type).base;
        }
        State state = type ? prefixes.at(type) : State{};
        while (!chain.empty()) {
            const auto key = chain.back();
            chain.pop_back();
            const auto& current = module_.classes.at(key);
            // C# can emit private interface forwarding methods alongside
            // an unrelated public slot on the same projected receiver.
            if (!ordinary(current, true) || !current.instance_supported ||
                (explicit_bodies.count(key) &&
                 (generic || !contracts_ || !contracts_->only_named_mappings(key))))
                invalid("unsupported imported virtual class");
            const bool imported = instance_projection(key);
            const auto& origin = imported ? source : module_;
            const auto definition = imported ? definitions.at(key) : key;
            const auto first = origin.tables.get(2, definition & rid_mask, 5);
            charge_members(member_budget_, first, end_row(origin, definition, 6));
            const auto* previous = state.slot.target;
            advance_instance_slot(origin, definition, scope.image, declaration, state.slot);
            if (state.slot.target != previous) {
                const auto& method = *state.slot.target;
                if (generic && profile(origin, method.token) != profile(scope, token))
                    invalid("generic class override constraint mismatch", 3);
                if (generic && !imported) {
                    if (!valid_constructed_override(method))
                        invalid("unsupported caller generic override");
                    metadata::validate_generic_constraints(origin.pe, origin.tables, method.token,
                                                           {generic_argument_node(origin, argument)});
                }
                if (method.flags & 0x400u) {
                    state.implementation = 0;
                } else if (imported) {
                    state.implementation = generic ? bind_generic(foreign, method.token, argument)
                                                   : bind_method(foreign, method.token);
                } else {
                    if (!generic) local_targets_.push_back(method.token);
                    state.implementation = method.token;
                }
            }
            prefixes.emplace(key, state);
        }
        if (!state.implementation) invalid("missing imported virtual implementation", 3);
        if (generic && (state.implementation >> 24) == 6) {
            // A derived receiver may inherit this override without declaring
            // its own MethodDef. The builder specializes and shares the body.
            generic_overrides_.push_back({member, receiver, state.implementation, {argument},
                                          plan.calls.at(member).signature});
        } else {
            targets.emplace(receiver, state.implementation);
        }
    }
}

void InstanceImports::reflected_delegate(uint32_t owner, std::u16string_view name) {
    if ((owner >> 24) == 27) {
        const auto spec = specs_.find(owner & rid_mask);
        if (spec == specs_.end()) invalid("unprojected reflected delegate owner");
        owner = spec->second;
    }
    const auto found = owners_.find(owner);
    if (found == owners_.end()) invalid("unsupported reflected delegate owner");
    auto& foreign = *found->second.foreign;
    const auto& source = *foreign.module;
    auto type = found->second.definition;
    // The literal is only a planning hint. GetMethod still selects the
    // physical declaration, including inherited visibility and ambiguity.
    for (size_t depth = 0; depth < 64 && (type >> 24) == 2; ++depth) {
        const auto first = source.tables.get(2, type & rid_mask, 5);
        const auto end = end_row(source, type, 6);
        charge_members(member_budget_, first, end);
        const Method* selected = nullptr;
        for (auto row = first; row < end; ++row) {
            const auto& method = source.image.methods.at(row - 1);
            if ((method.flags & 7u) != 6 || (depth && (method.flags & 0x10u)) ||
                method.name == ".ctor" || method.name == ".cctor" ||
                !std::equal(name.begin(), name.end(), method.name.begin(), method.name.end())) continue;
            if (selected) return;
            selected = &method;
        }
        if (selected) {
            // GetMethod(name) returns the generic definition. It supplies no
            // MethodSpec, even if this plan also has a closed delegate to it.
            if (selected->calling_convention & 0x10u) return;
            // Projected owners need the !0 substitution used by a normal
            // instance call. Both paths retain the imported body checks.
            bind_method(foreign, selected->token, !foreign.closed_owner);
            return;
        }
        const auto& info = source.classes.at(type);
        if (info.extends_object) return;
        type = info.base;
    }
}

bool InstanceImports::derived_exception(const Module& source, uint32_t token, uint32_t caller, Call& result) {
    if ((token >> 24) != 6) return false;
    const auto method = source.owners.find(token);
    if (method == source.owners.end() || !exception_base(source, method->second)) return false;
    const auto reference = declared_base(source, method->second);
    if (!reference || !source.classes.count(reference)) return false;
    const auto projected = &source.image == &module_.image ? reference : bindings_.project(source.image, reference);
    const auto found = owners_.find(projected);
    if (found == owners_.end()) invalid("unresolved exception constructor base");
    const auto& child = source.image.methods.at((token & rid_mask) - 1);
    const auto count = exception_parameters(Shape(source, {child.signature_offset, child.signature_size}));
    if (count < 0) invalid("unsupported derived exception signature");
    const auto& parent = *found->second.foreign->module;
    const auto definition = found->second.definition;
    const auto& base = exception_definition(parent, definition, count, member_budget_);
    // Check accessibility at every site, even if a different caller in the
    // same image already proved the identical MethodDef binding.
    result = bind_derived_exception(source, token, caller, {parent, reference, definition, base.token});
    bindings_.constructors_[&source.image].emplace(token, result);
    return true;
}

// Match the exact constructor overload in each image. The compressed
// System.Exception token can differ in both value and encoded width.
Call InstanceImports::exception_constructor(const Module& caller, uint32_t member, uint32_t type,
                                            const Owner& owner, Plan& plan) {
    if (const auto* known = bindings_.exception_constructor(caller.image, member)) return *known;
    const auto root = exception_base(caller, type);
    const auto row = member & rid_mask;
    if (!root || type >> 24 != 1 || caller.tables.get(10, row, 0) != (((type & rid_mask) << 3) | 1u) ||
        caller.tables.string(caller.tables.get(10, row, 1)) != ".ctor")
        invalid("invalid imported exception constructor owner", 3);
    uint32_t error = 0;
    const auto count = exception_parameters(Shape(caller, caller.tables.blob(caller.tables.get(10, row, 2))), &error);
    if (count < 0) invalid("unsupported imported exception signature");
    const auto& source = owner.foreign->exception_view ? *owner.foreign->exception_view : *owner.foreign->module;
    const auto* target = &exception_definition(source, owner.definition, count, member_budget_);
    if ((target->flags & 7u) != 6) invalid("inaccessible imported exception constructor", 3);
    Call ctor;
    try {
        // Reuse the local binder's proof for all forwarding steps and
        // the framework base, including its actual overload semantics.
        if (!derived_exception(source, target->token, 0, ctor)) ctor = bind_call(source, target->token);
    } catch (ir::Error& e) {
        if (!e.image) e.image = &source.image;
        throw;
    } catch (const metadata::ParseError& e) {
        throw ir::Error{e.status, target->token, 0, e.reason, &source.image};
    }
    if (ctor.builtin != Builtin::ExceptionCtor || ctor.id || !ctor.signature.instance ||
        ctor.owner != Type{Kind::Exception, owner.definition} ||
        ctor.signature.parameters.size() != static_cast<size_t>(count))
        invalid("invalid imported exception constructor", 3);
    if (error) ctor.signature.parameters.at(1) = {Kind::Exception, error};
    ctor.method = member;
    ctor.owner.token = type;
    plan.exception_bases.emplace(type, root);
    plan.exceptions.emplace(root, framework_exception_name(caller, root));
    plan.exceptions.emplace(type, target->type);
    bindings_.constructors_[&caller.image].emplace(member, ctor);
    return ctor;
}

bool InstanceImports::call(Plan& plan, const Function& caller, Instruction& ins, const Image* fallback) {
    if (!fallback) {
        if (ins.op == 0x73 && ins.operand >> 24 == 6 && !ins.tail && !ins.constraint) {
            Call ctor;
            if (derived_exception(module_, ins.operand, caller.method->token, ctor)) {
                const auto type = ctor.owner.token;
                const auto root = exception_base(module_, type);
                plan.exception_bases.emplace(type, root);
                plan.exceptions.emplace(root, framework_exception_name(module_, root));
                plan.exceptions.emplace(type, module_.image.methods.at((ins.operand & rid_mask) - 1).type);
                plan.calls.emplace(ins.operand, std::move(ctor));
                return true;
            }
        }
        if (ins.operand >> 24 == 43 && derived_call(plan, caller, ins)) return true;
        if (ins.operand >> 24 == 43 && generic_call(plan, ins, &caller)) return true;
        if (contracts_ && interface_call(plan, ins, ins.operand)) return true;
        if ((ins.operand >> 24) == 43) return generic_list_call(plan, ins);
        if (ins.op == 0x28 && !list_owners_.empty() && generic_list_call(plan, ins)) return true;
    } else if (ins.operand >> 24 != 10) return false;
    const auto* type = owner(ins.operand);
    const auto parent = ins.op == 0x28 && caller.method->name == ".ctor"
        ? derived_base(module_, caller, ins.operand) : 0;
    if (!type && parent && !derived_definition(parent)) type = &owners_.at(parent);
    if (!type) return false;
    const bool address = ins.op == 0xfe06 || ins.op == 0xfe07;
    const auto signature = module_.tables.blob(module_.tables.get(10, ins.operand & rid_mask, 2));
    if (!signature.size) return false;
    const auto resolve_caller_class = [&](uint32_t ref) -> uint32_t {
        if ((ref >> 24) != 1) return 0;
        if (owners_.count(ref) || (contracts_ && contracts_->requested.count(ref))) return ref;
        return 0;
    };
    const auto resolve_foreign_class = [&](uint32_t def) -> uint32_t {
        if (const auto hit = type->foreign->types.find(def); hit != type->foreign->types.end()) return hit->second;
        if (contracts_ && (def >> 24) == 2) {
            for (const auto& need : contracts_->requested) {
                if (need.second->source == type->foreign->module && need.second->definition == def)
                    return need.first;
            }
        }
        return 0;
    };
    bool caller_has_delegate = false;
    bool caller_has_object = false;
    const auto callback = address ? std::vector<uint8_t>{}
                                  : rich_signature_key(module_, ins.operand, resolve_caller_class,
                                                       caller_has_delegate, caller_has_object);
    const auto handle = address ? exception_argument(module_, ins.operand) : Type{};
    Signature slots;
    const bool receiver_list = type->foreign->declaring.size() <= 1 && (ins.op == 0x28 || ins.op == 0x6f) &&
        imported_list_instance(module_, ins.operand, type->foreign->single_argument(), slots,
                               type->foreign->types.at(type->definition));
    const bool list = receiver_list || (ins.op == 0x28 && imported_list_signature(module_, ins.operand, slots));
    // The generic scalar binder resolves locals without the imported
    // exception view. Select that view first only if a direct application
    // method constructs a type from a third image. Unrelated methods still
    // go through the normal binder, including inaccessible signatures.
    const bool projected_static = !fallback && ins.op == 0x28 && !ins.tail && !ins.constraint &&
        !list && callback.empty() && !module_.image.bytes[signature.offset] &&
        !type->foreign->closed_owner && type->foreign->exception_view;
    Signature value_sig{};
    const bool owner_is_value = !type->foreign->closed_owner &&
        value_owners_.count(type->foreign->types.at(type->definition)) != 0;
    const bool value_call = !fallback && !address && !list && callback.empty() && !type->foreign->closed_owner &&
        (ins.op == 0x28 || ins.op == 0x73) &&
        value_member_signature(module_, ins.operand, value_sig) &&
        (owner_is_value || signature_has_value(value_sig));
    const bool delegate_static_candidate = !fallback && ins.op == 0x28 && !ins.tail && !ins.constraint &&
        !list && !caller_has_delegate && !module_.image.bytes[signature.offset] &&
        !type->foreign->closed_owner && !type->foreign->module->classes.at(type->definition).initializer;
    const bool static_probe = !value_call && (projected_static || delegate_static_candidate);
    if (fallback) {
        if (ins.op != 0x28 || address || list || type->foreign->closed_owner ||
            !callback.empty() || module_.image.bytes[signature.offset] ||
            fallback != &type->foreign->module->image) return false;
    } else if (!static_probe && !value_call && !address && !list && !caller_has_delegate &&
               !(module_.image.bytes[signature.offset] & 0x20u)) return false;
    if (ins.constraint || ins.tail || (!address && ins.op != 0x28 && ins.op != 0x6f && ins.op != 0x73))
        invalid("unsupported imported dispatch");
    const auto& source = *type->foreign->module;
    if (!type->foreign->closed_owner && ins.op == 0x73) {
        const auto owner = type->foreign->types.at(type->definition);
        if (exception_base(module_, owner)) {
            auto ctor = exception_constructor(module_, ins.operand, owner, *type, plan);
            plan.calls.emplace(ins.operand, std::move(ctor));
            return true;
        }
    }
    const auto name = module_.tables.string(module_.tables.get(10, ins.operand & rid_mask, 1));
    if (!address && type->foreign->closed_owner && type->foreign->single_argument() == Type{Kind::I32} &&
        (ins.op == 0x28 || ins.op == 0x6f) && iterator_call(plan, ins, ins.operand, *type)) return true;
    // A concrete GetEnumerator returns a closed contract whose TypeRef
    // normally has different row numbers in the two images. Compare its
    // shape in each scope, then retain the verified sealed MethodDef.
    if (!address && !type->foreign->closed_owner && (ins.op == 0x28 || ins.op == 0x6f) &&
        name == "GetEnumerator") {
        Shape result(module_, signature);
        if (result.take({0x20, 0}) && local_cursor::int_interface(result, "IEnumerator`1", 8)) {
            const auto owner_key = type->foreign->types.at(type->definition);
            register_cursors(plan, {owner_key});
            const auto found = bindings_.cursors_.find(owner_key);
            if (found == bindings_.cursors_.end()) invalid("unresolved imported cursor factory", 4);
            const auto open = plan.overrides.at(owner_key).at(local_cursor::Open);
            Signature factory{{Kind::Object, found->second.projection}, {}, true};
            plan.calls.emplace(ins.operand, Call{std::move(factory), {Kind::Object, owner_key}, open});
            if (ins.op == 0x6f) plan.overrides.try_emplace(ins.operand);
            return true;
        }
    }
    metadata::MethodSignatureTree caller_nodes;
    if (value_call) caller_nodes = metadata::read_method_signature(module_.pe, module_.tables, ins.operand);
    const auto same_node_kinds = [](const metadata::TypeNode& a, const metadata::TypeNode& b) {
        if (a.kind != b.kind || a.children.size() != b.children.size()) return false;
        for (size_t i = 0; i < a.children.size(); ++i)
            if (a.children[i].kind != b.children[i].kind) return false;
        return true;
    };
    const auto end = end_row(source, type->definition, 6);
    uint32_t token = 0;
    const auto first = source.tables.get(2, type->definition & rid_mask, 5);
    charge_members(member_budget_, first, end);
    for (auto row = first; row < end; ++row) {
        const auto& method = source.image.methods.at(row - 1);
        if (method.name != name) continue;
        const auto formal = address ? exception_argument(source, method.token) : Type{};
        if (handle != Type{} || formal != Type{}) {
            if (handle.kind != formal.kind || ins.op != 0xfe06 || !(method.flags & 0x10u)) continue;
        } else if (list) {
            Signature remote;
            const bool matches = receiver_list
                ? imported_list_instance(source, method.token, type->foreign->single_argument(), remote)
                : imported_list_signature(source, method.token, remote);
            if (!matches || remote.parameters != slots.parameters || remote.result != slots.result) continue;
        } else if (value_call) {
            Signature remote;
            if (!value_member_signature(source, method.token, remote, type->foreign) ||
                remote.instance != value_sig.instance || remote.result != value_sig.result ||
                remote.parameters != value_sig.parameters) continue;
            const auto remote_nodes = metadata::read_method_signature(source.pe, source.tables, method.token);
            if (remote_nodes.signature.children.size() != caller_nodes.signature.children.size()) continue;
            bool kinds_ok = true;
            for (size_t i = 0; i < caller_nodes.signature.children.size(); ++i) {
                if (!same_node_kinds(caller_nodes.signature.children[i], remote_nodes.signature.children[i])) {
                    kinds_ok = false;
                    break;
                }
            }
            if (!kinds_ok) continue;
        } else if (callback.empty()) {
            if (!same_signature(module_, ins.operand, source, row, 6)) continue;
        } else {
            bool remote_del = false, remote_obj = false;
            if (rich_signature_key(source, method.token, resolve_foreign_class,
                                   remote_del, remote_obj) != callback) continue;
        }
        if (token && static_probe) return false;
        if (token) invalid("ambiguous imported method", 4);
        token = method.token;
    }
    if (!token && static_probe) return false;
    if (!token) invalid("missing imported method", 4);
    const auto& target = source.image.methods.at((token & rid_mask) - 1);
    const bool is_static = (target.flags & 0x10u) != 0;
    if (list && is_static == receiver_list) invalid("wrong imported list receiver", 3);
    bool delegate_static = false;
    if (fallback || static_probe) {
        // The scalar graph cannot own an application exception or a static
        // delegate field. Select the typed importer only when the public body
        // actually constructs an exception or accesses a static delegate field.
        if (!is_static || !plain_method(source, target, true, !callback.empty()) ||
            (callback.empty() && !plain_signature(source, target)) || target.il_size > 65536) return false;
        if (static_probe) {
            if ((target.flags & 7u) != 6 || target.il_size > discovery_budget_) return false;
            discovery_budget_ -= target.il_size;
        }
        Function body;
        body.method = &target;
        decode(source, body);
        const bool exception_match = (fallback || projected_static) &&
            std::any_of(body.code.begin(), body.code.end(), [&](const Instruction& site) {
                if (site.op != 0x73) return false;
                if (site.operand >> 24 == 10 && type->foreign->exception_view) {
                    const auto ref = exception_reference(*type->foreign->exception_view, site.operand, bindings_);
                    return ref.projected && owners_.count(ref.projected) &&
                           source.tables.string(source.tables.get(10, site.operand & rid_mask, 1)) == ".ctor";
                }
                if (site.operand >> 24 != 6) return false;
                const auto owner = source.owners.find(site.operand);
                if (owner == source.owners.end()) return false;
                const auto& view = type->foreign->exception_view;
                if (view && exception_base(*view, owner->second) && !exception_base(source, owner->second)) return true;
                return fallback && type->foreign->types.count(owner->second) && exception_base(source, owner->second);
            });
        delegate_static = delegate_static_candidate &&
            std::any_of(body.code.begin(), body.code.end(), [&](const Instruction& site) {
                if ((site.op != 0x7e && site.op != 0x7f && site.op != 0x80) || (site.operand >> 24) != 4)
                    return false;
                const auto owner = source.owners.find(site.operand);
                if (owner == source.owners.end() || owner->second != type->definition) return false;
                try {
                    const auto f = source.field(site.operand);
                    return f.is_static && f.type.kind == Kind::Delegate && (f.type.token >> 24) == 0x1b;
                } catch (...) {
                    return false;
                }
            });
        if (!exception_match && !delegate_static) return false;
    } else if (is_static && !list && !address && !caller_has_delegate && !value_call) return false;
    if (address && (target.name == ".ctor" || target.name == ".cctor" ||
        (ins.op == 0xfe07 && is_static))) invalid("invalid imported delegate target", 3);
    const auto projected = type->foreign->types.at(type->definition);
    // An ldftn on a nonvirtual method of a sealed closed class uses the
    // same exact projected body as a direct call. It cannot select a slot.
    if (type->foreign->closed_owner && ((address && ins.op != 0xfe06) ||
        (ins.op == 0x28 && target.name == ".ctor" && (caller.method->name != ".ctor" ||
         (parent != projected && module_.classes.at(caller.owner).base != projected) ||
         module_.classes.at(projected).sealed))))
        invalid("unsupported closed imported method");
    const auto access = target.flags & 7u;
    const bool base_ctor = (access == 4 || access == 5) && target.name == ".ctor" &&
        ins.op == 0x28 && caller.method->name == ".ctor" &&
        (parent == projected || module_.classes.at(caller.owner).base == projected);
    if (access != 6 && !base_ctor) invalid("inaccessible imported method", 3);
    if (exception_base(module_, projected)) invalid("unsupported imported exception member");
    if ((ins.op == 0x73 && (target.name != ".ctor" || (!owner_is_value && !allowed_instance(module_, projected)))) ||
        (target.name == ".ctor" && (ins.op == 0x6f || (target.flags & 0x1800u) != 0x1800u)))
        invalid("invalid imported constructor call", 3);
    if ((target.flags & 0x0400u) && ins.op != 0x6f && ins.op != 0xfe07)
        invalid("direct call to imported abstract method", 3);
    if (value_call) {
        if (owner_is_value) materialize_value_owner(plan, *type->foreign, type->definition);
        const auto mat = [&](Type t) {
            if (t.kind == Kind::Struct || t.kind == Kind::StructAddress || t.kind == Kind::StructArray)
                materialize_value(plan, struct_element_token(t));
        };
        mat(value_sig.result);
        for (const auto p : value_sig.parameters) mat(p);
    }
    // A static MemberRef can also name an ordinary managed call or a
    // projected exception method. Keep its delegate address site distinct.
    // ldvirtftn names a declaration and selects a concrete target at run
    // time. Only ldftn needs a body for the referenced method itself.
    const auto key = bind_method(*type->foreign, token,
                                 fallback || (projected_static && !value_call) || delegate_static || ins.op == 0xfe06,
                                 !callback.empty());
    if (is_static && address) ins.operand = 0xe5000000u | (ins.operand & rid_mask);
    const auto& body = type->foreign->scope.methods.at(token);
    auto bound = value_call ? value_sig : body.signature;
    if (imported_list_body(bound) != list || (list && (bound.instance != receiver_list ||
        bound.result != slots.result || bound.parameters != slots.parameters)))
        invalid("mismatched imported list signature", 3);
    if (type->foreign->single_argument().token) {
        if (bound.result == type->foreign->single_argument()) bound.result = type->foreign->projected_argument;
        for (auto& parameter : bound.parameters) {
            if (parameter == type->foreign->single_argument()) parameter = type->foreign->projected_argument;
        }
    }
    if (handle != Type{}) {
        if (bound.parameters.size() != 1 || bound.parameters[0].kind != handle.kind ||
            bound.instance || bound.result.kind != Kind::I32)
            invalid("invalid imported exception delegate", 3);
        // Keep the definition in its own scope for body verification.
        // The call exposed to the consumer uses its own TypeRef.
        bound.parameters[0] = handle;
    }
    if (!callback.empty()) {
        bound = callback_reference(module_, ins.operand, std::move(bound));
        const auto project_callback = [&](Type original, Type local) {
            if (original.kind != Kind::Delegate && local.kind != Kind::Delegate) return;
            const bool valid_original = (original.token >> 24) == 0x1b || embedded_delegate(original.token) ||
                                        inline_delegate(original.token);
            const bool valid_local = (local.token >> 24) == 0x1b || embedded_delegate(local.token) ||
                                     inline_delegate(local.token);
            if (original.kind != Kind::Delegate || local.kind != Kind::Delegate ||
                !valid_original || !valid_local)
                invalid("unbound imported callback type", 3);
            const auto entry = type->foreign->delegates.emplace(original.token, local.token);
            if (entry.first->second != local.token) invalid("ambiguous imported callback type", 3);
            if (!plan.delegate_signatures.count(local.token)) {
                Signature invoke;
                if (reflective_delegate_signature(module_, local.token, invoke))
                    plan.delegate_signatures.emplace(local.token, std::move(invoke));
            }
        };
        project_callback(body.signature.result, bound.result);
        for (size_t i = 0; i < bound.parameters.size(); ++i)
            project_callback(body.signature.parameters.at(i), bound.parameters[i]);
    }
    Call binding{std::move(bound), {owner_is_value ? Kind::Struct : Kind::Object, projected}, key};
    if (parent) {
        if (target.name != ".ctor" || parent != projected) invalid("invalid derived constructor target", 3);
        binding.id = ins.operand;
        ins.operand = ++next_call_;
    }
    plan.calls.emplace(ins.operand, std::move(binding));
    if (address && (target.flags & 0x40u)) {
        virtual_address(plan, *type->foreign, token, ins.operand);
    } else if (ins.op == 0x6f) {
        virtual_call(plan, *type->foreign, token, ins.operand);
    } else if (ins.op == 0xfe07) {
        plan.overrides.try_emplace(ins.operand);
    }
    return true;
}

bool InstanceImports::field(Plan& plan, const Function& caller, Instruction& ins) {
    const auto* type = owner(ins.operand);
    const auto receiver = derived_receiver(module_, caller);
    if (!type && receiver.token && (ins.operand >> 24) == 10) {
        // A field declared on a grandparent names its own G<!0>, not
        // necessarily the TypeSpec of the immediate base constructor.
        const auto parent = module_.tables.get(10, ins.operand & rid_mask, 0);
        if ((parent & 7u) == 4) {
            Shape spec(module_, module_.tables.blob(module_.tables.get(27, parent >> 3, 0)));
            const auto edge = derived_edge(spec, caller.declaring_arguments.size());
            const auto root = derived_root(module_, receiver.token);
            if (root && (edge.parent >> 24) == 1 && projected_parent(edge, caller.declaring_arguments) == root)
                type = &owners_.at(root);
        }
    }
    if (!type) return false;
    const auto& source = *type->foreign->module;
    const bool derived_access = receiver.token && type->foreign->closed_owner &&
        derived_root(module_, receiver.token) == type->foreign->types.at(type->definition);
    const auto token = resolve_field(module_, ins.operand, source, type->definition, type->foreign->types,
                                     member_budget_, derived_access);
    const bool family = derived_access && (source.tables.get(4, token & rid_mask, 0) & 7u) != 6;
    if (type->foreign->closed_owner && ins.op != 0x7b && ins.op != 0x7d)
        invalid("unsupported imported closed field operation");
    ins.operand = bind_field(*type->foreign, token, plan);
    if (family) bindings_.family_fields_.insert(ins.operand);
    return true;
}

#include "vm/typed/instance_cursor.inc"
#include "vm/typed/instance_iterator.inc"

void InstanceImports::prepare(Foreign& foreign, Function& fn, Plan& plan, size_t& remaining_il,
                              size_t& remaining_data, size_t& sites) {
    const auto& source = foreign.exception_view ? *foreign.exception_view : *foreign.module;
    const Contracts::OwnerScope owner_scope(contracts_.get(), foreign);
    const auto& method = *fn.method;
    if (uint64_t{method.max_stack} + method.local_count + method.parameter_count + 1 > 65536)
        invalid("imported frame limit", 7);
    // A foreign frame can pass through, combine, remove or store delegates
    // bound through its signature or delegate fields. No new target is minted here.
    const auto resolve_foreign_class = [&](uint32_t def) -> uint32_t {
        if (const auto hit = foreign.types.find(def); hit != foreign.types.end()) return hit->second;
        if (contracts_ && (def >> 24) == 2) {
            for (const auto& need : contracts_->requested) {
                if (need.second->source == foreign.module && need.second->definition == def)
                    return need.first;
            }
        }
        return 0;
    };
    const auto resolve_caller_class = [&](uint32_t ref) -> uint32_t {
        if ((ref >> 24) != 1) return 0;
        if (owners_.count(ref) || (contracts_ && contracts_->requested.count(ref))) return ref;
        return 0;
    };
    const auto ensure_delegate = [&](uint32_t source_spec) -> bool {
        if ((source_spec >> 24) != 0x1b) return false;
        if (foreign.delegates.count(source_spec)) return true;
        const auto blob = source.tables.blob(source.tables.get(27, source_spec & rid_mask, 0));
        const auto key_bytes = canonical_delegate_blob_key(source, blob.offset, blob.size, true,
                                                           resolve_foreign_class);
        if (key_bytes.empty()) return false;
        uint32_t projected = match_caller_delegate(module_, key_bytes, resolve_caller_class);
        if (!projected) {
            if ((source_spec & rid_mask) > 0xffffu) invalid("imported delegate token limit", 7);
            projected = 0x6f000000u | (foreign.scope_id << 16) | (source_spec & 0xffffu);
        }
        foreign.delegates.emplace(source_spec, projected);
        if (!plan.delegate_signatures.count(projected)) {
            Signature invoke;
            if (!reflective_delegate_signature(source, source_spec, invoke)) return false;
            const auto rewrite = [&](Type& slot) {
                if (slot.kind == Kind::Object && slot.token) {
                    const auto mapped = resolve_foreign_class(slot.token);
                    if (!mapped) invalid("unprojected imported delegate argument", 3);
                    slot.token = mapped;
                }
            };
            rewrite(invoke.result);
            for (auto& p : invoke.parameters) rewrite(p);
            plan.delegate_signatures.emplace(projected, std::move(invoke));
        }
        return true;
    };
    const auto callback = [&](Type type) {
        return type.kind == Kind::Delegate && foreign.delegates.count(type.token);
    };
    if (fn.signature.result.kind == Kind::Delegate && !callback(fn.signature.result))
        invalid("unsupported imported delegate result");
    const bool closed_static = foreign.closed_owner && !fn.signature.instance && !foreign.constructor &&
        foreign.single_argument() != Type{} && source.classes.at(fn.owner).abstract;
    if (foreign.closed_owner && !closed_static) {
        // Freeze the complete slot set even when another entry only reads
        // fields that are not mentioned in this particular constructor.
        const auto first = source.tables.get(2, foreign.closed_owner & rid_mask, 4);
        const auto end = end_row(source, foreign.closed_owner, 4);
        charge_members(member_budget_, first, end);
        for (auto row = first; row < end; ++row) {
            if (!(source.tables.get(4, row, 0) & 0x10u))
                bind_closed_field(foreign, 0x04000000u | row, plan);
        }
    }
    // Admit handlers for verified static targets and callback consumers.
    // Keep exception tables and isinst in the callee scope through verification.
    const bool dispatch = (!foreign.closed_owner || closed_static) && (method.flags & 0x10u);
    const auto exception_type = [&](uint32_t token, uint32_t il = 0) {
        Type type{Kind::Object};
        if (!catch_all(source, token)) {
            const auto root = exception_base(source, token);
            const auto* name = root ? framework_exception_name(source, root) : nullptr;
            if (name && root != token && token >> 24 == 2 && !foreign.types.count(token)) {
                // A private leaf can escape through a public base even if
                // the caller has no TypeRef for the exact thrown type.
                if (!foreign.types.count(root)) {
                    for (uint32_t rid = 1; rid <= module_.tables.count(1); ++rid) {
                        const auto ref = 0x01000000u | rid;
                        const auto* candidate = framework_exception_name(module_, ref);
                        if (candidate && std::string_view(candidate) == name) {
                            foreign.types.emplace(root, ref);
                            break;
                        }
                    }
                }
                if (foreign.types.count(root)) {
                    std::vector<uint32_t> added;
                    project_class(foreign, token, &added);
                    for (const auto definition : added) {
                        const auto key = foreign.types.at(definition);
                        plan.classes.emplace(key, module_.classes.at(key));
                    }
                }
            }
            if (!name || (root != token && !foreign.types.count(token)))
                fail(method.token, il, 5, "unsupported imported exception type");
            type = {Kind::Exception, token};
            if (root != token) foreign.scope.exception_bases.emplace(token, root);
            foreign.scope.exceptions.emplace(root, name);
        }
        if (foreign.scope.types.emplace(token, type).first->second != type)
            invalid("conflicting imported exception type", 3);
    };
    bool list = imported_list_body(fn.signature);
    const auto* slots = local_cursor::find(foreign.scope, fn.owner);
    const bool helper = foreign.cleanup_helpers.count(method.token) != 0;
    const bool factory = foreign.iterator_factories.count(method.token) != 0;
    const bool iterator = foreign.iterator_types.count(fn.owner) != 0;
    const bool open = iterator && slots && slots->count(local_cursor::Open) &&
        slots->at(local_cursor::Open) == method.token;
    const bool cursor = factory || helper ||
        (slots && std::any_of(slots->begin(), slots->end(),
            [&](const auto& slot) { return slot.second == method.token; }));
    const auto enclosing = cursor ? source.classes.at(fn.owner).enclosing : 0;
    const bool class_argument = imported_reference_body(fn);
    if (class_argument) {
        if (method.local_signature || method.local_count) invalid("unsupported class argument locals");
    } else {
        fn.locals = iterator || foreign.closed_owner || foreign.list_owner || !fn.method_arguments.empty()
            ? closed_locals(source, method, fn.method_arguments, fn.declaring_arguments) : source.locals(method);
    }
    constexpr Type list_iterator{Kind::IntListEnumerator};
    const bool enumerate = !cursor && fn.signature.instance && method.name != ".ctor" &&
        std::find(fn.locals.begin(), fn.locals.end(), list_iterator) != fn.locals.end();
    list = list || enumerate;
    // A verified instance can use the same physical catch types and filter
    // IL as a static method. Retain cursor and list cleanup restrictions.
    // Exception construction and access are valid even when a method
    // propagates a fault without declaring a local handler.
    // Require the actual MethodSemantics role, declaring type and exact
    // property signature for nonvirtual instance and static accessors.
    const auto property_accessor = [&](bool is_static) {
        if ((foreign.closed_owner && !closed_static) ||
            (method.flags & 0x857u) != (is_static ? 0x816u : 0x806u) ||
            (!closed_static && !plain_signature(source, method)))
            return false;
        const bool write = fn.signature.result == Type{};
        const auto role = write ? 1u : 2u;
        if (pending_accessors_ & role) return false;
        const auto& t = source.tables;
        const auto* body = source.image.bytes.data() + method.signature_offset;
        const auto argument = closed_static ? foreign.single_argument().kind : Kind::Void;
        const auto value = property_signature::accessor(body, method.signature_size, write, is_static, argument);
        if (value == Kind::Void) return false;
        charge_members(member_budget_, 0, t.count(24));
        uint32_t property = 0;
        for (uint32_t i = 1; i <= t.count(24); ++i) {
            if (t.get(24, i, 1) != (method.token & rid_mask) || t.get(24, i, 0) != role) continue;
            const auto association = t.get(24, i, 2);
            if (property || !(association & 1u)) return false;
            property = association >> 1;
        }
        if (!property || property > t.count(23)) return false;
        const auto blob = t.blob(t.get(23, property, 2));
        const auto* sig = source.image.bytes.data() + blob.offset;
        if (property_signature::declaration({reinterpret_cast<const char*>(sig), blob.size}, argument) != value ||
            sig[0] != (is_static ? 0x08 : 0x28) ||
            sig[1] + static_cast<uint32_t>(write) != method.parameter_count ||
            sig[2] != (write ? body[3 + sig[1]] : body[2]) ||
            !std::equal(sig + 3, sig + 3 + sig[1], body + 3)) return false;
        charge_members(member_budget_, 0, t.count(21));
        for (uint32_t i = 1; i <= t.count(21); ++i) {
            if (t.get(21, i, 0) != (fn.owner & rid_mask)) continue;
            const auto end = i == t.count(21) ? t.count(23) + 1 : t.get(21, i + 1, 1);
            return property >= t.get(21, i, 1) && property < end;
        }
        return false;
    };
    const bool ctor_body = !foreign.closed_owner && !cursor && !iterator && !list && !foreign.list_owner &&
        fn.signature.instance && method.name == ".ctor" && !method.has_sections;
    const bool instance_errors = !cursor && !iterator && !list && !foreign.list_owner &&
        fn.signature.instance && fn.method_arguments.empty() && method.name != ".ctor" &&
        ((source.classes.at(fn.owner).sealed && (foreign.closed_owner ? fn.owner == foreign.closed_owner :
            plain_signature(source, method))) || property_accessor(false));
    const bool static_property = dispatch && !foreign.list_owner && fn.method_arguments.empty() &&
        property_accessor(true);
    if (closed_static && !static_property) invalid("invalid closed static property signature", 3);
    if (source.classes.at(fn.owner).initializer && !foreign.closed_owner && !foreign.list_owner && !static_property)
        invalid("unsupported initialized imported member");
    const bool instance_handlers = method.has_sections && instance_errors;
    const bool handlers = dispatch || instance_handlers;
    const bool value_body = !foreign.closed_owner && !foreign.list_owner && !cursor && !iterator && !list &&
        (source.classes.at(fn.owner).value_type || signature_has_value(fn.signature));
    if (value_body) {
        if (foreign.scope.classes.empty()) foreign.scope.classes = source.classes;
        if (!foreign.scope.dependencies) foreign.scope.dependencies = plan.dependencies;
        const auto mat_local = [&](Type type) {
            const auto elem = struct_element_token(type);
            if ((type.kind == Kind::Struct || type.kind == Kind::StructAddress || type.kind == Kind::StructArray) &&
                (elem >> 24) == 2 && importable_value(source, elem, true)) {
                materialize_value_owner(plan, foreign, elem);
            }
        };
        if (source.classes.at(fn.owner).value_type) materialize_value_owner(plan, foreign, fn.owner);
        mat_local(fn.signature.result);
        for (const auto p : fn.signature.parameters) mat_local(p);
        const auto record_narrow = [&](Type type, size_t index) {
            if (type.kind == Kind::I32 && type.token >= 3 && type.token <= 7) {
                if (fn.storage.empty()) fn.storage.resize(fn.signature.parameters.size() + 1);
                fn.storage[index] = static_cast<uint8_t>(type.token);
            }
        };
        record_narrow(fn.signature.result, 0);
        for (size_t i = 0; i < fn.signature.parameters.size(); ++i)
            record_narrow(fn.signature.parameters[i], i + 1);
    }
    for (const auto type : fn.locals) {
        if (enumerate && type == list_iterator) continue;
        if (callback(type) || (list && type == Type{Kind::IntList})) continue;
        if (type.kind == Kind::Delegate && !foreign.closed_owner && ensure_delegate(type.token)) continue;
        if (type.kind == Kind::Object && !foreign.closed_owner && (type.token >> 24) == 2 &&
            resolve_foreign_class(type.token)) continue;
        // Restrict image-relative and array locals to the verified closed
        // argument or its matching vector. A token from another PE cannot
        // be carried over to the caller's frame map.
        if (foreign.closed_owner && type != Type{}) {
            if (std::any_of(foreign.declaring.begin(), foreign.declaring.end(),
                [type](Type value) { return type == value || type == imported_vector(value); })) continue;
            if (std::any_of(fn.method_arguments.begin(), fn.method_arguments.end(),
                [type](Type value) { return type == imported_vector(value); })) continue;
        }
        // A leave from MoveNext spills its Boolean return value to a local.
        if (cursor && method.has_sections && type == Type{Kind::I32, 2}) continue;
        if (iterator && type.kind == Kind::Object &&
            ((open && type.token == foreign.iterator_types.at(fn.owner)) ||
             (foreign.closed_owner && type.token == foreign.closed_type))) continue;
        if (cursor && type.kind == Kind::Object && type.token && foreign.types.count(type.token) &&
            (type.token == fn.owner || type.token == enclosing)) continue;
        if (value_body) {
            const auto elem = struct_element_token(type);
            if ((type.kind == Kind::Struct || type.kind == Kind::StructAddress || type.kind == Kind::StructArray) &&
                (elem >> 24) == 2 && importable_value(source, elem, true)) {
                materialize_value_owner(plan, foreign, elem);
                continue;
            }
            if (type.kind == Kind::Object && (type.token >> 24) == 2 && foreign.types.count(type.token)) continue;
            if (type.kind == Kind::I32 && type.token >= 2 && type.token <= 9) continue;
            if (!type.token && (type.kind == Kind::Array || type.kind == Kind::ObjectArray ||
                                type.kind == Kind::StringArray || type.kind == Kind::ByRef)) continue;
            if (type.kind == Kind::NativeAddress) continue;
        }
        if (dispatch && type == Type{Kind::ExceptionDispatch}) continue;
        if ((dispatch || instance_errors) && type.kind == Kind::Exception) {
            exception_type(type.token);
            continue;
        }
        if (ctor_body && type.kind == Kind::I32 && type.token >= 2 && type.token <= 9) continue;
        if (ctor_body && (type.kind == Kind::Object || type.kind == Kind::Struct) &&
            foreign.types.count(type.token)) continue;
        if (type.token || (type.kind != Kind::I32 && type.kind != Kind::I64 &&
            type.kind != Kind::F32 && type.kind != Kind::F64 && type.kind != Kind::Object &&
            type.kind != Kind::String)) invalid("unsupported imported local");
    }
    decode(source, fn);
    if (handlers && method.has_sections) {
        decode_handlers(source, fn);
        if (instance_handlers && fn.handlers.empty()) invalid("missing imported exception region", 3);
        for (const auto& handler : fn.handlers) {
            if (handler.catch_type) exception_type(handler.catch_type);
        }
    } else if (method.has_sections) {
        // Only the checked MoveNext slot can import a cursor fault.
        const auto is_slot = [&](local_cursor::Slot slot) {
            return slots && (iterator || !slots->count(local_cursor::Open)) &&
                   slots->count(slot) && slots->at(slot) == method.token;
        };
        const bool move = is_slot(local_cursor::Move);
        if (!enumerate && !move && !is_slot(local_cursor::Dispose))
            invalid("unsupported imported exception region");
        decode_handlers(source, fn);
        if (fn.handlers.empty()) invalid("missing imported cursor cleanup", 3);
        for (const auto& handler : fn.handlers) {
            if (handler.catch_type || handler.filter != UINT32_MAX || handler.fault != move ||
                (enumerate && !list_cleanup(source, fn, handler)))
                invalid("unsupported imported cursor handler");
        }
    }
    for (auto& ins : fn.code) {
        Call iteration;
        const bool iterator_call = enumerate && (ins.op == 0x28 || ins.op == 0x6f) &&
            bind_imported_list_cursor(source, fn, ins.operand, ins.constraint, iteration);
        if (ins.tail || (ins.constraint && !iterator_call) || ins.alignment || ins.is_volatile ||
            (ins.read_only && !(value_body && ins.op == 0x8f)))
            invalid("unsupported imported prefix");
        if (iterator_call) {
            if (iteration.owner == list_iterator && (ins.op == 0x6f) != (ins.constraint != 0))
                invalid("invalid imported enumerator dispatch", 3);
            if (plan.dependencies) {
                const auto bytes = plan.dependencies->bind_list_cursor(source, fn, iteration, ins.constraint);
                if (bytes && !foreign.scope.calls.count(ins.operand)) {
                    if (plan.external.size() + plan.linked_calls.size() + plan.sequences.size() + sites >= 128)
                        invalid("external call limit", 7);
                    if (bytes > remaining_il) invalid("external IL limit", 7);
                    remaining_il -= bytes;
                    ++sites;
                }
            }
            const auto& previous = foreign.scope.calls.emplace(ins.operand, iteration).first->second;
            if (previous.builtin != iteration.builtin || previous.id != iteration.id ||
                previous.method != iteration.method || previous.owner != iteration.owner)
                invalid("conflicting imported enumerator binding", 3);
            if (ins.op == 0x6f) foreign.scope.overrides.try_emplace(ins.operand);
            if (!foreign.calls.count(ins.operand)) foreign.calls.emplace(ins.operand, ++next_call_);
            continue;
        }
        if (foreign.list_owner && (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d ||
            ((ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) && (ins.operand >> 24) != 10)))
            invalid("unsupported closed list dependency");
        // A local newobj in an imported constructor must have a real
        // MethodDef and a concrete, already admitted class in this image.
        // Keep newarr in the defining scope until the ordinary verifier has
        // checked the original type token and each array operation.
        const bool graph_ctor = !foreign.closed_owner && !dispatch && !iterator && !cursor && !list &&
            method.name == ".ctor" && static_class_graph::supported(source.classes.at(fn.owner));
        const bool nested_ctor = graph_ctor && ins.op == 0x73 && (ins.operand >> 24) == 6;
        if (class_argument && ins.op == 0x8c) {
            if (ins.operand >> 24 != 27) fail(method.token, ins.il, 3, "expected class argument TypeSpec");
            const auto spec = metadata::read_type_spec(source.pe, source.tables, ins.operand, {0, 1});
            if (spec.type.kind != metadata::ElementType::MethodVar || spec.type.variable)
                fail(method.token, ins.il, 3, "invalid imported class variable");
            ins.operand = ++next_call_;
            foreign.scope.types.emplace(ins.operand, fn.method_arguments.front());
        } else if (!class_argument && fn.signature.instance && !fn.method_arguments.empty() && ins.op == 0x8c) {
            if (ins.operand >> 24 != 27) fail(method.token, ins.il, 3, "expected generic box TypeSpec");
            const auto spec = metadata::read_type_spec(source.pe, source.tables, ins.operand,
                {static_cast<uint32_t>(fn.declaring_arguments.size()),
                 static_cast<uint32_t>(fn.method_arguments.size())});
            if (spec.type.kind != metadata::ElementType::MethodVar ||
                spec.type.variable >= fn.method_arguments.size())
                fail(method.token, ins.il, 3, "invalid imported generic box variable");
            const auto boxed = fn.method_arguments[spec.type.variable];
            if (boxed != Type{Kind::String} && boxed != Type{Kind::Object})
                fail(method.token, ins.il, 5, "unsupported imported generic box type");
            ins.operand = ++next_call_;
            foreign.scope.types.emplace(ins.operand, boxed);
        } else if (graph_ctor && ins.op == 0x8d) {
            const auto token = ins.operand;
            if (token >> 24 != 2 || !foreign.types.count(token) ||
                !static_class_graph::supported(source.classes.at(token)))
                fail(method.token, ins.il, 5, "unsupported imported array constructor element");
            const Type element{Kind::Object, token};
            if (foreign.scope.types.emplace(token, element).first->second != element)
                invalid("inconsistent imported array constructor type", 3);
        } else if (graph_ctor && (ins.op == 0x8e || ins.op == 0x9a || ins.op == 0xa2)) {
            continue;
        } else if (value_body && value_type_opcode(ins.op)) {
            const auto token = ins.operand;
            if ((token >> 24) == 2 && importable_value(source, token, true)) {
                materialize_value_owner(plan, foreign, token);
                const Type element{Kind::Struct, token};
                if (foreign.scope.types.emplace(token, element).first->second != element)
                    invalid("inconsistent imported value operand", 3);
            } else if ((token >> 24) == 2 && foreign.types.count(token)) {
                const Type element{Kind::Object, token};
                if (foreign.scope.types.emplace(token, element).first->second != element)
                    invalid("inconsistent imported class operand", 3);
            } else if ((token >> 24) == 1 || (token >> 24) == 0x1b) {
                const auto element = source.type(token);
                if (element.token && element.kind != Kind::Object && element.kind != Kind::StructArray &&
                    !rectangular_type(element))
                    fail(method.token, ins.il, 5, "unsupported imported value type operand");
                if (foreign.scope.types.emplace(token, element).first->second != element)
                    invalid("inconsistent imported framework operand", 3);
            } else {
                fail(method.token, ins.il, 5, "unsupported imported value type operand");
            }
        } else if (value_body && value_indirect_or_array_opcode(ins.op)) {
            continue;
        } else if ((dispatch || instance_errors || value_body || ctor_body) && !foreign.list_owner && ins.op == 0x72) {
            if (!foreign.scope.literals.count(ins.operand)) {
                try {
                    auto literal = metadata::UserStringHeap(source.pe).read(
                        ins.operand, method.il_offset + ins.il + 1, remaining_data / 2);
                    remaining_data -= literal.size() * 2;
                    foreign.scope.literals.emplace(ins.operand, std::move(literal));
                } catch (const metadata::ParseError& e) {
                    fail(method.token, ins.il, e.status, e.reason);
                }
            }
        } else if ((dispatch || instance_errors) && ins.op == 0x75) {
            exception_type(ins.operand, ins.il);
        } else if (handlers && !fn.handlers.empty() && ins.op == 0xfe11) {
            if (std::none_of(fn.handlers.begin(), fn.handlers.end(), [&](const Handler& h) {
                    return h.filter != UINT32_MAX && h.handler && &fn.code.at(h.handler - 1) == &ins;
                })) fail(method.token, ins.il, 3, "orphaned imported endfilter");
        } else if (handlers && !fn.handlers.empty() &&
                   (ins.op == 0xdc || ins.op == 0xdd || ins.op == 0xde || ins.op == 0xfe1a)) {
            continue;
        } else if (ins.op == 0x74 && (ins.operand >> 24) == 0x1b) {
            const auto type = source.type(ins.operand);
            if (!callback(type)) fail(method.token, ins.il, 3, "invalid imported delegate cast");
            foreign.scope.types.emplace(ins.operand, type);
        } else if (closed_static && (ins.op == 0x7e || ins.op == 0x80)) {
            // The MemberRef names G<!0>. Substitute the actual argument
            // here and rebind the original operand in check_closed_static_field.
            const auto binding = close_static_field(source, ins.operand, {}, foreign.declaring,
                                                    method.token, plan.dependencies.get());
            auto field = binding.field;
            if (binding.source || binding.declaring_arguments != foreign.declaring ||
                field.owner != fn.owner || !field.is_static || (ins.op == 0x80 && field.read_only) ||
                !internal_access(source, fn.owner, binding.definition) ||
                (field.type != Type{Kind::I32} && field.type != Type{Kind::String}) ||
                (field.storage_element != 8 && field.storage_element != 14))
                fail(method.token, ins.il, 5, "unsupported closed property field");
            field.owner_instance = fn.owner_instance;
            field.definition = binding.definition;
            ins.operand = 0xff800000u | (binding.definition & rid_mask);
            foreign.scope.fields.emplace(ins.operand, field);
            foreign.scope.reference_statics = plan.reference_statics;
        } else if (static_property && (ins.op == 0x7e || ins.op == 0x80)) {
            // Verify the original FieldDef in its defining image. A public
            // accessor may reach its own private backing field, but this
            // does not grant the caller an independent field binding.
            if (ins.operand >> 24 != 4 || !source.owners.count(ins.operand) ||
                source.owners.at(ins.operand) != fn.owner ||
                !internal_access(source, fn.owner, ins.operand))
                fail(method.token, ins.il, 3, "invalid static property field owner");
            const auto field = source.field(ins.operand);
            const auto blob = source.tables.blob(source.tables.get(4, ins.operand & rid_mask, 2));
            const auto* sig = source.image.bytes.data() + blob.offset;
            if (!field.is_static || (ins.op == 0x80 && field.read_only) ||
                blob.size != 2 || sig[0] != 6 || (sig[1] != 8 && sig[1] != 14) ||
                field.type != Type{property_signature::value(sig[1])})
                fail(method.token, ins.il, 5, "unsupported static property field");
            foreign.scope.fields.emplace(ins.operand, field);
            foreign.scope.reference_statics = plan.reference_statics;
        } else if (!closed_static && !static_property && !foreign.closed_owner && !foreign.list_owner &&
                   (ins.op == 0x7e || ins.op == 0x7f || ins.op == 0x80)) {
            if (ins.operand >> 24 != 4 || !source.owners.count(ins.operand) ||
                source.owners.at(ins.operand) != fn.owner ||
                !internal_access(source, fn.owner, ins.operand))
                fail(method.token, ins.il, 3, "invalid static delegate field owner");
            const auto field = source.field(ins.operand);
            if (!field.is_static || field.type.kind != Kind::Delegate || (field.type.token >> 24) != 0x1b)
                fail(method.token, ins.il, 5, "unsupported imported static field");
            bind_field(foreign, ins.operand, plan);
        } else if (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d) {
            if ((iterator || factory) && (ins.operand >> 24) == 10) {
                const auto binding = close_instance_field(source, ins.operand, fn.method_arguments,
                                                           fn.declaring_arguments, method.token);
                const auto owner = factory ? source.owners.at(foreign.iterator_factories.at(method.token)) : fn.owner;
                // A nested state machine may capture its enclosing closed instance.
                // Resolution of the physical field still checks visibility in that image.
                const bool outer = iterator && foreign.closed_owner && enclosing == foreign.closed_owner &&
                    binding.field.owner == enclosing && cursor && (ins.op == 0x7b ||
                    (ins.op == 0x7d && (helper || !fn.handlers.empty()) && !binding.field.read_only));
                if (ins.op == 0x7c || (!outer && binding.field.owner != owner) ||
                    binding.declaring_arguments.size() != 1 || binding.declaring_arguments.front() != Type{Kind::I32})
                    fail(method.token, ins.il, 3, "wrong iterator field receiver");
                const auto receiver = outer ? foreign.closed_type : foreign.iterator_types.at(owner);
                ins.operand = closed_instance_field(receiver, binding.definition);
                if (!foreign.fields.count(ins.operand)) fail(method.token, ins.il, 3, "missing iterator field");
                continue;
            }
            if (foreign.closed_owner) {
                const auto binding = close_instance_field(source, ins.operand, {}, fn.declaring_arguments,
                                                           method.token);
                if (ins.op == 0x7c || binding.field.owner != fn.owner ||
                    binding.declaring_arguments != fn.declaring_arguments)
                    fail(method.token, ins.il, 3, "wrong imported closed field receiver");
                ins.operand = imported_field_key(foreign.closed_type, foreign.declaring, binding.definition);
                if (!foreign.fields.count(ins.operand))
                    fail(method.token, ins.il, 3, "unbound imported closed field");
                list = list || foreign.scope.fields.at(ins.operand).type == Type{Kind::IntList};
                continue;
            }
            if (dispatch && ins.operand >> 24 == 10) {
                const auto ref = exception_reference(source, ins.operand, bindings_);
                if (!ref.projected || !owners_.count(ref.projected))
                    fail(method.token, ins.il, 3, "invalid imported exception field owner");
                const auto& target = owners_.at(ref.projected);
                auto& image = *target.foreign;
                const auto field = resolve_field(source, ins.operand, *image.module, target.definition,
                                                 image.types, member_budget_);
                const auto key = bind_field(image, field, plan);
                auto local = plan.fields.at(key);
                local.owner = ref.local;
                foreign.scope.fields.emplace(key, local);
                foreign.fields.emplace(key, key);
                ins.operand = key;
                continue;
            }
            if (value_body && (ins.operand >> 24) == 4 && source.owners.count(ins.operand) &&
                source.classes.at(source.owners.at(ins.operand)).value_type) {
                materialize_value_owner(plan, foreign, source.owners.at(ins.operand));
                bind_value_field(foreign, ins.operand, plan);
                if (!internal_access(source, fn.owner, ins.operand))
                    fail(method.token, ins.il, 3, "inaccessible foreign value field");
                continue;
            }
            bind_field(foreign, ins.operand, plan);
            list = list || foreign.scope.fields.at(ins.operand).type == Type{Kind::IntList};
            // A nested iterator can update its enclosing instance. Never
            // lend addresses of private captures or write readonly fields.
            const auto attributes = source.tables.get(4, ins.operand & rid_mask, 0);
            const bool captured = enclosing && source.owners.at(ins.operand) == enclosing &&
                (attributes & 0x17u) == 1 && (ins.op == 0x7b ||
                    (ins.op == 0x7d && (helper || !fn.handlers.empty()) && !(attributes & 0x20u)));
            if (!captured && !internal_access(source, fn.owner, ins.operand))
                fail(method.token, ins.il, 3, "inaccessible foreign field");
        } else if (ins.op == 0x28 || ins.op == 0x6f || nested_ctor ||
                   ((cursor || list || dispatch || instance_errors || value_body || ctor_body) && ins.op == 0x73)) {
            if (foreign.closed_owner && (ins.operand >> 24) == 43 &&
                ins.op == (source.classes.at(foreign.closed_owner).sealed ? 0x28u : 0x6fu)) {
                const auto row = foreign.closed_owner & rid_mask;
                charge_members(member_budget_, source.tables.get(2, row, 5), end_row(source, foreign.closed_owner, 6));
                charge_members(member_budget_, 0, source.tables.count(42));
                charge_members(member_budget_, 0, source.tables.count(44));
                const auto bound_helper = imported_helper(source, fn, ins.operand);
                if (!bound_helper.method) fail(method.token, ins.il, 3, "wrong imported helper receiver");
                const auto key = bind_closed_generic(foreign, *bound_helper.method, bound_helper.arguments);
                const auto& body = foreign.scope.methods.at(key);
                Call call{body.signature, {Kind::Object, foreign.closed_type}, bound_helper.method->token};
                call.specialization = key;
                call.id = ins.operand;
                // The same MethodSpec may represent both Helper<int> and
                // Helper<string> at this offset in different source frames.
                ins.operand = ++next_call_;
                foreign.scope.calls.emplace(ins.operand, std::move(call));
                foreign.calls.emplace(ins.operand, ins.operand);
                if (ins.op == 0x6f) {
                    // The source frame sees the original MethodSpec. At run time
                    // dispatch in the caller graph, including closed local subclasses.
                    const Type receiver{Kind::Object, foreign.types.at(foreign.closed_owner)};
                    plan.calls.emplace(ins.operand, Call{body.signature, receiver, key});
                    plan.overrides.try_emplace(ins.operand);
                    closed_overrides(plan, ins.operand, foreign, key, *bound_helper.method, bound_helper.arguments);
                }
                continue;
            }
            if (foreign.iterator_forwards.count(method.token)) {
                const auto key = foreign.iterator_forwards.at(method.token);
                const auto& body = foreign.scope.methods.at(key);
                Call call;
                if (ins.op == 0x28 && forwarded_sequence(source, method, ins.operand) == body.method->token) {
                    call = {body.signature, {Kind::Object, fn.owner}, body.method->token};
                    call.id = ins.operand;
                    call.specialization = key;
                } else if (ins.op == 0x6f && forwarded_open(source, ins.operand)) {
                    const auto ctor = foreign.iterator_factories.at(body.method->token);
                    const auto object = source.owners.at(ctor);
                    const auto& targets = foreign.scope.overrides.at(object);
                    if (!targets.count(local_cursor::Open)) invalid("missing sequence opening slot", 3);
                    const auto target = targets.at(local_cursor::Open);
                    const auto& opening = foreign.scope.methods.at(target);
                    if (opening.owner != object || opening.signature.result != body.signature.result)
                        invalid("invalid sequence opening slot", 3);
                    call = {opening.signature, body.signature.result, target};
                    foreign.scope.overrides.try_emplace(ins.operand);
                } else {
                    fail(method.token, ins.il, 3, "unsupported iterator forwarding call");
                }
                const auto site = foreign.scope.calls.emplace(ins.operand, call);
                if (!site.second && (site.first->second.method != call.method ||
                                     site.first->second.specialization != call.specialization))
                    invalid("conflicting iterator forwarding site", 3);
                if (!foreign.calls.count(ins.operand)) foreign.calls.emplace(ins.operand, ++next_call_);
                continue;
            }
            if (iterator || factory) {
                if ((ins.operand >> 24) != 10) fail(method.token, ins.il, 3, "expected iterator MemberRef");
                if ((source.tables.get(10, ins.operand & rid_mask, 0) & 7u) == 4) {
                    iterator_method(foreign, fn, ins);
                    continue;
                }
            }
            // C# emits a direct MemberRef on G<!0> when the constructor
            // calls a property setter, including a private setter. Bind it
            // in this source frame without giving the caller that access.
            if (foreign.closed_owner && ins.op == 0x28 && (ins.operand >> 24) == 10 &&
                (source.tables.get(10, ins.operand & rid_mask, 0) & 7u) == 4) {
                if (foreign.scope.calls.count(ins.operand)) continue;
                const auto owner_row = foreign.closed_owner & rid_mask;
                charge_members(member_budget_, source.tables.get(2, owner_row, 5),
                               end_row(source, foreign.closed_owner, 6));
                charge_members(member_budget_, 0, source.tables.count(42));
                charge_members(member_budget_, 0, source.tables.count(44));
                const auto closed = metadata::close_method_spec(source.pe, source.tables, ins.operand,
                    instance_argument_nodes(source, foreign.declaring), {});
                if (closed.declaring_type != foreign.closed_owner || !closed.arguments.empty() ||
                    !same_instantiation(source, closed.declaring_arguments, foreign.declaring) ||
                    (closed.method_token >> 24) != 6 || !internal_access(source, fn.owner, closed.method_token))
                    fail(method.token, ins.il, 3, "wrong imported closed call receiver");
                const auto& target = source.image.methods.at((closed.method_token & rid_mask) - 1);
                if (target.name == ".ctor") fail(method.token, ins.il, 5, "unsupported constructor chaining");
                bind_method(foreign, closed.method_token);
                const auto& actual = foreign.scope.methods.at(closed.method_token);
                foreign.scope.calls.emplace(ins.operand,
                    Call{actual.signature, {Kind::Object, foreign.closed_type}, closed.method_token});
                foreign.calls.emplace(ins.operand, ++next_call_);
                continue;
            }
            if (!foreign.closed_owner && source.classes.at(fn.owner).is_interface) {
                if (ins.op != 0x6f || !contracts_)
                    fail(method.token, ins.il, 5, "unsupported imported interface default call");
                contracts_->default_interface_call(*this, foreign, fn, plan, ins);
                continue;
            }
            Call call;
            const bool original = list && bind_imported_list(source, fn, ins, foreign.scope, plan,
                                                             remaining_il, sites, call);
            if (!original) {
                const auto ref = dispatch && !foreign.list_owner && ins.op == 0x73
                    ? exception_reference(source, ins.operand, bindings_) : ExceptionReference{};
                if (ref.projected && owners_.count(ref.projected)) {
                    try {
                        call = exception_constructor(source, ins.operand, ref.local, owners_.at(ref.projected),
                                                     foreign.scope);
                    } catch (const metadata::ParseError& e) {
                        fail(method.token, ins.il, e.status, e.reason);
                    }
                } else if (!dispatch || foreign.list_owner || ins.op != 0x73 ||
                           !derived_exception(source, ins.operand, method.token, call)) {
                    call = bind_call(source, ins.operand, method.token);
                }
            }
            if (nested_ctor && (call.builtin != Builtin::None || call.method != ins.operand ||
                call.owner.kind != Kind::Object || !foreign.types.count(call.owner.token) ||
                !static_class_graph::supported(source.classes.at(call.owner.token)) ||
                !call.signature.instance || call.signature.result != Type{} ||
                source.owners.at(call.method) != call.owner.token ||
                source.image.methods.at((call.method & rid_mask) - 1).name != ".ctor"))
                fail(method.token, ins.il, 3, "invalid nested imported constructor");
            const bool value_ctor = value_body && ins.op == 0x73 && call.builtin == Builtin::None &&
                (ins.operand >> 24) == 6 && ins.operand == call.method && call.signature.instance &&
                call.signature.result == Type{} &&
                source.image.methods.at((call.method & rid_mask) - 1).name == ".ctor" &&
                ((call.owner.kind == Kind::Struct && importable_value(source, call.owner.token, true)) ||
                 (call.owner.kind == Kind::Object && foreign.types.count(call.owner.token)));
            const bool matrix_ctor = value_body && ins.op == 0x73 &&
                call.builtin == Builtin::ArrayExtension && call.id == static_cast<uint32_t>(ArrayOp::MatrixCtor);
            if ((dispatch || instance_errors) && !value_ctor && !matrix_ctor && ins.op == 0x73 &&
                call.builtin != Builtin::ExceptionCtor &&
                !(list && call.builtin == Builtin::IntList))
                fail(method.token, ins.il, 5, dispatch ? "unsupported imported static allocation"
                                                       : "unsupported imported instance allocation");
            // Reuse only the checked parameterless System.GC.Collect()
            // service. The source module still verifies its MemberRef.
            const bool collect = (foreign.closed_owner || value_body) && ins.op == 0x28 && (ins.operand >> 24) == 10 &&
                call.builtin == Builtin::GCCollect && call.method == ins.operand && call.owner == Type{} &&
                !call.signature.instance && call.signature.parameters.empty() && call.signature.result == Type{} &&
                call.id == static_cast<uint32_t>(GCOperation::Collect);
            // The compiler's GetEnumerator performs the thread and state checks.
            // Bind only the existing Environment service on the exact runtime TypeRef.
            bool thread_id = false;
            if (iterator && (open || method.name == ".ctor") && ins.op == 0x28 &&
                call.builtin == Builtin::AppDomain && call.method == ins.operand && call.owner == Type{} &&
                !call.signature.instance && call.signature.parameters.empty() &&
                call.signature.result == Type{Kind::I32}) {
                const auto row = ins.operand & rid_mask;
                const auto parent = source.tables.get(10, row, 0);
                thread_id = (parent & 7) == 1 && runtime_type(source, parent >> 3, "Environment") &&
                    source.tables.string(source.tables.get(10, row, 1)) == "get_CurrentManagedThreadId" &&
                    Shape(source, source.tables.blob(source.tables.get(10, row, 2))).end({0, 0, 8});
            }
            // bind_call resolved the exact framework TypeRef and constructor
            // signature in this image. Do not admit arbitrary allocations or
            // a MethodDef carrying a different image's exception identity.
            const bool exception_member = instance_errors && ins.operand >> 24 == 10 &&
                call.method == ins.operand && !call.specialization && call.signature.instance &&
                call.owner.kind == Kind::Exception && call.owner.token >> 24 == 1;
            const bool construct_error = exception_member && ins.op == 0x73 &&
                call.builtin == Builtin::ExceptionCtor && (!call.id || call.id == static_cast<uint32_t>(ExceptionOp::Cause));
            const bool inspect_error = exception_member && ins.op == 0x6f &&
                (call.builtin == Builtin::ExceptionInner || call.builtin == Builtin::ExceptionBase);
            if (foreign.closed_owner && !iterator && call.builtin != Builtin::ObjectCtor && !collect && !original &&
                !construct_error && !inspect_error && !(list && ins.op == 0x73 && call.builtin == Builtin::ExceptionCtor))
                fail(method.token, ins.il, 5, "unsupported closed method dependency");
            if (original || thread_id) {
                // Its MemberRef is verified against this PE in verify_instance_frame.
            } else if (list && ins.op == 0x73 && call.builtin == Builtin::IntList &&
                       call.owner == Type{Kind::IntList} &&
                       (call.id == static_cast<uint32_t>(ListOp::Construct) ||
                        call.id == static_cast<uint32_t>(ListOp::CapacityCtor))) {
                // Constructors keep their existing allocation path.
            } else if (call.builtin == Builtin::None && ins.operand >> 24 == 6 && ins.operand == call.method) {
                if (!internal_access(source, fn.owner, call.method))
                    fail(method.token, ins.il, 3, "inaccessible foreign method");
                if (ins.op == 0x73 && !nested_ctor && !value_ctor && (!cursor || !slots->count(local_cursor::Open) ||
                    slots->at(local_cursor::Open) != method.token || call.owner != fn.signature.result ||
                    source.image.methods.at((call.method & rid_mask) - 1).name != ".ctor"))
                    invalid("invalid imported cursor constructor", 3);
                if (value_ctor && call.owner.kind == Kind::Struct)
                    materialize_value_owner(plan, foreign, call.owner.token);
                bool forwarded = false;
                for (const auto type : call.signature.parameters) {
                    if (type.kind != Kind::Delegate) continue;
                    if (!callback(type)) fail(method.token, ins.il, 3, "invalid forwarded delegate type");
                    forwarded = true;
                }
                const bool cleanup_call = cursor && slots && !fn.handlers.empty() && ins.op == 0x28 &&
                    call.owner == Type{Kind::Object, fn.owner} && source.owners.at(call.method) == fn.owner &&
                    call.signature.instance && call.signature.parameters.empty() && call.signature.result == Type{};
                if (cleanup_call && slots->at(local_cursor::Dispose) == call.method) {
                    // A MoveNext fault can directly call the already checked
                    // Dispose slot, whose own body may contain finally regions.
                    if (slots->at(local_cursor::Move) != method.token || !foreign.methods.count(call.method))
                        invalid("invalid imported cursor disposal", 3);
                    register_method(foreign, call.method, call.signature);
                } else if (ctor_body && ins.op == 0x28 &&
                           source.image.methods.at((call.method & rid_mask) - 1).name == ".ctor") {
                    bind_ctor(foreign, call.method);
                } else {
                    bind_method(foreign, call.method, false, forwarded);
                    if (cleanup_call) {
                        const auto& target = source.image.methods.at((call.method & rid_mask) - 1);
                        // Only a private, nonvirtual instance helper reached
                        // directly from this iterator can use its captures.
                        if ((target.flags & 7u) == 1 && !(target.flags & (0x10u | 0x40u | 0x800u)))
                            foreign.cleanup_helpers.insert(call.method);
                    }
                }
            } else if (construct_error || ((dispatch || ctor_body) && !foreign.list_owner && ins.op == 0x73 &&
                       call.builtin == Builtin::ExceptionCtor && call.owner.kind == Kind::Exception &&
                       !call.id && call.signature.instance && call.signature.parameters.size() <= 2)) {
                exception_type(call.owner.token, ins.il);
                for (const auto& parameter : call.signature.parameters)
                    if (parameter.kind == Kind::Exception) exception_type(parameter.token, ins.il);
                if (call.owner.token >> 24 == 2) {
                    const auto& ctor = source.image.methods.at((call.method & rid_mask) - 1);
                    foreign.scope.exceptions.emplace(call.owner.token, ctor.type);
                }
            } else if (ctor_body && (call.builtin == Builtin::StringLength ||
                       call.builtin == Builtin::StringEqual || call.builtin == Builtin::StringNotEqual ||
                       call.builtin == Builtin::StringConcat || call.builtin == Builtin::StringIsNullOrEmpty)) {
                // Pure string operations allowed in imported constructors.
            } else if ((cursor || list || handlers) && ins.op == 0x73 && call.builtin == Builtin::ExceptionCtor &&
                       call.owner.kind == Kind::Exception && call.owner.token >> 24 == 1 && !call.id &&
                       call.signature.instance && call.signature.parameters.empty()) {
                const auto* name = framework_exception_name(source, call.owner.token);
                if (!name) invalid(cursor ? "unsupported imported cursor exception" : "unsupported imported exception");
                foreign.scope.exceptions.emplace(call.owner.token, name);
            } else if (inspect_error || (dispatch && !foreign.list_owner && ins.op == 0x6f &&
                       call.builtin == Builtin::ExceptionInner)) {
                // Share the existing VM exception object's inner slot across
                // frames. Other property implementations retain their route.
                if (call.id || !call.signature.instance || !call.signature.parameters.empty() ||
                    call.signature.result != call.owner)
                    fail(method.token, ins.il, 3, "invalid imported exception getter");
                exception_type(call.owner.token, ins.il);
            } else if (collect || ((cursor || list || dispatch || instance_errors) && ins.op == 0x28 &&
                       (ins.operand >> 24) == 10 && call.builtin == Builtin::GCCollect &&
                       call.method == ins.operand && call.id == static_cast<uint32_t>(GCOperation::Collect) &&
                       call.owner == Type{} && !call.signature.instance && call.signature.parameters.empty() &&
                       call.signature.result == Type{})) {
                plan.reference_statics = true;
            } else if (call.builtin == Builtin::ExceptionExtra && call.method == ins.operand &&
                       (ins.operand >> 24) == 10 && !call.specialization) {
                const auto op = static_cast<ExceptionOp>(call.id);
                if (call.signature.instance != (ins.op == 0x6f) ||
                    (op != ExceptionOp::DispatchThrow && op != ExceptionOp::StaticThrow &&
                     op != ExceptionOp::Capture && op != ExceptionOp::SourceException))
                    fail(method.token, ins.il, 5, "unsupported imported exception service");
            } else if (call.builtin == Builtin::DelegateInvoke && ins.op == 0x6f) {
                if (!callback(call.owner)) invalid("invalid imported callback receiver", 3);
            } else if (ins.op == 0x28 && call.builtin == Builtin::Atomic &&
                       (ins.operand >> 24) == 43 && call.signature.result.kind == Kind::Delegate &&
                       callback(call.signature.result)) {
                // Atomic delegate field update (e.g. Interlocked.CompareExchange<D>)
                // is verified against the field's exact type and mutability in verify_instance_frame.
            } else if (ins.op == 0x28 && (call.builtin == Builtin::Combine ||
                       call.builtin == Builtin::Remove || call.builtin == Builtin::RemoveAll)) {
                if (foreign.delegates.empty())
                    fail(method.token, ins.il, 3, "missing imported delegate parameter");
            } else if (value_body && (value_array_extension(call) ||
                       (ins.op == 0x28 && (call.builtin == Builtin::ArrayCopy || call.builtin == Builtin::ArrayClear)) ||
                       (ins.op == 0x6f && call.builtin == Builtin::StringLength))) {
                // Matrix methods, Array.Copy, Array.Clear and String.get_Length in imported value bodies.
            } else if (call.builtin != Builtin::ObjectCtor || ins.op != 0x28) {
                invalid("unsupported imported call");
            }
            foreign.scope.calls.emplace(ins.operand, std::move(call));
            if (ins.op == 0x6f) foreign.scope.overrides.try_emplace(ins.operand);
            if (!foreign.calls.count(ins.operand)) foreign.calls.emplace(ins.operand, ++next_call_);
            if (ins.op == 0x6f && (ins.operand >> 24) == 6)
                virtual_call(plan, foreign, ins.operand, foreign.calls.at(ins.operand));
        } else if (!ordinary_instruction(ins.op) && !((cursor || list) && ins.op == 0x7a) &&
                   (fn.handlers.empty() || ins.op < 0xdc || ins.op > 0xde)) {
            fail(method.token, ins.il, 5, "unsupported opcode in imported instance body");
        }
    }
}

void InstanceImports::project(Foreign& foreign, Function& fn, Plan& plan, uint32_t key) {
    fn.origin = &foreign.module->image;
    const auto declaring = fn.owner;
    if (foreign.list_owner) fn.owner_instance = 0;
    fn.owner = foreign.types.at(fn.owner);
    const bool iterator = foreign.iterator_types.count(fn.owner_instance) != 0;
    const bool factory = foreign.iterator_factories.count(fn.method->token) != 0;
    const bool forwarding = foreign.iterator_forwards.count(fn.method->token) != 0;
    if (foreign.closed_owner || iterator) fn.owner_instance = 0;
    // The frame map already identifies the projected type. Its
    // owner_instance is zero by design. Use that verified projection as
    // the guard key, distinct from low, sequential closed-owner ids.
    const auto& cls = foreign.module->classes.at(declaring);
    const bool closed_static = !fn.signature.instance && foreign.closed_owner && !foreign.constructor &&
        fn.declaring_arguments.size() == 1 && cls.abstract;
    const bool guarded = !fn.signature.instance && !foreign.closed_owner && !foreign.list_owner && cls.initializer;
    if (guarded || closed_static) {
        if ((closed_static ? (fn.owner & 0xff000000u) != imported_instance_tag : (fn.owner >> 24) != 1) ||
            cls.generic != closed_static || !plan.dependencies)
            invalid("invalid initialized static property owner", 3);
        // The List<T> binder can already have projected this abstract
        // class. Only share its exact defining declaration.
        if (plan.classes.count(fn.owner)) {
            const auto prior = list_owners_.find(fn.owner);
            if (!closed_static || cls.initializer || prior == list_owners_.end() ||
                prior->second.module != foreign.module || prior->second.definition != declaring ||
                prior->second.spec != foreign.scope_id)
                invalid("conflicting static property projection", 3);
        }
        ClosedOwner owner{{declaring}, cls.initializer, (cls.attributes & 0x100000u) != 0,
                          fn.origin, plan.dependencies.get()};
        if (closed_static) owner.identity.push_back(static_cast<uint64_t>(foreign.single_argument().kind) << 32);
        const auto& bound = plan.closed_owners.try_emplace(fn.owner, owner).first->second;
        if (bound.defining_image != fn.origin || bound.generation != owner.generation ||
            bound.identity != owner.identity || bound.initializer != cls.initializer ||
            bound.before_field_init != owner.before_field_init)
            invalid("inconsistent static property initializer", 3);
    }
    const auto project_object = [&](uint32_t token) -> uint32_t {
        if (const auto hit = foreign.types.find(token); hit != foreign.types.end()) return hit->second;
        if (contracts_ && (token >> 24) == 2) {
            for (const auto& need : contracts_->requested) {
                if (need.second->source == foreign.module && need.second->definition == token)
                    return need.first;
            }
        }
        invalid("unsupported imported object projection", 3);
    };
    if (fn.signature.result.kind == Kind::Object &&
        ((!foreign.closed_owner && fn.signature.result.token >> 24 == 2) || factory || iterator || forwarding))
        fn.signature.result.token = project_object(fn.signature.result.token);
    const auto project_type = [&](Type& type) {
        if (foreign.single_argument().token && type == foreign.single_argument()) type = foreign.projected_argument;
        if (type.kind == Kind::Struct || type.kind == Kind::StructAddress || type.kind == Kind::StructArray) {
            const auto elem = struct_element_token(type);
            if ((elem >> 24) == 2 && foreign.types.count(elem)) {
                const auto mapped = foreign.types.at(elem);
                if (const auto rank = struct_matrix_rank(type)) {
                    if ((mapped >> 24) != 1) invalid("unbound imported matrix type");
                    type = struct_matrix_type(mapped, rank);
                } else {
                    type.token = mapped;
                }
            }
        }
        if (type.kind == Kind::Object && !foreign.closed_owner && (type.token >> 24) == 2)
            type.token = project_object(type.token);
        if (type.kind == Kind::Delegate && type.token) type.token = foreign.delegates.at(type.token);
        if (type.kind == Kind::Exception && type.token >> 24 == 1 &&
            runtime_type(*foreign.module, type.token & rid_mask, "Exception")) {
            // The imported body was verified in the defining module.
            // Its exposed parameter must name the caller's System.Exception,
            // including when rebuilding a retained delegate without ldftn.
            if (!caller_exception_) {
                for (uint32_t row = 1; row <= module_.tables.count(1); ++row) {
                    if (!runtime_type(module_, row, "Exception")) continue;
                    if (caller_exception_) invalid("ambiguous caller exception type");
                    caller_exception_ = 0x01000000u | row;
                }
                if (!caller_exception_) invalid("missing caller exception type");
            }
            type.token = caller_exception_;
        }
    };
    const auto project_signature = [&](Signature& signature) {
        project_type(signature.result);
        for (auto& parameter : signature.parameters) project_type(parameter);
    };
    // Assign private keys only after the original framework TypeRefs
    // passed verification. The caller need not mention those types at all.
    std::map<uint32_t, uint32_t> exceptions;
    const auto project_exception = [&](uint32_t token) {
        const auto base = foreign.scope.exception_bases.find(token);
        if (base != foreign.scope.exception_bases.end()) {
            const auto key = foreign.types.at(token);
            const auto root = exception_base(module_, key);
            plan.exceptions.emplace(root, foreign.scope.exceptions.at(base->second));
            plan.exception_bases.emplace(key, root);
            if (plan.types.emplace(key, Type{Kind::Exception, key}).first->second != Type{Kind::Exception, key})
                invalid("conflicting linked exception", 3);
            return key;
        }
        const auto found = exceptions.find(token);
        if (found != exceptions.end()) return found->second;
        const auto key = ++next_call_;
        if (key >> 24 != 0xe4) invalid("imported type key limit", 7);
        auto type = foreign.scope.types.at(token);
        if (type.kind == Kind::Exception) {
            type.token = key;
            plan.exceptions.emplace(key, foreign.scope.exceptions.at(token));
        }
        plan.types.emplace(key, type);
        exceptions.emplace(token, key);
        return key;
    };
    const bool class_argument = imported_reference_body(fn);
    if (class_argument) {
        const auto original = fn.method_arguments.front();
        auto& argument = fn.method_arguments.front();
        argument.token = bindings_.project(*fn.origin, original.token);
        if (!argument.token) invalid("unprojected class argument", 3);
        for (auto& parameter : fn.signature.parameters)
            if (parameter == original) parameter = argument;
    }
    project_signature(fn.signature);
    for (auto& local : fn.locals) {
        if (local.kind == Kind::Object && local != foreign.single_argument() &&
            (local.token >> 24 == 2 || (iterator && local.token)))
            local.token = project_object(local.token);
        // Closed frame maps retain the defining PE's exception local
        // declarations. The frame stores an exception ID, never this
        // token. Project the operational catch and isinst operands below.
        if (local.kind == Kind::Exception) {
            if (!foreign.closed_owner) local.token = project_exception(local.token);
        } else project_type(local);
    }
    for (auto& h : fn.handlers)
        if (h.catch_type) h.catch_type = project_exception(h.catch_type);
    std::map<uint32_t, uint32_t> projected_operands;
    const bool value_body = !foreign.closed_owner && !foreign.list_owner &&
        (foreign.module->classes.at(declaring).value_type || signature_has_value(fn.signature));
    for (auto& ins : fn.code) {
        if (ins.op == 0x72) {
            // All 24 bits belong to the original #US offset. Preserve
            // 0x70 for the entry image and encode its 255 foreign scopes
            // injectively in the remaining byte values across plans.
            // A closed class uses its TypeSpec row for method keys, but
            // literals share the declaring assembly's physical #US heap.
            const auto image_scope = foreign.closed_owner ? images_.at(foreign.module).scope_id : foreign.scope_id;
            const auto scope = image_scope == 0x70 ? 0u : image_scope;
            const auto literal_key = (scope << 24) | (ins.operand & rid_mask);
            plan.literals.try_emplace(literal_key, std::move(foreign.scope.literals.at(ins.operand)));
            ins.operand = literal_key;
        } else if (value_body && value_type_opcode(ins.op) && foreign.scope.types.count(ins.operand)) {
            auto type = foreign.scope.types.at(ins.operand);
            project_type(type);
            if ((type.kind == Kind::Struct || type.kind == Kind::Object) && type.token &&
                (ins.operand >> 24) == 2) {
                ins.operand = type.token;
                if (plan.types.emplace(ins.operand, type).first->second != type)
                    invalid("conflicting imported value operand", 3);
            } else {
                auto& mapped = projected_operands[ins.operand];
                if (!mapped) {
                    mapped = ++next_call_;
                    if (mapped >> 24 != 0xe4) invalid("imported type key limit", 7);
                    plan.types.emplace(mapped, type);
                }
                ins.operand = mapped;
            }
        } else if (ins.op == 0x8c) {
            const auto boxed = class_argument ? fn.method_arguments.front() : foreign.scope.types.at(ins.operand);
            if (!plan.types.emplace(ins.operand, boxed).second)
                invalid("conflicting imported class box", 3);
        } else if (ins.op == 0x8d) {
            ins.operand = foreign.types.at(ins.operand);
            const Type element{Kind::Object, ins.operand};
            if (plan.types.emplace(ins.operand, element).first->second != element)
                invalid("conflicting imported vector element", 3);
        } else if (ins.op == 0x75) {
            ins.operand = project_exception(ins.operand);
        } else if (ins.op == 0x74) {
            auto type = foreign.scope.types.at(ins.operand);
            project_type(type);
            ins.operand = ++next_call_;
            if (plan.types.emplace(ins.operand, type).first->second != type)
                invalid("conflicting imported delegate cast", 3);
        } else if (ins.op == 0x7e || ins.op == 0x7f || ins.op == 0x80) {
            if (const auto mapped = foreign.fields.find(ins.operand); mapped != foreign.fields.end()) {
                ins.operand = mapped->second;
                continue;
            }
            if (ins.op == 0x7f) invalid("unsupported imported static field address");
            // Projection runs after all caller-side closed owners have been
            // interned. Reuse the image, TypeDef and FieldDef identity used
            // by ordinary static MemberRef accesses and persistent slots.
            auto field = foreign.scope.fields.at(ins.operand);
            if (closed_static) {
                if (!field.is_static || field.owner != declaring || !field.definition || !field.owner_instance)
                    invalid("invalid closed property field", 3);
                const auto id = imported_member_id(constructed_field_tag, foreign.scope_id, field.definition);
                field.owner_instance = fn.owner;
                const auto& existing = plan.fields.try_emplace(id, field).first->second;
                if (!existing.is_static || existing.owner_instance != fn.owner || existing.type != field.type ||
                    existing.owner != declaring || existing.definition != field.definition)
                    invalid("conflicting closed property field", 3);
                ins.operand = id;
                continue;
            }
            const auto id = 0xe3000000u | (foreign.scope_id << 16) | (ins.operand & rid_mask);
            const auto existing = plan.fields.find(id);
            if (existing != plan.fields.end()) {
                const auto& bound = existing->second;
                if (!bound.is_static || !bound.owner_instance || bound.owner != field.owner ||
                    bound.definition != ins.operand || bound.type != field.type ||
                    plan.closed_owners.at(bound.owner_instance).defining_image != fn.origin)
                    invalid("conflicting static property field", 3);
            } else {
                if (plan.fields.size() >= 65536) invalid("imported field limit", 7);
                charge_members(member_budget_, 0, static_cast<uint32_t>(plan.closed_owners.size()));
                if (!field.is_static || field.owner != declaring || cls.generic || !plan.dependencies)
                    invalid("unsupported imported property owner");
                for (const auto& owner : plan.closed_owners) {
                    const auto& value = owner.second;
                    if (value.defining_image == fn.origin && value.identity.size() == 1 &&
                        value.identity.front() == field.owner && value.generation == plan.dependencies.get()) {
                        field.owner_instance = owner.first;
                        break;
                    }
                }
                if (!field.owner_instance) {
                    field.owner_instance = static_cast<uint32_t>(plan.closed_owners.size()) + 1;
                    auto [it, added] = plan.closed_owners.try_emplace(field.owner_instance);
                    if (!added) invalid("duplicate static property owner", 3);
                    auto& owner = it->second;
                    owner.identity = {field.owner};
                    owner.defining_image = fn.origin;
                    owner.generation = plan.dependencies.get();
                    owner.before_field_init = (cls.attributes & 0x100000u) != 0;
                }
                field.definition = ins.operand;
                plan.fields.emplace(id, field);
            }
            ins.operand = id;
        } else if (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d) {
            ins.operand = foreign.fields.at(ins.operand);
        } else if (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) {
            auto call = foreign.scope.calls.at(ins.operand);
            const auto linked = foreign.scope.linked_calls.find(ins.operand);
            ins.operand = foreign.calls.at(ins.operand);
            if (linked != foreign.scope.linked_calls.end()) {
                plan.linked_calls.emplace(ins.operand, linked->second);
            } else if (call.builtin == Builtin::None) {
                project_signature(call.signature);
                if (bindings_.abstract_declaration(call.method)) {
                    // Nested callvirt inside an imported ordinary default body.
                    // plan.overrides[ins.operand] was already populated in prepare.
                    call.owner.token = foreign.types.at(declaring);
                } else if (forwarding) {
                    call.signature.result.token = foreign.types.at(call.signature.result.token);
                    call.method = foreign.methods.at(call.specialization ? call.specialization : call.method);
                    call.specialization = 0;
                    call.id = 0;
                } else if (foreign.closed_owner && !iterator && !factory && call.specialization) {
                    call.method = foreign.methods.at(call.specialization);
                    call.specialization = 0;
                } else {
                    if (call.specialization && (iterator || factory)) {
                        call.specialization = 0;
                        call.id = 0;
                    }
                    call.method = foreign.methods.at(call.method);
                }
                if (!bindings_.abstract_declaration(call.method)) {
                    call.owner.token = foreign.types.at(foreign.closed_owner && !iterator && !factory
                        ? foreign.closed_owner : call.owner.token);
                }
            } else if (call.builtin == Builtin::ExceptionCtor) {
                // A constructor's cause is internal to this image. Unlike
                // an exposed delegate parameter it needs no caller TypeRef.
                for (auto& parameter : call.signature.parameters)
                    if (parameter.kind == Kind::Exception) parameter.token = project_exception(parameter.token);
                const auto& name = foreign.scope.exceptions.at(call.owner.token);
                call.owner.token = foreign.scope.exception_bases.count(call.owner.token)
                    ? project_exception(call.owner.token) : ins.operand;
                if (plan.exceptions.emplace(call.owner.token, name).first->second != name)
                    invalid("conflicting imported exception", 3);
            } else if (call.builtin == Builtin::ExceptionInner || call.builtin == Builtin::ExceptionBase) {
                call.owner.token = project_exception(call.owner.token);
                call.signature.result = call.owner;
            } else if (call.builtin == Builtin::ArrayExtension) {
                project_type(call.owner);
                project_signature(call.signature);
            } else if (call.builtin == Builtin::DelegateInvoke) {
                call.owner.token = foreign.delegates.at(call.owner.token);
                project_signature(call.signature);
            } else if (call.builtin == Builtin::Atomic && call.signature.result.kind == Kind::Delegate) {
                const auto projected_delegate = foreign.delegates.at(call.signature.result.token);
                call.signature.result.token = projected_delegate;
                for (auto& parameter : call.signature.parameters) {
                    if (parameter.kind == Kind::Delegate || parameter.kind == Kind::ReferenceAddress)
                        parameter.token = projected_delegate;
                }
            }
            plan.calls.emplace(ins.operand, std::move(call));
            if (ins.op == 0x6f) plan.overrides.try_emplace(ins.operand);
        }
    }
    if (!plan.methods.emplace(key, std::move(fn)).second)
        invalid("conflicting imported method key", 3);
}

std::vector<uint32_t> InstanceImports::expand(Plan& plan, size_t& remaining_il, size_t& remaining_data,
                                              bool rebind, size_t& sites) {
    bind_cursors(plan);
    // A prior entry can publish a virtual delegate whose MethodDef is
    // already reachable here via call or callvirt. In that case no retained
    // target needs to be appended, but CreateDelegate still needs its table.
    if (rebind) {
        for (const auto& entry : plan.methods) {
            const auto token = entry.first;
            if (token >> 24 == 6 && !plan.overrides.count(token) &&
                delegate_needs_dispatch(entry.second.method->flags)) local_virtual(plan, token);
        }
    }
    for (size_t i = rebind ? 0 : prepared_; i < queue_.size(); ++i) {
        const auto [foreign, token] = queue_[i];
        auto& fn = foreign->scope.methods.at(token);
        if (rebind && (fn.method->flags & 7u) == 6 && delegate_needs_dispatch(fn.method->flags)) {
            const auto key = foreign->methods.at(token);
            // A retained MethodInfo can name a selected override and carry
            // different arguments than any MethodSpec at this entry point.
            if (imported_closed_method(key) && !plan.overrides.count(key)) {
                virtual_call(plan, *foreign, fn.method->token, key, false, fn.method_arguments.at(0));
            } else if (constructed_instance_method(key) && scalar_virtual_slot(fn.signature) &&
                       plan.overrides.try_emplace(key).second) {
                closed_overrides(plan, key, *foreign, key, *fn.method, fn.method_arguments);
            } else if (fn.method_arguments.empty() && !imported_default_method(key) &&
                       !foreign->module->classes.at(fn.owner).is_interface && !plan.overrides.count(key)) {
                virtual_address(plan, *foreign, token, key);
            }
        }
        if (i < prepared_) continue;
        ++prepared_;
        if (plan.methods.size() + queue_.size() > 4096 || fn.method->il_size > remaining_il)
            invalid("imported graph limit", 7);
        remaining_il -= fn.method->il_size;
        try {
            prepare(*foreign, fn, plan, remaining_il, remaining_data, sites);
        } catch (const metadata::ParseError& error) {
            throw ir::Error{error.status, fn.method->token, 0, error.reason, &foreign->module->image};
        } catch (ir::Error& error) {
            if (!error.image) error.image = &foreign->module->image;
            throw;
        }
    }
    return std::exchange(local_targets_, {});
}

void InstanceImports::finish(Plan& plan, size_t& remaining_maps, const std::set<uint32_t>& static_values) {
    if (prepared_ != queue_.size() || plan.methods.size() + queue_.size() > 4096)
        invalid("imported graph limit", 7);
    // Include all resolved ancestors, even when only a leaf is caught.
    for (const auto& item : module_.classes) {
        if (!instance_projection(item.first) || item.second.instance_supported) continue;
        if (const auto root = exception_base(module_, item.first)) plan.exception_bases.emplace(item.first, root);
    }
    // A guarded layout describes data reachable through a static root.
    // It grants no authority to execute methods, allocate an unrelated
    // vector or consume the type as an independent metadata operand.
    for (const auto& image : images_) {
        const auto& foreign = image.second;
        if (!foreign.module->classes.at(0x02000001u).initializer) continue;
        if (!foreign.methods.empty() || (!plan.reference_statics && !foreign.fields.empty()))
            invalid("module-bound instance operation");
        for (const auto& type : foreign.types) {
            if (plan.types.count(type.second)) invalid("module-bound type operand");
        }
    }
    // A later entry can access fields which this entry never reads. Publish
    // every instance member of allocated classes before freezing any prefix.
    if (plan.reference_statics) {
        for (auto& item : images_) {
            auto& foreign = item.second;
            const auto& source = *foreign.module;
            std::set<uint32_t> owners;
            // An ldsfld alone can materialize an instance, even in an entry
            // which never calls its constructor or reads any of its members.
            for (const auto& slot : plan.fields) {
                const auto& field = slot.second;
                if (imported_static_value::member(slot.first) && field.type.kind == Kind::Object) {
                    // A TypeRef can be used both by ordinary value operations and by
                    // a nested static value. Only the latter needs a persistent class graph.
                    if (!field.type.token || (value_owners_.count(field.owner) && !static_values.count(field.owner)))
                        continue;
                    const auto view = owners_.find(field.type.token);
                    if (view == owners_.end()) invalid("unbound imported value class", 3);
                    if (view->second.foreign == &foreign) owners.insert(view->second.definition);
                    continue;
                }
                if (!field.is_static || !field.owner_instance || field.type.kind != Kind::Object ||
                    field.type.token >> 24 != 1 ||
                    plan.closed_owners.at(field.owner_instance).defining_image != &source.image) continue;
                const auto view = owners_.find(field.type.token);
                if (view == owners_.end() || view->second.foreign != &foreign)
                    invalid("unbound static class projection", 3);
                owners.insert(view->second.definition);
            }
            // Expand exactly the referenced layouts, not every class in
            // the assembly. Cyclic descriptors contribute only once.
            std::vector<uint32_t> pending(owners.begin(), owners.end());
            for (size_t index = 0; index < pending.size(); ++index) {
                if (pending.size() > 256) invalid("static class graph limit", 7);
                const auto current = pending[index];
                if (!static_class_graph::supported(source.classes.at(current)))
                    invalid("unsupported imported static class");
                const auto begin = source.tables.get(2, current & rid_mask, 4);
                const auto end = end_row(source, current, 4);
                if (end - begin > 64) invalid("static class member limit", 7);
                for (auto row = begin; row < end; ++row) {
                    if (source.tables.get(4, row, 0) & 0x10u) continue;
                    const auto token = 0x04000000u | row;
                    const auto projection = reference_field(source, token, foreign.types);
                    if (!projection) {
                        if (!plain_field(source, token) || !static_class_graph::scalar(source.field(token).type))
                            invalid("unsupported imported static class member");
                        continue;
                    }
                    const auto element = named_vector_element(projection);
                    const auto& child = owners_.at(element ? element : projection);
                    if (child.foreign != &foreign) invalid("invalid imported static edge", 3);
                    if (owners.insert(child.definition).second) pending.push_back(child.definition);
                }
            }
            if (source.classes.at(0x02000001u).initializer) {
                for (const auto& field : foreign.fields) {
                    if (!owners.count(source.owners.at(field.first))) invalid("unrooted module-bound field");
                }
            }
            for (const auto& method : foreign.methods) {
                const auto& fn = foreign.scope.methods.at(method.first);
                auto type = fn.owner;
                // Property-only owners cannot contribute constructed
                // receivers. Leave unrelated instance fields unprojected.
                if (source.classes.at(type).value_type) continue;
                if (!fn.signature.instance && source.classes.at(type).initializer) continue;
                while (type >> 24 == 2 && owners.insert(type).second) type = source.classes.at(type).base;
            }
            for (const auto owner : owners) {
                if (foreign.iterator_types.count(owner) || source.classes.at(owner).value_type) continue; // Frozen on registration or ValuePool-owned.
                const auto end = end_row(source, owner, 4);
                for (auto row = source.tables.get(2, owner & rid_mask, 4); row < end; ++row) {
                    if (!(source.tables.get(4, row, 0) & 0x10u))
                        bind_field(foreign, 0x04000000u | row, plan);
                }
            }
        }
    }
    const auto charge_graphs = [&](const Foreign& foreign) {
        for (const auto& edge : foreign.scope.linked_calls) {
            const auto bytes = edge.second->frame_bytes();
            if (bytes > remaining_maps) invalid("imported linked frame map limit", 7);
            remaining_maps -= bytes;
        }
    };
    for (const auto& image : images_) charge_graphs(image.second);
    for (const auto& instance : instances_) charge_graphs(instance.second);
    for (const auto& owner : list_owners_) {
        for (const auto& scope : owner.second.scopes) charge_graphs(scope.second);
    }
    std::map<const Foreign*, std::unique_ptr<Module>> reference_views;
    // Keep every original function available until the whole foreign graph
    // has passed constructor, readonly and receiver checks in its own image.
    for (const auto& entry : queue_) {
        auto& foreign = *entry.first;
        auto& fn = foreign.scope.methods.at(entry.second);
        try {
            const auto* source = foreign.exception_view ? foreign.exception_view.get() : foreign.module;
            if (imported_reference_body(fn) &&
                (fn.method_arguments.front().token & 0xff000000u) == caller_class_tag)
                source = &reference_view(foreign, fn.method_arguments.front().token, reference_views[&foreign]);
            const Contracts::OwnerScope owner_scope(contracts_.get(), foreign);
            fn.frame_map = verify_instance_frame(*source, foreign.scope, fn, bindings_,
                                                  foreign.types.at(fn.owner));
            const auto bytes = fn.frame_map->storage_bytes();
            if (bytes > remaining_maps) fail(fn.method->token, 0, 7, "imported frame map limit");
            remaining_maps -= bytes;
        } catch (ir::Error& error) {
            if (!error.image) error.image = &foreign.module->image;
            throw;
        }
    }
    for (const auto& entry : queue_) {
        auto& foreign = *entry.first;
        auto& fn = foreign.scope.methods.at(entry.second);
        if (contracts_) {
            const auto project_contract_slot = [&](Type& slot) {
                if (slot.kind != Kind::Object || !slot.token) return;
                if (foreign.closed_type && slot == foreign.single_argument() && foreign.projected_argument.token) {
                    slot = foreign.projected_argument;
                    return;
                }
                if (const auto hit = foreign.types.find(slot.token); hit != foreign.types.end()) {
                    slot.token = hit->second;
                    return;
                }
                if ((slot.token >> 24) == 2) {
                    for (const auto& need : contracts_->requested) {
                        if (need.second->source == foreign.module && need.second->definition == slot.token) {
                            slot.token = need.first;
                            return;
                        }
                    }
                }
                invalid("unsupported imported interface class scope");
            };
            project_contract_slot(fn.signature.result);
            for (auto& parameter : fn.signature.parameters) project_contract_slot(parameter);
        }
        project(foreign, fn, plan, foreign.methods.at(entry.second));
    }
}

}  // namespace novaclr::vm::typed
