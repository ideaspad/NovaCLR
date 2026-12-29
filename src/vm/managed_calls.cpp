#include "vm/managed_calls.h"
#include "vm/typed/method_invoke.h"
#include "vm/typed/linked_array_empty.h"
#include "vm/typed/dynamic_bind.h"
#include "vm/typed/web_encoder.h"
#include "vm/typed/linked_time_comparer.h"
#include "vm/typed/indirect.h"

#include "bcl/net10/layout_queries.h"
#include "metadata/generic_constraints.h"
#include "metadata/type_spec.h"
#include "metadata/linked_generic.h"
#include "metadata/linked_member.h"
#include "metadata/public_type_access.h"
#include "metadata/member_ref.h"
#include "metadata/method_identity.h"
#include "metadata/numeric_interfaces.h"
#include "vm/typed/type_attributes.h"
#include "vm/typed/custom_exception.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/calendar_types.h"
#include "vm/typed/generic.h"
#include "vm/typed/generic_number.h"
#include "vm/typed/linked_method_spec.h"
#include "vm/typed/static_interface_target.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/linked_composite.h"
#include "vm/typed/linked_builder_append.h"
#include "vm/typed/linked_string_writer.h"
#include "vm/typed/linked_conversion_callsite.h"
#include "vm/typed/linked_sequence.h"
#include "vm/typed/linked_linq_extra.h"
#include "vm/typed/linked_interpolation.h"
#include "vm/typed/linked_date_format.h"
#include "vm/typed/enum_bind.h"
#include "vm/typed/linked_timespan_text.h"
#include "vm/typed/interpolation_scope.h"
#include "vm/typed/integer_try_format.h"
#include "vm/typed/linked_span.h"
#include "vm/typed/linked_stream_array.h"
#include "vm/typed/linked_span_transfer.h"
#include "vm/typed/linked_memory_ops.h"
#include "vm/typed/linked_kvp.h"
#include "vm/typed/linked_hash_code.h"
#include "vm/typed/linked_sorted_set.h"
#include "vm/typed/int_map.h"
#include "vm/typed/network_option.h"
#include "vm/typed/linked_span_order.h"
#include "vm/typed/linked_guid.h"
#include "vm/typed/linked_bit_converter.h"
#include "vm/typed/linked_xml.h"
#include "vm/typed/linked_encoding_utf32.h"
#include "vm/typed/linked_list_add.h"
#include "vm/typed/linked_list_span.h"
#include "vm/typed/linked_list_item.h"
#include "vm/typed/linked_stack.h"
#include "vm/typed/linked_queue.h"
#include "vm/typed/linked_sorted_list.h"
#include "vm/typed/linked_value_array.h"
#include "vm/typed/linked_array_fill.h"
#include "vm/typed/linked_string_reader.h"
#include "vm/typed/linked_buffered_stream.h"
#include "vm/typed/linked_type_test.h"
#include "vm/typed/linked_decimal_calc.h"
#include "vm/typed/property_invoke.h"
#include "vm/typed/parameter_invoke.h"
#include "vm/typed/field_invoke.h"
#include "vm/typed/linked_type_query.h"
#include "vm/typed/linked_convert_base64.h"
#include "vm/typed/linked_ctor_invoke.h"
#include "vm/typed/registered_matrix.h"
#include "vm/typed/private_references.h"
#include "vm/typed/generic_matrix.h"
#include "vm/typed/linked_manifest.h"
#include "vm/typed/linked_thread_pool.h"
#include "vm/typed/linked_json_writer.h"
#include "vm/typed/atomic_access.h"
#include "vm/typed/linked_interlocked.h"
#include "vm/typed/linked_lock.h"
#include "vm/typed/sync_primitive.h"
#include "vm/typed/linked_string_slice.h"
#include "vm/typed/linked_string_casing.h"
#include "vm/typed/linked_bit_array.h"
#include "vm/typed/linked_math_helpers.h"
#include "vm/typed/linked_path.h"
#include "vm/typed/linked_encoding.h"
#include "vm/typed/linked_cancellation.h"
#include "vm/typed/linked_uri.h"
#include "vm/typed/linked_convert_hex.h"
#include "vm/typed/linked_crypto.h"
#include "vm/typed/linked_string_edit.h"
#include "vm/typed/linked_string_ops.h"
#include "vm/typed/linked_sha_hash.h"
#include "vm/typed/linked_hmac_hash.h"
#include "vm/typed/linked_big_integer.h"
#include "vm/typed/linked_enum_parse.h"
#include "vm/typed/enum_array.h"
#include "vm/typed/char_bind.h"
#include "vm/typed/strings.h"
#include "vm/typed/linked_string_format.h"
#include "vm/typed/linked_vector_io.h"
#include "vm/typed/linked_binary.h"
#include "vm/typed/linked_record.h"
#include "vm/typed/linked_runtime_info.h"
#include "vm/typed/linked_stopwatch.h"
#include "vm/typed/linked_random.h"
#include "vm/typed/linked_environment.h"
#include "vm/typed/linked_version.h"
#include "vm/typed/linked_binary_io.h"
#include "vm/typed/linked_os.h"
#include "vm/typed/linked_encoding_wide.h"
#include "vm/typed/linked_stream_text.h"
#include "vm/typed/linked_tuple_read.h"
#include "vm/typed/linked_delegate_iteration.h"
#include "vm/typed/linked_weak_ref.h"
#include "vm/typed/linked_time_format.h"
#include "vm/typed/linked_resource.h"
#include "vm/typed/linked_dto_format.h"
#include "vm/typed/tuple_bind.h"
#include "vm/typed/list_value.h"
#include "vm/typed/list_interface.h"
#include "vm/typed/set_interface.h"
#include "vm/typed/linked_hash_set.h"
#include "vm/typed/pair_collection.h"
#include "vm/typed/dictionary_cursor.h"
#include "vm/typed/linked_semaphore_slim.h"
#include "vm/typed/dictionary_lookup.h"
#include "vm/typed/dictionary_mutation.h"
#include "metadata/field_data.h"
#include "vm/typed/linked_linked_list.h"
#include "vm/typed/linked_priority_queue.h"
#include "metadata/user_string.h"
#include "vm/typed/delegate_bind.h"
#include "vm/typed/linked_linq_setops.h"

#include <algorithm>
#include <tuple>
#include <set>
#include <iterator>
#include <map>
#include <optional>
#include <string_view>
#include <tuple>
#include <utility>

#include "vm/typed/linked_thread_pool.inc"
#include "vm/typed/linked_lock_bind.inc"
#include "vm/typed/linked_value_awaiter.inc"
#include "vm/typed/linked_nullable.inc"
#include "vm/typed/linked_array_segment.inc"
#include "vm/typed/linked_lazy_bind.inc"
#include "vm/typed/linked_record.inc"
#include "vm/typed/linked_random.inc"
#include "vm/typed/linked_binary_io.inc"
#include "vm/typed/linked_binary_io_run.inc"
#include "vm/typed/linked_os.inc"
#include "vm/typed/linked_vector_io.inc"
#include "vm/typed/linked_span_transfer.inc"
#include "vm/typed/linked_date_format.inc"
#include "vm/typed/linked_cancellation.inc"
#include "vm/typed/linked_binary.inc"
#include "vm/typed/linked_dto_format.inc"
#include "vm/typed/linked_enum_parse.inc"
#include "vm/typed/linked_memory_ops.inc"
#include "vm/typed/linked_stream_text.inc"
#include "vm/typed/linked_stream_text_run.inc"

namespace novaclr::vm {
namespace {

using metadata::Image;
using metadata::MemberIdentity;
using metadata::Method;
using metadata::ParseError;

constexpr auto core_identity = typed::linked_core_identity;
constexpr std::string_view runtime_identity =
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view interop_identity =
    "System.Runtime.InteropServices, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view runtime_info_identity =
    "System.Runtime.InteropServices.RuntimeInformation, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view extensions_identity =
    "System.Runtime.Extensions, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view numerics_identity =
    "System.Runtime.Numerics, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

using Tags = std::vector<uint8_t>;
using Nodes = std::vector<metadata::TypeNode>;

bool scalar_node(const metadata::TypeNode& node) {
    using Element = metadata::ElementType;
    const auto kind = node.kind;
    return ((kind >= Element::Boolean && kind <= Element::R8) ||
            kind == Element::NativeInt || kind == Element::NativeUInt) && node.children.empty();
}

// The storage tag is part of a closure's identity, even for types with
// identical evaluation-stack representations on the current platform.
uint8_t scalar_tag(const metadata::TypeNode& node) {
    if (!scalar_node(node)) throw ParseError{5, node.file_offset, "expected closed scalar argument"};
    return static_cast<uint8_t>(node.kind);
}

Tags closed_tags(const Nodes& arguments) {
    if (arguments.size() > 8) throw ParseError{7, 0, "linked generic arity limit"};
    Tags result;
    for (const auto& node : arguments) result.push_back(scalar_tag(node));
    return result;
}

// The metadata binder preserves both argument trees in the caller's scope
// when even one argument names a third module. Resolve before projecting
// storage, and retain the immutable definition for graph and frame identity.
template<class Resolve, class Keep>
typed::LinkedArguments project_arguments(const metadata::ClosedMethodSpec& call,
                                         const typed::LinkedModules& bindings, Resolve resolve, Keep keep) {
    using Element = metadata::ElementType;
    typed::LinkedArguments result;
    const auto count = call.declaring_arguments.size() + call.arguments.size();
    const auto project = [&](const Nodes& nodes, size_t offset) {
        if (nodes.size() > 8) throw ParseError{7, 0, "linked generic arity limit"};
        Tags tags;
        tags.reserve(nodes.size());
        for (size_t i = 0; i < nodes.size(); ++i) {
            const auto& slot = nodes[i];
            const auto composite = [&] {
                if (result.enum_types.empty()) result.enum_types.resize(count);
                result.enum_types[offset + i] = keep(slot, offset + i);
                tags.push_back(typed::linked_composite);
            };
            if (slot.kind == Element::SzArray || slot.kind == Element::Array) {
                if (slot.kind == Element::SzArray && slot.children.size() == 1 && scalar_node(slot.children[0])) {
                    if (const auto vector = typed::linked_vector_tag(static_cast<uint8_t>(slot.children[0].kind))) {
                        tags.push_back(vector);
                        continue;
                    }
                }
                composite();
                continue;
            }
            const bool pair = slot.kind == Element::GenericInst;
            if (!pair && slot.kind != Element::ValueType) {
                tags.push_back(scalar_tag(slot));
                continue;
            }
            if (pair && !metadata::record_shape::record_head(slot))
                throw ParseError{5, slot.file_offset, "unsupported linked value argument"};
            const auto origin = resolve(pair ? slot.children.front() : slot, offset + i, pair ? 1u : 0u);
            const auto head = bindings.enum_storage(origin);
            const auto tag = pair ? metadata::record_shape::closed(slot, head) : head;
            if (pair && !tag) {
                composite();
                continue;
            }
            if (metadata::record_shape::is_tuple(tag)) {
                // A nested head must agree in both token and defining image.
                size_t inner = 2;
                for (size_t j = 1; j < slot.children.size(); ++j) {
                    const auto& child = slot.children[j];
                    if (!child.children.empty() &&
                        resolve(child.children.front(), offset + i, inner + 1).image != origin.image)
                        throw ParseError{5, child.file_offset, "mixed tuple argument scope"};
                    inner += 1 + child.children.size();
                }
            }
            if (!pair && (!tag || typed::linked_record_arity(tag) || !slot.children.empty()))
                throw ParseError{5, slot.file_offset, "expected a local enum"};
            if (result.enum_types.empty()) result.enum_types.resize(count);
            result.enum_types[offset + i] = origin;
            tags.push_back(tag);
        }
        return tags;
    };
    result.declaring = project(call.declaring_arguments, 0);
    result.method = project(call.arguments, result.declaring.size());
    return result;
}

void restore_record(metadata::TypeNode& node, uint8_t tag, uint32_t token) {
    using Element = metadata::ElementType;
    const auto arity = typed::linked_record_arity(tag);
    if (!arity) {
        node.kind = static_cast<Element>(tag);
        return;
    }
    node.kind = Element::GenericInst;
    node.children.resize(arity + 1u);
    node.children[0].kind = Element::ValueType;
    node.children[0].type_token = token;
    for (size_t i = 0; i < arity; ++i)
        restore_record(node.children[i + 1], metadata::record_shape::element(tag, i), token);
}

template<class Restore>
Nodes closed_nodes(const Tags& tags, const typed::LinkedArguments& caller, size_t offset, Restore restore) {
    Nodes result(tags.size());
    for (size_t i = 0; i < tags.size(); ++i) {
        if (typed::linked_vector_kind(tags[i]) != typed::Kind::Void) {
            result[i].kind = metadata::ElementType::SzArray;
            result[i].children.resize(1);
            result[i].children.front().kind = static_cast<metadata::ElementType>(tags[i] - typed::linked_vector_base);
            continue;
        }
        if (tags[i] == typed::linked_composite) {
            if (offset + i >= caller.enum_types.size()) throw ParseError{5, 0, "missing composite identity"};
            result[i] = restore(caller.enum_types[offset + i]);
            continue;
        }
        if (typed::linked_record_arity(tags[i])) {
            // Reconstruct from the checked closure, never search another
            // image for a matching type name or reinterpret a foreign RID.
            const auto token = caller.enum_token(offset + i);
            if (token >> 24 != 1) throw ParseError{5, 0, "missing forwarded value reference"};
            restore_record(result[i], tags[i], token);
            continue;
        }
        result[i].type_token = caller.enum_token(offset + i);
        result[i].kind = result[i].type_token ? metadata::ElementType::ValueType
                                             : static_cast<metadata::ElementType>(tags[i]);
    }
    return result;
}

bool constructed(const metadata::Tables& tables, uint32_t token) {
    return token >> 24 == 43 || (token >> 24 == 10 && (tables.get(10, token & 0xffffffu, 0) & 7u) == 4);
}

bool named_decimal(const metadata::Tables& tables, uint32_t token) {
    const auto table = token >> 24;
    const auto rid = token & 0xffffffu;
    if ((table != 1 && table != 2) || !rid || rid > tables.count(table))
        throw ParseError{3, 0, "invalid linked value type token"};
    return tables.string(tables.get(table, rid, 1)) == "Decimal" &&
           tables.string(tables.get(table, rid, 2)) == "System";
}

bool decimal_candidate(const MemberIdentity& ref, typed::DecimalShape& shape) {
    if (ref.signature.size() < 3 || ref.signature[1] > 32) return false;
    if (ref.signature[0]) {
        if (ref.type != "System.Decimal" || ref.signature[0] != 0x20) return false;
    } else if (std::find(ref.signature.begin() + 2, ref.signature.end(), 0x11) == ref.signature.end()) {
        return false;
    }
    if (!typed::decimal_shape(ref.signature, false, shape)) return false;
    // Some instance signatures name Decimal only through their MemberRef owner.
    if (shape.tokens.empty() && ref.assembly != runtime_identity && ref.assembly != core_identity) return false;
    if (ref.type != "System.Math" && ref.type != "System.Decimal")
        return ref.assembly.find(", PublicKeyToken=null, ") != std::string::npos;
    return typed::linked_decimal_family(ref.type, ref.name, shape.slots);
}

bool scalar(const MemberIdentity& ref) {
    const auto& sig = ref.signature;
    return sig.size() >= 3 && !sig[0] && sig[1] <= 32 && sig.size() == 3u + sig[1] &&
           std::all_of(sig.begin() + 2, sig.end(), [](uint8_t b) { return b == 8; });
}

// Only the narrow IR path lacks typed exception dispatch and static state.
// Check the entire reachable graph, including local MethodDef helpers.
bool stateless(const ir::Program& graph, const ir::Function& fn) {
    const auto& method = *fn.method;
    if (method.il_size > 4096 || !typed::linked_static_body(method)) return false;
    for (const auto& ins : fn.code) {
        switch (ins.op) {
        case ir::Op::Call: {
            const auto& callee = graph.functions.at(ins.target);
            if (callee.image == fn.image &&
                !typed::linked_module_access(*callee.method, method.type == callee.method->type))
                throw ParseError{5, 0, "inaccessible scalar method"};
            break;
        }
        case ir::Op::Intrinsic: case ir::Op::LoadStatic: case ir::Op::StoreStatic:
        case ir::Op::Div: case ir::Op::DivUn: case ir::Op::Rem: case ir::Op::RemUn:
        case ir::Op::Checked: case ir::Op::Convert: return false;
        default: break;
        }
    }
    return true;
}

struct Module {
    explicit Module(const Image& source)
        : image(source), pe(source.bytes), tables(pe), identity(metadata::token_identity(pe, tables)) {
        for (uint32_t rid = 1; rid <= tables.count(2); ++rid) {
            const auto flags = tables.get(2, rid, 0);
            if ((flags & 0x100000u) && rid != 1) continue; // BeforeFieldInit
            const auto begin = first(rid);
            const auto end = first(rid + 1);
            for (auto row = begin; row < end; ++row) {
                if (image.methods.at(row - 1).name == ".cctor") {
                    if (rid == 1) module_init = true;
                    initializers.emplace(begin, end);
                    break;
                }
            }
        }
    }

    uint32_t first(uint32_t rid) const {
        return rid <= tables.count(2) ? tables.get(2, rid, 5) : tables.count(6) + 1;
    }

    bool needs_init(const Method& method) const {
        const auto row = method.token & 0xffffffu;
        const auto next = initializers.upper_bound(row);
        return module_init || (next != initializers.begin() && row < std::prev(next)->second);
    }

    const typed::Module& view() const {
        if (!typed_view) typed_view = std::make_unique<typed::Module>(image);
        return *typed_view;
    }

    const metadata::MethodSignatureReader& signatures() const {
        if (!reader) reader = std::make_unique<metadata::MethodSignatureReader>(pe, tables);
        return *reader;
    }

    const Image& image;
    size_t index = 0;
    metadata::PeView pe;
    metadata::Tables tables;
    metadata::PublicTypeAccess access{tables};
    const std::string identity;
    mutable std::unique_ptr<typed::Module> typed_view;
    mutable std::unique_ptr<metadata::MethodSignatureReader> reader;
    bool module_init = false;
    std::map<uint32_t, uint32_t> initializers;
};

}  // namespace

bool typed::linked_decimal_candidate(const metadata::MemberIdentity& ref) {
    DecimalShape shape;
    return decimal_candidate(ref, shape);
}

struct ManagedCalls::Index final : typed::LinkedModules {
    std::unique_ptr<typed::LinkedSemaphoreSlim> semaphore_slim;
    std::unique_ptr<typed::DictionaryLookup> dictionary_lookup;
    std::unique_ptr<typed::DictionaryMutation> dictionary_mutation;
    std::unique_ptr<typed::LinkedHashSet> hash_set;
    std::unique_ptr<typed::LinkedPriorityQueue> priority_queue;
    std::map<std::pair<const Image*, uint32_t>, typed::LinkedPriorityQueueSite> priority_queue_sites;
    std::unique_ptr<typed::LinkedLinqSetOps> linq_setops;

#include "vm/typed/linked_composite.inc"
    std::array<std::unique_ptr<typed::DictionaryCursor>, typed::DictionaryCursor::Variants> dictionary_cursors;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::PairCollection>> pair_collections;
    std::array<std::unique_ptr<typed::LinkedLinkedList>, 2> linked_lists;
    std::map<std::tuple<const Image*, uint32_t, uint32_t>, typed::LinkedLinkedListSite> linked_list_sites;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::SetSlot>> set_slots;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::PropertyInvocation>> property_sites;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::ParameterInvocation>> parameter_sites;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::FieldInvocation>> field_sites;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::FieldInvocation>> field_member_sites;
    std::map<std::pair<const Image*, const Method*>, std::pair<uint32_t, uint32_t>> property_slots;
    std::set<const Image*> registered_framework;
    const Method* vector_entry = nullptr;
    bool private_scope = false;
    std::shared_ptr<typed::PrivateReferences> private_references;
    using ArraySite = std::tuple<const Image*, uint32_t, std::vector<uint64_t>>;
    std::map<ArraySite, std::unique_ptr<typed::LinkedArrayEmpty>> array_factories;
    std::map<ArraySite, std::unique_ptr<typed::LinkedNullable>> nullable_calls;
    std::map<ArraySite, std::unique_ptr<typed::LinkedKeyValuePair>> kvp_calls;
    std::map<ArraySite, std::unique_ptr<typed::LinkedArraySegment>> array_segment_calls;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedLazy>> lazy_calls;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedLazy>> lazy_tostring_calls;
    std::map<ArraySite, std::unique_ptr<typed::LinkedHashCode>> hash_code_calls;
    std::map<std::tuple<const Image*, uint32_t, uint32_t>, std::unique_ptr<typed::LinkedTimeSpanText>> timespan_texts;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedTimeSpanText>> boxed_timespan_texts;
    using SortedSetSiteKey = std::tuple<const Image*, uint32_t, uint32_t>;
    std::array<std::shared_ptr<const typed::LinkedSortedSetGraph>, 2> sorted_set_graphs;
    std::map<SortedSetSiteKey, std::unique_ptr<typed::LinkedSortedSetSite>> sorted_set_sites;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedValueAwaiter>> value_awaiters;
    std::map<std::pair<const Image*, uint32_t>, const Method*> environment_sites;
    std::map<std::pair<const Image*, uint32_t>, const Method*> runtime_service_sites;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedTimeDefault>> time_defaults;
    // The same CoreLib MemberRef closes over different !!0 values.
    using RangeSite = std::pair<const Image*, std::pair<uint32_t, uint8_t>>;
    std::map<RangeSite, std::unique_ptr<typed::LinkedTimeDefault>> range_comparers;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::MethodInvocation>> invocation_sites;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedStack>> stack_sites;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedQueue>> queue_sites;

    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedStreamArray>> stream_arrays;

    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedInternalSubstring>> internal_substrings;

    const typed::LinkedInternalSubstring* internal_substring(const typed::Module& core, uint32_t token) const override {
        const auto found = internal_substrings.find({&core.image, token});
        return found == internal_substrings.end() ? nullptr : found->second.get();
    }

    const typed::LinkedInternalSubstring* bind_internal_substring(const typed::Module& core, const Method& method) override {
        if (const auto* graph = internal_substring(core, method.token)) return graph;
        if (&checked(core.image, method) != &core)
            throw ParseError{5, 0, "wrong string slice implementation"};
        auto graph = std::make_unique<typed::LinkedInternalSubstring>(core, method);
        return internal_substrings.emplace(std::make_pair(&core.image, method.token), std::move(graph)).first->second.get();
    }

    const typed::LinkedStreamArray* stream_array(const typed::Module& core, uint32_t token) const override {
        const auto found = stream_arrays.find({&core.image, token});
        return found == stream_arrays.end() ? nullptr : found->second.get();
    }

    const typed::LinkedStreamArray* bind_stream_array(const typed::Module& core, uint32_t token,
                                                      const Method& method) override {
        if (const auto* graph = stream_array(core, token)) return graph;
        if (&checked(core.image, method) != &core)
            throw ParseError{5, 0, "wrong stream array implementation"};
        auto graph = std::make_unique<typed::LinkedStreamArray>(core, method);
        return stream_arrays.emplace(std::make_pair(&core.image, token), std::move(graph)).first->second.get();
    }

    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedSpanTransfer>> stream_spans;

    const typed::LinkedSpanTransfer* stream_span(const typed::Module& core, uint32_t member) const override {
        const auto found = stream_spans.find({&core.image, member});
        return found == stream_spans.end() ? nullptr : found->second.get();
    }

    const typed::LinkedSpanTransfer* bind_stream_span(const typed::Module& core, uint32_t owner,
                                                     const typed::SpanTransferRequest& request) override {
        if (const auto* cached = stream_span(core, request.token)) return cached;
        auto graph = std::make_unique<typed::LinkedSpanTransfer>(core, owner, request);
        if (&checked(core.image, graph->target()) != &core)
            throw ParseError{5, 0, "wrong span dependency image"};
        return stream_spans.emplace(std::make_pair(&core.image, request.token), std::move(graph)).first->second.get();
    }

    explicit Index(const std::vector<const Image*>& images) {
        for (const auto* image : images) {
            auto module = std::make_shared<Module>(*image);
            module->index = catalog.add_view(module, image);
            by_image.emplace(image, module.get());
            modules.push_back(std::move(module));
        }
    }

    const typed::Module& checked(const Image& image, const Method& method) const override {
        const auto& module = *by_image.at(&image);
        // A linked static initializer publishes into the shared framework
        // scope. A collectible look-alike cannot own that storage.
        if (private_scope && method.name == ".cctor" && !registered_framework.count(&image))
            throw ParseError{5, 0, "unregistered linked static owner"};
        // A BeforeFieldInit instance reader with no possible static access
        // need not run the type initializer. Module initialization still wins.
        if (module.module_init ||
            (module.needs_init(method) &&
             (module.identity != core_identity || !typed::linked_list_reader(module.view(), method))) ||
            bcl::net10::requires_vm_layout(module.identity, method))
            throw ParseError{5, 0, "external method requires initialization or VM layout"};
        return module.view();
    }

    // A bare RID, even one shared by two blobs, has meaning only in its
    // defining image. Forwarders must terminate at the actual CoreLib TypeDef.
    bool decimals(const metadata::PeView& pe, const metadata::Tables& tables,
                  const typed::DecimalShape& shape) const {
        for (const auto token : shape.tokens) {
            if (!named_decimal(tables, token)) return false;
        }
        const auto decimal = catalog.resolve(core_identity, "System.Decimal");
        const auto& core = *modules.at(decimal.module);
        const auto base = catalog.resolve(core_identity, "System.ValueType");
        const auto flags = core.tables.get(2, decimal.type_rid, 0);
        // Decimal must be a public, sealed, non-generic sequential value type.
        if (core.identity != core_identity || base.module != decimal.module ||
            core.tables.get(2, decimal.type_rid, 3) != (base.type_rid << 2) ||
            (flags & 0x11bfu) != 0x109u || core.view().classes.at(0x02000000u | decimal.type_rid).generic)
            throw ParseError{4, 0, "invalid CoreLib Decimal definition"};
        for (const auto token : shape.tokens) {
            const auto rid = token & 0xffffffu;
            if ((token >> 24) == 2) {
                if (&pe.bytes() != &core.image.bytes || rid != decimal.type_rid) return false;
                continue;
            }
            const auto scope = tables.get(1, rid, 0);
            if ((scope & 3u) != 2 || !(scope >> 2) || (tables.get(35, scope >> 2, 4) & 1u))
                return false;
            const auto identity = metadata::read_assembly_ref(pe, tables, scope >> 2);
            const auto type = catalog.resolve(identity, "System.Decimal");
            if (type.module != decimal.module || type.type_rid != decimal.type_rid) return false;
        }
        return true;
    }

    bool signature(const Image& image, const Method& method, uint8_t argument, bool internal,
                   typed::LinkedSignature& result) const override {
        const auto row = method.token & 0xffffffu;
        if ((method.token >> 24) != 6 || !row || row > image.methods.size() ||
            &image.methods[row - 1] != &method) throw ParseError{3, 0, "foreign linked MethodDef"};
        if (typed::linked_core_candidate(method, argument)) {
            const auto& module = *by_image.at(&image);
            // Reserve these contracts only in CoreLib. Application helpers
            // with the same name keep their ordinary scalar signature rules.
            if (module.identity == core_identity) {
                typed::LinkedSignature checked;
                if (!typed::linked_core_signature(module.view(), method, argument, checked) ||
                    (!internal && !typed::linked_decimal_family(method.type, method.name, checked) &&
                     !typed::linked_wrapped_result(method.type, method.name) &&
                     !typed::linked_integrality_parameter(method.type, method.name) &&
                     method.name != "ILogB" &&
                     !typed::linked_half_operator(method.type, method.name) &&
                     !(method.type == "System.Math" && method.name == "BigMul" &&
                       checked.parameters == Tags{11, 11, 0x10}))) return false;
                result = std::move(checked);
                return true;
            }
        }
        metadata::ByteReader(image.bytes).require(method.signature_offset, method.signature_size,
                                                 "invalid linked signature range");
        const auto* begin = image.bytes.data() + method.signature_offset;
        const std::vector<uint8_t> blob(begin, begin + method.signature_size);
        if (typed::linked_signature(blob, argument, internal, result)) return true;
        if (argument) return false;
        const auto& module = *by_image.at(&image);
        if (!internal && module.identity != core_identity &&
            typed::linked_integer_definition(module.view(), method, result)) return true;
        const bool ctor = internal && module.identity == core_identity && method.type == "System.Decimal" &&
            method.name == ".ctor" && (method.flags == 0x1881 || method.flags == 0x1886) &&
            !method.impl_flags && method.il_size;
        typed::DecimalShape shape;
        if (!typed::decimal_shape(blob, ctor, shape)) return false;
        // The integral and parts constructors name Decimal through their owner
        // alone. The constructor check also verifies its layout and MethodDef.
        if (shape.tokens.empty() ? !ctor || method.flags != 0x1886 :
            !decimals(module.pe, module.tables, shape)) return false;
        const auto& view = module.view();
        if (view.classes.at(view.owners.at(method.token)).generic) return false;
        result = std::move(shape.slots);
        return true;
    }

    const typed::Module* runtime_definition(const typed::Module& source, uint32_t token,
                                            uint32_t& definition) const override {
        const auto from = by_image.find(&source.image);
        const auto row = token & 0xffffffu;
        if (from == by_image.end() || &from->second->view() != &source || token >> 24 != 1 ||
            !row || row > source.tables.count(1)) return nullptr;
        const auto& t = source.tables;
        const auto scope = t.get(1, row, 0);
        const auto name = t.string(t.get(1, row, 1));
        const auto ns = t.string(t.get(1, row, 2));
        if ((scope & 3u) != 2 || !typed::runtime_type(source, row, name, ns)) return nullptr;
        const auto dependency = metadata::read_assembly_ref(source.pe, t, scope >> 2);
        const auto selected = catalog.resolve(dependency, std::string(ns) + "." + std::string(name));
        const auto& core = *modules.at(selected.module);
        if (core.identity != core_identity || core.module_init) return nullptr;
        definition = 0x02000000u | selected.type_rid;
        return &core.view();
    }

    const typed::Module* memory_definition(const typed::Module& source, uint32_t token,
                                          uint32_t& definition) const override {
        constexpr std::string_view identity =
            "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
        const auto from = by_image.find(&source.image);
        const auto row = token & 0xffffffu;
        const auto& t = source.tables;
        if (from == by_image.end() || &from->second->view() != &source || token >> 24 != 1 ||
            !row || row > t.count(1)) return nullptr;
        const auto name = t.string(t.get(1, row, 1));
        const auto ns = t.string(t.get(1, row, 2));
        if (!typed::assembly_type_ref(source, row, name, ns, identity)) return nullptr;
        const auto assembly = metadata::read_assembly_ref(source.pe, t, t.get(1, row, 0) >> 2);
        const auto selected = catalog.resolve(assembly, std::string(ns) + "." + std::string(name));
        const auto& memory = *modules.at(selected.module);
        // The parser and span extensions are forwarded by System.Memory.
        const bool forwarded = (ns == "System.Buffers.Text" && name == "Utf8Parser") ||
                               (ns == "System" && name == "MemoryExtensions");
        if (memory.identity != (forwarded ? core_identity : identity) || memory.module_init) return nullptr;
        definition = 0x02000000u | selected.type_rid;
        return &memory.view();
    }

    typed::LinkedTarget span_getter(const Image& source, uint32_t token,
                                    const typed::LinkedSpanBorrow*& borrow) const {
        const auto& from = *by_image.at(&source);
        uint32_t assembly = 0;
        uint8_t count = 0;
        borrow = typed::linked_span_request(from.view(), token, assembly, count);
        if (!borrow) return {};
        const auto identity = metadata::read_assembly_ref(from.pe, from.tables, assembly);
        const auto name = from.tables.string(from.tables.get(10, token & 0xffffffu, 1));
        const auto item = catalog.resolve(identity, borrow->writable() ? "System.Span`1" : "System.ReadOnlySpan`1");
        const auto& core = *modules.at(item.module);
        const auto type = 0x02000000u | item.type_rid;
        if (core.identity != core_identity || core.signatures().type_arity(type) != 1)
            throw ParseError{4, 0, "invalid linked span owner"};
        uint32_t modifier = 0;
        if (name == "get_Item" && !borrow->writable()) {
            const auto required = catalog.resolve(identity, "System.Runtime.InteropServices.InAttribute");
            if (item.module != required.module) throw ParseError{4, 0, "invalid linked span modifier"};
            modifier = 0x02000000u | required.type_rid;
        }
        const auto* method = typed::linked_span_definition(core.view(), type, name, modifier, count);
        if (!method) throw ParseError{4, 0, "invalid linked span member"};
        if (borrow->name) {
            // Resolve the element's own TypeRef through the same facade. Distinguish
            // two value types, a class and the single closed generic Task<Int32>.
            const auto actual = catalog.resolve(identity, std::string(borrow->ns) + "." + borrow->name);
            const bool generic = borrow->tag == 0x15;
            const auto base = catalog.resolve(core_identity, borrow->tag == 0x11 ? "System.ValueType" :
                                               generic ? "System.Threading.Tasks.Task" : "System.Object");
            const auto definition = 0x02000000u | actual.type_rid;
            if (actual.module != item.module || base.module != item.module ||
                core.signatures().type_arity(definition) != (generic ? 1u : 0u) ||
                core.view().classes.at(definition).base != (0x02000000u | base.type_rid))
                throw ParseError{4, 0, "invalid linked span element"};
        }
        return {&core.image, method, {{borrow->tag}, {}}};
    }

    uint8_t enum_definition(typed::LinkedEnum value, typed::LinkedEnum& definition) const override {
        const auto origin = by_image.find(value.image);
        if (origin == by_image.end()) return 0;
        const auto& source = *origin->second;
        const auto table = value.token >> 24;
        const auto row = value.token & 0xffffffu;
        if ((table != 1 && table != 2) || !row || row > source.tables.count(table)) return 0;
        const auto* owner = &source;
        if (table == 1) {
            // Resolve the AssemblyRef and TypeRef in the defining method's
            // scope, following registered forwarders to the actual TypeDef.
            const auto path = metadata::read_reference_path(source.tables, value.token);
            const auto resolved = catalog.resolve_scope(source.index, path.assembly_ref, path.type);
            owner = modules.at(resolved.module).get();
            value = {&owner->image, 0x02000000u | resolved.type_rid};
        }
        // An explicit named slot may point into CoreLib. Do not extend this
        // case to arbitrary signed assemblies or to generic argument tags.
        const auto tag = owner->identity == core_identity ? typed::linked_enum_tag(owner->view(), value.token)
                                                          : enum_storage(value);
        if (tag) definition = value;
        return tag;
    }

    uint8_t enum_storage(const typed::LinkedEnum& value) const override {
        if ((value.token & 0xff000000u) == typed::linked_shape_scope)
            return composite(value) ? typed::linked_composite : 0;
        const auto image = by_image.find(value.image);
        if (image == by_image.end() || image->second->identity.find(", PublicKeyToken=null, ") == std::string::npos)
            return 0;
        if (value.token >> 24 == 1) {
            const auto& module = image->second->view();
            const auto rid = value.token & 0xffffffu;
            if (typed::runtime_type(module, rid, "KeyValuePair`2", "System.Collections.Generic"))
                return typed::linked_int_pair;
            char tuple[] = "ValueTuple`1";
            for (uint8_t arity = 1; arity <= 7; ++arity) {
                tuple[sizeof(tuple) - 2] = static_cast<char>('0' + arity);
                if (typed::runtime_type(module, rid, tuple))
                    return static_cast<uint8_t>(typed::linked_int_pair + arity);
            }
            return 0;
        }
        return typed::linked_enum_tag(image->second->view(), value.token);
    }

    typed::LinkedTarget close(const Image& source, uint32_t token,
                              const typed::LinkedArguments& caller, uint32_t caller_method) const override {
        const auto& from = *by_image.at(&source);
        metadata::generic_detail::Forwarding scopes{catalog, caller_method, {}};
        const bool foreign = std::any_of(caller.enum_types.begin(), caller.enum_types.end(),
            [&](const typed::LinkedEnum& type) {
                return type.token && (type.image != &source || type.token >> 24 == 1 ||
                    (type.token & 0xff000000u) == typed::linked_shape_scope);
            });
        if (foreign) {
            for (const auto& argument : caller.enum_types) {
                if (!argument.token) {
                    scopes.caller.push_back(SIZE_MAX);
                    continue;
                }
                const auto found = by_image.find(argument.image);
                if (found == by_image.end()) throw ParseError{5, 0, "unregistered forwarded type"};
                scopes.caller.push_back(found->second->index);
            }
        }
        const auto restore = [&](typed::LinkedEnum origin) -> const metadata::TypeNode& {
            const auto* entry = composite(origin);
            if (!entry) throw ParseError{5, 0, "invalid composite argument identity"};
            return entry->tree;
        };
        return close(from, token, closed_nodes(caller.declaring, caller, 0, restore),
                     closed_nodes(caller.method, caller, caller.declaring.size(), restore), foreign ? &scopes : nullptr);
    }

    // A local caller may carry reference-type arguments that the callee
    // never uses. Project only the actual arguments after substitution.
    typed::LinkedTarget close(const Module& from, uint32_t token, const Nodes& types,
                              const Nodes& methods, metadata::generic_detail::Forwarding* scopes = nullptr) const {
        auto request = metadata::generic_detail::prepare_forwarded(from.pe, from.tables, token, types, methods,
                                                                   true, scopes);
        const auto* destination = &from;
        metadata::ClosedMethodSpec closed;
        if (request.call.declaring_type >> 24 == 2) {
            closed = metadata::generic_detail::close_local(from.pe, from.tables, std::move(request), scopes);
        } else {
            const auto path = metadata::read_linked_generic_ref(from.pe, from.tables, token);
            const auto assembly = metadata::read_assembly_ref(from.pe, from.tables, path.assembly_ref);
            if (assembly.find(", PublicKeyToken=null, ") == std::string::npos)
                throw ParseError{5, 0, "unavailable generic platform operation"};
            const auto type = catalog.resolve(assembly, path.type);
            const auto& start = *modules.at(type.module);
            closed = scopes
                ? metadata::close_forwarded_method(from.pe, from.tables, token, start.pe, start.tables,
                                                   types, methods, *scopes)
                : metadata::close_method_hierarchy(from.pe, from.tables, token, start.pe, start.tables,
                                                   types, methods, catalog);
            if (closed.origin.token != token || closed.origin.mvid != from.image.mvid ||
                closed.referenced_module != type.module || closed.referenced_type != (0x02000000u | type.type_rid) ||
                closed.declaring_module >= modules.size() || closed.hierarchy.empty() ||
                closed.hierarchy.front().module != type.module || closed.hierarchy.front().type_rid != type.type_rid ||
                closed.hierarchy.back().module != closed.declaring_module ||
                (0x02000000u | closed.hierarchy.back().type_rid) != closed.declaring_type)
                throw ParseError{4, 0, "wrong closed dependency path"};
            for (const auto& step : closed.hierarchy) {
                if (step.module >= modules.size()) throw ParseError{4, 0, "unknown closed base module"};
                const auto& base = *modules[step.module];
                const auto access = base.tables.get(2, step.type_rid, 0) & 0x27u;
                // The closure checker also validates enclosing types and constraints.
                if ((access != 1 && access != 2) || base.identity.find(", PublicKeyToken=null, ") == std::string::npos)
                    throw ParseError{5, 0, "unavailable closed base type"};
            }
            destination = modules[closed.declaring_module].get();
            if (closed.target_mvid != destination->image.mvid ||
                closed.target_assembly != destination->image.assembly_identity ||
                destination->signatures().type_arity(closed.declaring_type) != closed.declaring_arguments.size())
                throw ParseError{4, 0, "wrong closed dependency target"};
            if (closed.hierarchy_has_non_scalar && !scopes && closed.hierarchy.size() == 1) {
                // Hierarchy binding preserves source scopes. Reuse the direct
                // binder's checked relocation only for the same definition.
                auto direct = metadata::close_linked_method_spec(from.pe, from.tables, token,
                    start.pe, start.tables, types, methods, &catalog);
                if (!direct.declaring_origins.empty() ||
                    direct.method_token != closed.method_token || direct.declaring_type != closed.declaring_type ||
                    direct.target_mvid != closed.target_mvid || direct.target_assembly != closed.target_assembly)
                    throw ParseError{5, 0, "unavailable linked enum argument scope"};
                closed.declaring_arguments = std::move(direct.declaring_arguments);
                closed.arguments = std::move(direct.arguments);
                closed.arguments_from_source = direct.arguments_from_source;
            }
        }
        const auto& image = destination->image;
        const auto& method = image.methods.at((closed.method_token & 0xffffffu) - 1);
        if (method.token != closed.method_token || !typed::linked_static_body(method) ||
            (!closed.hierarchy.empty() && (method.flags & 0x17u) != 0x16u) ||
            destination->view().owners.at(method.token) != closed.declaring_type ||
            destination->view().classes.at(closed.declaring_type).is_interface)
            throw ParseError{5, method.signature_offset, "unavailable closed method body"};
        const auto& origins = closed.declaring_origins;
        const auto argument_scope = [&](const metadata::TypeNode& node, size_t slot, size_t inner) -> const Module& {
            if (origins.empty() || slot >= closed.declaring_arguments.size())
                return closed.arguments_from_source ? from : *destination;
            // Origin indices enumerate every node in preorder, including
            // intermediate array nodes and nested record heads.
            size_t index = slot + inner;
            const auto count = [&](auto& self, const metadata::TypeNode& value) -> void {
                index += value.children.size();
                for (const auto& part : value.children) self(self, part);
            };
            for (size_t i = 0; i < slot; ++i) count(count, closed.declaring_arguments[i]);
            const auto at = std::find_if(origins.begin(), origins.end(),
                                         [index](const auto& item) { return item.node_index == index; });
            if (at == origins.end() || at->type_token != node.type_token)
                throw ParseError{4, node.file_offset, "missing linked enum origin"};
            if (at->module == metadata::ArgumentModule::Source) return from;
            if (at->module != metadata::ArgumentModule::Hierarchy || closed.hierarchy.empty() ||
                at->step >= closed.hierarchy.size() - 1)
                throw ParseError{4, node.file_offset, "invalid linked enum origin"};
            return *modules.at(closed.hierarchy.at(at->step).module);
        };
        const auto resolve_origin = [&](const metadata::TypeNode& node, size_t slot, size_t inner) -> typed::LinkedEnum {
            const auto token = node.type_token;
            if (scopes) {
                const auto n = scopes->declaring.size();
                const auto owner = slot < n ? scopes->declaring.at(slot) : scopes->method.at(slot - n);
                if (owner != SIZE_MAX) return {&modules.at(owner)->image, token};
            }
            const auto& scope = argument_scope(node, slot, inner);
            if (inner || token >> 24 == 2) return {&scope.image, token};
            if (token >> 24 != 1) throw ParseError{5, node.file_offset, "expected a named enum"};
            const auto path = metadata::read_reference_path(scope.tables, token);
            const auto owner = catalog.resolve_scope(scope.index, path.assembly_ref, path.type);
            return {&modules.at(owner.module)->image, 0x02000000u | owner.type_rid};
        };
        const auto keep = [&](const metadata::TypeNode& tree, size_t slot) {
            return keep_composite(tree, image, [&](const metadata::TypeNode& node, size_t index) {
                return resolve_origin(node, slot, index);
            });
        };
        auto arguments = project_arguments(closed, *this, resolve_origin, keep);
        const bool inherited = closed.hierarchy.size() > 1;
        // Erasing the last named type must not authorize a scalar-only path.
        if (inherited && closed.hierarchy_has_non_scalar && arguments.enum_types.empty())
            throw ParseError{5, 0, "non-scalar generic hierarchy"};
        return {&image, &method, std::move(arguments), inherited};
    }

    static bool pinned(const Image& image, std::string_view wide, std::string_view narrow) {
        const auto hash = sizeof(void*) == 8 ? wide : narrow;
        if (hash.size() != image.sha256.size() * 2) return false;
        constexpr auto hex = "0123456789abcdef";
        size_t i = 0;
        for (auto b : image.sha256)
            if (hash[i++] != hex[b >> 4] || hash[i++] != hex[b & 15]) return false;
        return i == hash.size();
    }

    // Both the runtime service and metadata TypeRef must use the same
    // target-specific System.Runtime.InteropServices implementation.
    static bool pinned_interop(const Image& image) {
        return pinned(image, "bde2bb33524a73e2964cd47ddf753150d685b31ebb1c4779e66ca426b2b419bf",
                             "456531d4f44af5aa0bf0fff2bf4e14c8acafc9a9eee5d97323431709983d617c");
    }

    // Platform services may only come from the registered implementation.
    // Authenticate the forwarding assembly when the caller used its TypeRef.
    void require_runtime_provider(const Module& core, const MemberIdentity& ref) const {
        if (core.identity != core_identity || core.module_init ||
            (private_scope && !registered_framework.count(&core.image)))
            throw ParseError{4, 0, "invalid runtime service owner"};
        // Microsoft.NETCore.App 10.0.14. As with linked Wasm32 clients, the
        // narrow implementation is the corresponding Windows x86 image.
        if (!pinned(core.image, "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
                                "d905ac7b156baf8de3e698f8d55ab615efe10f31945b8cb109e52c02dbc5aa9f"))
            throw ParseError{4, 0, "unverified runtime service provider"};
        if (ref.assembly == typed::ambient::pool_facade) {
            const auto facade = std::find_if(modules.begin(), modules.end(),
                [&](const auto& entry) { return entry->identity == ref.assembly; });
            if (facade == modules.end() || (private_scope && !registered_framework.count(&(*facade)->image)) ||
                sizeof(void*) != 8 || (*facade)->module_init ||
                !pinned((*facade)->image, "2135197f9cbc09004ca02055bf54b5e3d0e2d7a9d61c477e4ef129321eb0b4c2", {}))
                throw ParseError{4, 0, "unverified ThreadPool facade"};
        } else if (typed::linked_thread_reader_member(ref) || typed::linked_current_thread_member(ref) ||
            typed::linked_thread_schedule_member(ref)) {
            const auto facade = std::find_if(modules.begin(), modules.end(),
                [&](const auto& entry) { return entry->identity == ref.assembly; });
            if (facade == modules.end() || (private_scope && !registered_framework.count(&(*facade)->image)) ||
                (*facade)->module_init ||
                !pinned((*facade)->image, "5e1c4834abd41d88f79872557c69d20502e2d220bde333870e31d1a1eb4eacd2",
                                          "6c0cf4176700995ad5e35f40d4243fde10eb2d09de61913c1a7f0c0e16b975f2"))
                throw ParseError{4, 0, "unverified Thread facade"};
        }
        if (ref.assembly == extensions_identity) {
            const auto ext = std::find_if(modules.begin(), modules.end(),
                [](const auto& module) { return module->identity == extensions_identity; });
            if (ext == modules.end() ||
                (private_scope && !registered_framework.count(&(*ext)->image)) ||
                sizeof(void*) != 8 ||
                !pinned((*ext)->image, "f7e44a3f016421af7130ccdd913c57419d3cd2a0f48e34bdd1295797f2535cf8", {}))
                throw ParseError{4, 0, "unverified runtime extensions facade"};
        }
        if (ref.assembly == runtime_identity || ref.assembly == runtime_info_identity ||
            (typed::linked_thread_schedule_member(ref) && typed::linked_time_candidate(ref))) {
            const auto runtime = std::find_if(modules.begin(), modules.end(),
                [](const auto& module) { return module->identity == runtime_identity; });
            if (runtime == modules.end() ||
                (private_scope && !registered_framework.count(&(*runtime)->image)) ||
                !pinned((*runtime)->image, "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
                                            "2db2b18aff8c8f4e97a3c54b603d326e376c0e356074d8deb394cb1efadc5a5c"))
                throw ParseError{4, 0, "unverified runtime service facade"};
        }
        if (ref.assembly == typed::atomic_threading_assembly) {
            const auto threading = std::find_if(modules.begin(), modules.end(),
                [](const auto& module) { return module->identity == typed::atomic_threading_assembly; });
            if (threading == modules.end() ||
                (private_scope && !registered_framework.count(&(*threading)->image)) ||
                sizeof(void*) != 8 || (*threading)->module_init ||
                !pinned((*threading)->image, "6c2137fb877e647a6c0f8909db8ca7af1e6fe95f19c6e531f6a74539fabcc6ad", {}))
                throw ParseError{5, 0, "unverified Threading facade"};
        }
        if (ref.assembly == runtime_info_identity) {
            const auto rtinfo = std::find_if(modules.begin(), modules.end(),
                [](const auto& module) { return module->identity == runtime_info_identity; });
            if (rtinfo == modules.end() ||
                (private_scope && !registered_framework.count(&(*rtinfo)->image)) ||
                sizeof(void*) != 8 || (*rtinfo)->module_init ||
                !pinned((*rtinfo)->image, "f0b683af8a5db0f4cbaa2119f66ba93a01ee0db8ba1079acd01f01d247c111a6", {}))
                throw ParseError{4, 0, "unverified RuntimeInformation facade"};
        }
        if (ref.assembly == interop_identity) {
            const auto interop = std::find_if(modules.begin(), modules.end(),
                [](const auto& module) { return module->identity == interop_identity; });
            if (interop == modules.end() ||
                (private_scope && !registered_framework.count(&(*interop)->image)) ||
                (*interop)->module_init || !pinned_interop((*interop)->image))
                throw ParseError{4, 0, "unverified InteropServices facade"};
        }
    }

    struct Reference {
        uint32_t row;
        std::string_view identity;
    };

    // The application images in this index come from one private loader.
    // Only redirect an authenticated scalar MemberRef in that scope. The
    // host catalog, framework declarations and signed references stay exact.
    Reference call_reference(const Module& from, uint32_t token, const MemberIdentity& ref) const {
        const Reference exact{0, ref.assembly};
        if (!private_scope || !private_references || registered_framework.count(&from.image) ||
            !scalar(ref) || token >> 24 != 10) return exact;
        const auto& rows = from.tables;
        const auto parent = rows.get(10, token & 0xffffffu, 0);
        if ((parent & 7u) != 1) return exact;
        const auto path = metadata::read_reference_path(rows, 0x01000000u | (parent >> 3));
        const auto row = path.assembly_ref;
        if (!row || rows.get(35, row, 4) || rows.blob(rows.get(35, row, 5)).size) return exact;
        if (path.type != ref.type || metadata::read_assembly_ref(from.pe, rows, row) != ref.assembly)
            throw ParseError{3, rows.offset(35, row, 6), "invalid private call reference"};
        const auto name = rows.string(rows.get(35, row, 6));
        const auto culture = rows.string(rows.get(35, row, 7));
        const Module* selected = nullptr;
        for (const auto& candidate : modules) {
            const auto& target = candidate->tables;
            if (candidate->image.assembly_name != name || target.string(target.get(32, 1, 8)) != culture)
                continue;
            if (selected) throw ParseError{4, 0, "ambiguous private dependency"};
            selected = candidate.get();
        }
        if (!selected) {
            if (catalog.has_simple_name(name)) return exact;
            private_references->miss(ref.assembly);
            throw ParseError{6, 0, "System.IO.FileNotFoundException"};
        }
        const auto& target = selected->tables;
        if (selected == &from || selected->identity == ref.assembly || registered_framework.count(&selected->image) ||
            target.get(32, 1, 5) || target.blob(target.get(32, 1, 6)).size) return exact;
        if (!private_references->accepts(rows, row, target, ref.assembly)) {
            private_references->miss(ref.assembly);
            throw ParseError{6, 0, "System.IO.FileNotFoundException"};
        }
        return {row, selected->identity};
    }

    typed::LinkedTarget resolve(const Image& source, uint32_t token, const MemberIdentity& ref) const override {
        const auto& from = *by_image.at(&source);
        const auto reference = call_reference(from, token, ref);
        const auto type = catalog.resolve(reference.identity, ref.type);
        const auto& start = *modules.at(type.module);
        const auto referenced = 0x02000000u | type.type_rid;
        if (!start.access.public_class(type.type_rid) ||
            start.signatures().type_arity(referenced)) {
            throw ParseError{4, 0, "managed call requires a public non-interface type"};
        }
        // Validate each caller-side value token in its own image before
        // overload lookup. A foreign Decimal must not look like a missing
        // overload on an otherwise valid target.
        typed::DecimalShape expected;
        const bool decimal = decimal_candidate(ref, expected);
        if (decimal && !decimals(from.pe, from.tables, expected))
            throw ParseError{4, 0, "invalid managed Decimal identity"};
        // The caller is the exact registered image, even if another load has
        // its identity. The target above and every subsequent AssemblyRef
        // still need a unique binding in the catalog.
        struct Scope {
            const Index& index;
            size_t source;
            Reference reference;

            static const metadata::MethodSignatureReader& reader(void* user, size_t module) {
                return static_cast<const Scope*>(user)->index.modules.at(module)->signatures();
            }

            static std::optional<metadata::ResolvedType> resolve(void* user, size_t module, uint32_t rid,
                                                                  std::string_view name) {
                const auto& scope = *static_cast<const Scope*>(user);
                if (rid && module == scope.source && rid == scope.reference.row)
                    return scope.index.catalog.resolve(scope.reference.identity, name);
                return scope.index.catalog.resolve_scope(module, rid, name);
            }
        } bound_scope{*this, from.index, reference};
        const metadata::MethodHierarchyResolver hierarchy{
            &bound_scope, from.index, start.index, Scope::reader, Scope::resolve};
        const auto binding = metadata::resolve_method_hierarchy(token, hierarchy);
        if (binding.referenced_module != type.module || binding.declaring_module >= modules.size() ||
            binding.hierarchy.empty()) throw ParseError{4, 0, "mismatched managed module"};
        const auto& module = *modules[binding.declaring_module];
        bool projected = false;
        for (const auto& step : binding.hierarchy) {
            if (step.module >= modules.size()) throw ParseError{4, 0, "unknown base scope"};
            const auto& base = *modules[step.module];
            if (!base.access.public_class(step.type_rid))
                throw ParseError{4, 0, "inaccessible managed base"};
            if (base.signatures().type_arity(0x02000000u | step.type_rid)) projected = true;
        }
        const auto& image = module.image;
        const auto owner = binding.declaring_type & 0xffffffu;
        const auto row = binding.method_token & 0xffffffu;
        if (binding.referenced_type != referenced || binding.target_mvid != image.mvid ||
            binding.declaring_type >> 24 != 2 || owner <= 1 || owner > module.tables.count(2) ||
            !module.access.public_class(owner) ||
            row < module.first(owner) || row >= module.first(owner + 1))
            throw ParseError{4, 0, "mismatched managed declaration"};
        const auto& method = image.methods.at(row - 1);
        if (typed::linked_stream_reader(ref)) {
            const bool seek = ref.name == "Seek";
            if (module.identity != core_identity || binding.hierarchy.size() != 1 || projected ||
                method.type != ref.type || method.name != ref.name || method.token != binding.method_token)
                throw ParseError{4, method.signature_offset, "invalid stream declaration"};
            if (ref.name == "Synchronized") {
                // The hierarchy resolver compared both class slots against
                // the declaring Stream. This static call has no receiver slot.
                if (binding.declaring_type != referenced || method.flags != 0x96 ||
                    !typed::linked_static_body(method) || &image == &source)
                    throw ParseError{4, method.signature_offset, "invalid Stream factory declaration"};
                return {&image, &method, {}, false};
            }
            // The foreign signature names a TypeRef. resolve_method_hierarchy
            // has matched it against a CoreLib TypeDef, never its raw RID.
            const bool copy = ref.name == "CopyTo";
            const bool transfer = ref.name == "WriteTo" || copy;
            const bool exact = ref.name == "ReadExactly";
            const bool minimum = ref.name == "ReadAtLeast";
            const bool span = minimum || ((exact || ref.name == "Read" || ref.name == "Write") &&
                                         method.parameter_count == 1);
            const bool segment = ref.name == "TryGetBuffer";
            const bool async_copy = ref.name == "CopyToAsync";
            const bool flush = ref.name == "FlushAsync";
            const bool async = async_copy || flush || ref.name == "ReadAsync" || ref.name == "WriteAsync";
            if (async) {
                // resolve_method_hierarchy compared the entire signature. Also
                // authenticate the assembly scopes on the caller's Task and token.
                const bool read = ref.name == "ReadAsync";
                const auto incoming = metadata::read_method_signature(from.pe, from.tables, token);
                const auto& args = incoming.signature.children;
                const bool memory = !async_copy && method.parameter_count == 2;
                const auto task_name = memory ? (read ? "ValueTask`1" : "ValueTask") :
                                                (read ? "Task`1" : "Task");
                const auto is_reference = [&](uint32_t type_token, const char* name, const char* ns) {
                    return type_token >> 24 == 1 && typed::assembly_type_ref(
                        from.view(), type_token & 0xffffffu, name, ns, ref.assembly);
                };
                if (incoming.generic_arity || args.size() != 1u + ref.signature[1] ||
                    (read && args.front().children.size() != 2) ||
                    !is_reference(read ? args.front().children.front().type_token : args.front().type_token,
                                  task_name, "System.Threading.Tasks") ||
                    (async_copy && !is_reference(args[1].type_token, "Stream", "System.IO")) ||
                    (memory && (args[1].children.size() != 2 ||
                     args[1].children[1].kind != metadata::ElementType::U1 ||
                     !is_reference(args[1].children[0].type_token, read ? "Memory`1" : "ReadOnlyMemory`1", "System"))) ||
                    ((memory || args.size() == 5 || (flush && args.size() == 2) ||
                      (async_copy && args.back().kind == metadata::ElementType::ValueType)) &&
                     !is_reference(args.back().type_token, "CancellationToken", "System.Threading")))
                    throw ParseError{4, method.signature_offset, "invalid stream task signature"};
            } else if (span || segment) {
                using E = metadata::ElementType;
                const auto incoming = metadata::read_method_signature(from.pe, from.tables, token);
                const auto slot = metadata::read_method_signature(module.pe, module.tables, method.token);
                const bool writing = ref.name == "Write";
                const auto name = segment ? "ArraySegment`1" : writing ? "ReadOnlySpan`1" : "Span`1";
                const auto related = catalog.resolve(ref.assembly, std::string("System.") + name);
                const auto owner_of = [writing, exact, minimum, segment](const auto& sig) -> uint32_t {
                    const auto& a = sig.signature.children;
                    const auto result = segment ? E::Boolean : writing || exact ? E::Void : E::I4;
                    if (sig.generic_arity || a.size() != (minimum ? 4u : 2u) || a[0].kind != result ||
                        (minimum && (a[2].kind != E::I4 || a[3].kind != E::Boolean)) ||
                        (segment && (a[1].kind != E::ByRef || a[1].children.size() != 1))) return 0;
                    const auto& view = segment ? a[1].children[0] : a[1];
                    if (view.kind != E::GenericInst || view.children.size() != 2 ||
                        view.children[0].kind != E::ValueType || view.children[1].kind != E::U1) return 0;
                    return view.children[0].type_token;
                };
                const auto external = owner_of(incoming);
                if (related.module != type.module || external >> 24 != 1 ||
                    owner_of(slot) != (0x02000000u | related.type_rid) ||
                    !typed::assembly_type_ref(from.view(), external & 0xffffffu, name, "System", ref.assembly))
                    throw ParseError{4, method.signature_offset, "invalid stream byte view signature"};
            } else if (seek || transfer) {
                using E = metadata::ElementType;
                const auto incoming = metadata::read_method_signature(from.pe, from.tables, token);
                const auto slot = metadata::read_method_signature(module.pe, module.tables, method.token);
                const auto& a = incoming.signature.children;
                const auto& b = slot.signature.children;
                const auto name = seek ? "SeekOrigin" : "Stream";
                const auto related = catalog.resolve(ref.assembly, seek ? "System.IO.SeekOrigin" : "System.IO.Stream");
                const auto argument = seek ? 2u : 1u;
                const auto kind = seek ? E::ValueType : E::Class;
                const bool sized = copy && a.size() == 3;
                if (related.module != type.module || a.size() != (sized ? 3u : argument + 1) ||
                    b.size() != a.size() || (sized && (a[2].kind != E::I4 || b[2].kind != E::I4)) ||
                    a[argument].kind != kind || a[argument].type_token >> 24 != 1 ||
                    b[argument].kind != kind || b[argument].type_token != (0x02000000u | related.type_rid))
                    throw ParseError{4, method.signature_offset, "invalid stream argument declaration"};
                const auto rid = a[argument].type_token & 0xffffffu;
                const auto scope = from.tables.get(1, rid, 0);
                if ((scope & 3u) != 2 || !(scope >> 2) ||
                    from.tables.string(from.tables.get(1, rid, 1)) != name ||
                    from.tables.string(from.tables.get(1, rid, 2)) != "System.IO" ||
                    metadata::read_assembly_ref(from.pe, from.tables, scope >> 2) != ref.assembly)
                    throw ParseError{4, method.signature_offset, "invalid stream argument reference"};
            } else if (method.signature_size != ref.signature.size() ||
                       !std::equal(ref.signature.begin(), ref.signature.end(),
                                   image.bytes.data() + method.signature_offset))
                throw ParseError{4, method.signature_offset, "invalid stream signature"};
            const auto derived = catalog.resolve(ref.assembly, "System.IO.MemoryStream");
            // Both property slots and inherited Stream slots can be redirected.
            if (derived.module != type.module || module.signatures().type_arity(0x02000000u | derived.type_rid))
                throw ParseError{4, method.signature_offset, "invalid MemoryStream type"};
            for (uint32_t i = 1; i <= module.tables.count(25); ++i) {
                if (module.tables.get(25, i, 0) == derived.type_rid)
                    throw ParseError{5, 0, "unsupported MemoryStream MethodImpl"};
            }
            if (ref.type == "System.IO.MemoryStream") {
                const auto flags = transfer || segment || ref.name == "GetBuffer" || ref.name == "ToArray"
                    ? 0x01c6u : 0x09c6u;
                if (owner != derived.type_rid || method.flags != flags || method.impl_flags || !method.il_size)
                    throw ParseError{4, method.signature_offset, "invalid MemoryStream declaration"};
                return {&image, &method, {}, false};
            }
            // Resolve the caller's virtual slot first. Only an ordinary override
            // on a direct, non-generic MemoryStream subclass of Stream is eligible.
            const bool async_wrapper = async && (flush ? !method.parameter_count :
                async_copy ? method.parameter_count < 3 : method.parameter_count == 3);
            if (exact || minimum || async_wrapper || (copy && method.parameter_count == 1)) {
                if (method.flags != 0x86 || method.impl_flags || !method.il_size ||
                    module.tables.get(2, owner, 0) != 0x100081u ||
                    module.tables.get(2, derived.type_rid, 3) != (owner << 2))
                    throw ParseError{4, method.signature_offset, "invalid nonvirtual Stream declaration"};
                return {&image, &method, {}, false};
            }
            const bool single = span || async || copy || ref.name == "ReadByte" || ref.name == "WriteByte";
            const bool abstract_method = ref.name == "Read" || ref.name == "Write" || ref.name == "Flush" ||
                                         seek || ref.name == "SetLength";
            const auto flags = single ? 0x01c6u : abstract_method ? 0x05c6u : 0x0dc6u;
            if (method.flags != flags || method.impl_flags || (method.il_size != 0) != single ||
                module.tables.get(2, owner, 0) != 0x100081u ||
                module.tables.get(2, derived.type_rid, 3) != (owner << 2))
                throw ParseError{4, method.signature_offset, "invalid Stream virtual slot"};
            const Method* selected = nullptr;
            for (auto i = module.first(derived.type_rid); i < module.first(derived.type_rid + 1); ++i) {
                const auto& candidate = image.methods.at(i - 1);
                // Both declarations are local to the same CoreLib here.
                const auto* declaration = image.bytes.data() + method.signature_offset;
                if (candidate.name != ref.name || candidate.signature_size != method.signature_size ||
                    !std::equal(declaration, declaration + method.signature_size,
                                image.bytes.data() + candidate.signature_offset)) continue;
                if (selected || candidate.type != "System.IO.MemoryStream" ||
                    candidate.flags != (single || abstract_method ? 0x00c6u : 0x08c6u))
                    throw ParseError{4, candidate.signature_offset, "invalid MemoryStream override"};
                selected = &candidate;
            }
            if (!selected) throw ParseError{4, 0, "missing MemoryStream override"};
            return {&image, selected, {}, false};
        }
        if (typed::linked_xml_convert(ref) &&
            (module.identity != typed::xml_private_identity || binding.hierarchy.size() != 1 ||
             method.type != ref.type || projected))
            throw ParseError{4, method.signature_offset, "invalid XmlConvert implementation"};
        const auto wrapped = typed::linked_wrapped_result(ref.type, ref.name);
        typed::LinkedSignature requested_half;
        const auto producer = typed::linked_half_result(ref.type, ref.name, ref.signature, requested_half);
        const bool half_op = producer || typed::linked_half_operator(ref.type, ref.name);
        if ((wrapped || half_op) && (module.identity != core_identity || binding.hierarchy.size() != 1 ||
                                    method.type != ref.type || projected || decimal))
            throw ParseError{4, method.signature_offset, "invalid floating value owner"};
        const bool character = typed::linked_char_comparison(ref);
        const bool json = typed::linked_json_member(ref);
        if (json && (module.identity != ref.assembly || binding.hierarchy.size() != 1 ||
                     method.type != ref.type || projected))
            throw ParseError{4, method.signature_offset, "invalid JSON receiver identity"};
        const bool time = typed::linked_time_candidate(ref);
        const bool wide_int = typed::linked_wide_int_candidate(ref, &from.tables);
        const bool time_instance = time && ref.signature[0] == 0x20;
        const bool wide_int_instance = wide_int && ref.signature[0] == 0x20;
        if (time && (module.identity != core_identity || binding.hierarchy.size() != 1 ||
                     method.type != ref.type || projected || binding.declaring_type != referenced))
            throw ParseError{4, method.signature_offset, "invalid date or duration receiver identity"};
        if (wide_int && (module.identity != core_identity || binding.hierarchy.size() != 1 ||
                         method.type != ref.type || projected || binding.declaring_type != referenced))
            throw ParseError{4, method.signature_offset, "invalid wide integer receiver identity"};
        if (character && (module.identity != core_identity || binding.hierarchy.size() != 1 ||
                          method.type != "System.Char" || projected))
            throw ParseError{4, method.signature_offset, "invalid Char receiver identity"};
        // A self-returning member uses a caller TypeRef and a local TypeDef.
        // Check the former here and the latter against the bound CoreLib plan.
        const bool append = typed::LinkedBuilderAppend::accepts(from.view(), token, ref);
        const bool text_instance = typed::linked_string_instance(ref) || typed::linked_builder_instance(ref) || append;
        const auto calendar = typed::linked_calendar_member(ref);
        if (calendar) {
            const auto receiver = calendar.receiver.token;
            const auto declaration = calendar.result ? typed::calendars::algorithm_owner(receiver) :
                                                       typed::calendars::Base;
            const bool inherited = declaration != receiver;
            const bool intermediate = declaration == typed::calendars::Base && typed::calendars::lunisolar(receiver);
            if (module.identity != core_identity || binding.declaring_module != type.module || projected ||
                binding.hierarchy.size() != (intermediate ? 3u : inherited ? 2u : 1u) ||
                typed::calendars::identity(method.type) != declaration)
                throw ParseError{4, method.signature_offset, "invalid calendar receiver identity"};
            const auto& classes = module.view().classes;
            auto parent = inherited ? classes.at(referenced).base : referenced;
            if (intermediate) {
                const auto rid = parent & 0xffffffu;
                if (parent >> 24 != 2 || !rid || rid > module.tables.count(2) ||
                    module.tables.string(module.tables.get(2, rid, 1)) != "EastAsianLunisolarCalendar" ||
                    module.tables.string(module.tables.get(2, rid, 2)) != "System.Globalization")
                    throw ParseError{4, method.signature_offset, "invalid lunisolar base"};
                parent = classes.at(parent).base;
            }
            if (parent != binding.declaring_type)
                throw ParseError{4, method.signature_offset, "invalid calendar inheritance"};
            for (uint32_t i = 1; i <= module.tables.count(25); ++i) {
                const auto declaring = module.tables.get(25, i, 0);
                if (declaring == type.type_rid || declaring == owner)
                    throw ParseError{5, method.signature_offset, "unsupported calendar MethodImpl"};
            }
        }
        if (ref.type == "System.AppDomain" && ref.name == "GetCurrentThreadId" &&
            (ref.assembly == runtime_identity || ref.assembly == core_identity)) {
            if (ref.signature != Tags{0, 0, 8} || binding.hierarchy.size() != 1 || projected ||
                binding.declaring_type != referenced || method.type != ref.type || method.flags != 0x96 ||
                !typed::linked_static_body(method) || &image == &source)
                throw ParseError{4, method.signature_offset, "invalid AppDomain thread id implementation"};
            require_runtime_provider(module, ref);
        }
        const bool thread = typed::linked_thread_reader_member(ref);
        const bool current = typed::linked_current_thread_member(ref);
        if (thread || current || typed::linked_thread_schedule_member(ref)) {
            if (binding.hierarchy.size() != 1 || projected || binding.declaring_type != referenced ||
                method.type != ref.type || &image == &source)
                throw ParseError{4, method.signature_offset, "invalid Thread receiver identity"};
            require_runtime_provider(module, ref);
        }
        const bool decimal_instance = decimal && expected.slots.signature.instance;
        if (decimal_instance && (module.identity != core_identity || binding.hierarchy.size() != 1 ||
                                 method.type != "System.Decimal" || projected))
            throw ParseError{4, method.signature_offset, "invalid Decimal receiver identity"};
        if (text_instance && (module.identity != core_identity || binding.hierarchy.size() != 1 ||
                              method.type != ref.type || projected))
            throw ParseError{4, method.signature_offset, "invalid text receiver identity"};
        const bool rune = ref.type == "System.Text.Rune" && typed::linked_candidate(ref);
        if (rune && (module.identity != core_identity || projected || binding.hierarchy.size() != 1 ||
                     method.type != ref.type || binding.declaring_type != referenced))
            throw ParseError{4, method.signature_offset, "invalid Rune receiver identity"};
        const bool guid = typed::linked_guid_candidate(ref);
        if (guid && (module.identity != core_identity || projected || binding.hierarchy.size() != 1 ||
                     method.type != "System.Guid" || binding.declaring_type != referenced))
            throw ParseError{4, method.signature_offset, "invalid Guid receiver identity"};
        const bool bit_conv = typed::linked_bit_converter_candidate(ref);
        if (bit_conv && (module.identity != core_identity || projected || binding.hierarchy.size() != 1 ||
                         method.type != "System.BitConverter" || binding.declaring_type != referenced))
            throw ParseError{4, method.signature_offset, "invalid BitConverter receiver identity"};
        const bool instance = thread || text_instance || decimal_instance || character || json || time_instance ||
                              wide_int_instance || calendar || (rune && ref.signature.front() == 0x20) ||
                              (guid && ref.signature.front() == 0x20);
        if (method.token != binding.method_token || method.name != ref.name ||
            (method.flags & 0x17u) != (instance ? 6u : 0x16u))
            throw ParseError{4, method.signature_offset, "inaccessible managed method"};
        if (projected) {
            // A plain TypeRef may inherit a fixed construction, e.g. D : B<int>.
            // Reuse the constraint checker and retain the actual owner's slots.
            const auto selected = close(from, token, {}, {});
            if (selected.image != &image || selected.method != &method ||
                selected.arguments.declaring.size() != binding.declaring_arguments.size())
                throw ParseError{4, method.signature_offset, "wrong inherited construction"};
            return selected;
        }
        if (module.signatures().type_arity(binding.declaring_type))
            throw ParseError{5, method.signature_offset, "unbound managed owner"};
        if (wrapped || half_op) {
            // The caller uses a TypeRef while the definition uses a local
            // TypeDef. Resolve the named slot independently of the owner.
            const auto value = producer ? producer :
                half_op ? typed::linked_half_operand(ref.name, ref.signature, requested_half) :
                          typed::linked_value_parameter(ref.signature, wrapped);
            const auto rid = value & 0xffffffu;
            if ((value >> 24) != 1 || !rid || rid > from.tables.count(1))
                throw ParseError{4, method.signature_offset, "invalid floating value token"};
            const auto scope = from.tables.get(1, rid, 0);
            if ((scope & 3u) != 2 || !(scope >> 2) || (from.tables.get(35, scope >> 2, 4) & 1u))
                throw ParseError{4, method.signature_offset, "invalid floating value scope"};
            const auto ns = from.tables.string(from.tables.get(1, rid, 2));
            const auto name = from.tables.string(from.tables.get(1, rid, 1));
            const auto defining = metadata::read_assembly_ref(from.pe, from.tables, scope >> 2);
            const auto arg = catalog.resolve(defining, std::string(ns) + "." + std::string(name));
            typed::LinkedSignature checked;
            if (arg.module != type.module || arg.type_rid != type.type_rid)
                throw ParseError{4, method.signature_offset, "mismatched floating value identity"};
            if (producer) {
                const auto* data = image.bytes.data() + method.signature_offset;
                if (typed::linked_half_result(method.type, method.name,
                    {data, data + method.signature_size}, checked) != binding.declaring_type)
                    throw ParseError{4, method.signature_offset, "invalid Half operator definition"};
                if (method.name == "Round" && requested_half.parameters.size() > 1 &&
                    requested_half.parameters.back() == 0x11) {
                    const auto incoming = metadata::read_method_signature(from.pe, from.tables, token);
                    const auto target = module.signatures().read(method.token);
                    const auto mode = incoming.signature.children.back().type_token;
                    const auto mode_type = target.signature.children.back().type_token;
                    typed::LinkedEnum actual;
                    if (mode >> 24 != 1 || mode_type >> 24 != 2 ||
                        enum_definition({&source, mode}, actual) != 8 ||
                        !(actual == typed::LinkedEnum{&image, mode_type}))
                        throw ParseError{4, method.signature_offset, "mismatched Half rounding mode"};
                }
            } else if (!signature(image, method, 0, false, checked)) {
                throw ParseError{4, method.signature_offset, "invalid floating value parameter"};
            }
            if (half_op && (checked.parameters != requested_half.parameters || checked.result != requested_half.result))
                throw ParseError{4, method.signature_offset, "mismatched Half operator slots"};
        } else if (calendar.result || calendar.date) {
            // Resolve each caller TypeRef independently of the method owner.
            const auto& tables = from.tables;
            const auto rid = calendar.result ? calendar.result : calendar.date;
            if (rid > tables.count(1) ||
                tables.string(tables.get(1, rid, 1)) != (calendar.result ? "CalendarAlgorithmType" : "DateTime") ||
                tables.string(tables.get(1, rid, 2)) != (calendar.result ? "System.Globalization" : "System"))
                throw ParseError{4, method.signature_offset, "invalid calendar value identity"};
            const auto scope = tables.get(1, rid, 0);
            if ((scope & 3u) != 2 || !(scope >> 2) || (scope >> 2) > tables.count(35) ||
                (tables.get(35, scope >> 2, 4) & 1u))
                throw ParseError{4, method.signature_offset, "invalid calendar value scope"};
            const auto defining = metadata::read_assembly_ref(from.pe, tables, scope >> 2);
            const auto name = calendar.result ? "System.Globalization.CalendarAlgorithmType" : "System.DateTime";
            if ((defining != runtime_identity && defining != core_identity) ||
                catalog.resolve(defining, name).module != type.module)
                throw ParseError{4, method.signature_offset, "invalid calendar value implementation"};
        } else if (decimal) {
            typed::LinkedSignature actual;
            if (((ref.type == "System.Decimal" || ref.type == "System.Math") && module.identity != core_identity) ||
                !signature(image, method, 0, false, actual) || actual.result != expected.slots.result ||
                actual.parameters != expected.slots.parameters || actual.signature.instance != decimal_instance ||
                (!decimal_instance && !typed::linked_static_body(method)))
                throw ParseError{4, 0, "invalid managed Decimal identity"};
        } else if (typed::linked_utf8_parser_member(ref)) {
            const auto resolved = typed::linked_utf8_parser(from.view(), token, *this);
            if (module.identity != core_identity || projected || binding.hierarchy.size() != 1 ||
                binding.declaring_type != referenced || resolved.image != &image || resolved.method != &method)
                throw ParseError{4, method.signature_offset, "invalid UTF-8 parser definition"};
        } else if (json && method.name == ".ctor") {
            if (!typed::linked_json_ctor(from.view(), token, module.view(), method))
                throw ParseError{4, method.signature_offset, "invalid JSON constructor argument"};
        } else if (json && (method.name == "ValueTextEquals" || method.name == "CopyString" ||
                            ref.signature.at(2) == 0x11 ||
                            ref.signature.at(2) == 0x15)) {
            if (!typed::linked_json_result(from.view(), token, module.view(), method))
                throw ParseError{4, method.signature_offset, "invalid JSON result identity"};
        } else if (time) {
            // The hierarchy resolver has already compared both signature trees.
            // Resolve every named slot independently. A caller's TypeRef and a
            // CoreLib TypeDef may have different RIDs, but must denote the same type.
            const bool duration = ref.type == "System.Threading.Monitor";
            // The date constructors can name DateOnly, TimeOnly, DateTimeKind
            // or TimeSpan even though their result is void.
            const bool object_argument = (ref.name == "Equals" &&
                ref.signature == std::vector<uint8_t>{0x20, 1, 2, 0x1c}) ||
                (ref.name == "CompareTo" && ref.signature == std::vector<uint8_t>{0x20, 1, 8, 0x1c});
            if (!object_argument && (ref.name != ".ctor" || ref.type == "System.DateTime" ||
                                      ref.type == "System.DateTimeOffset") &&
                (ref.signature[2] == 0x11 || ref.signature[1])) {
                const auto request = from.signatures().read(token);
                const auto result = module.signatures().read(method.token);
                const auto& input = request.signature.children;
                const auto& target = result.signature.children;
                if (input.size() != target.size() || input.size() != 1u + ref.signature[1])
                    throw ParseError{4, method.signature_offset, "invalid time signature arity"};
                const bool scalar = ref.signature[2] != 0x11;
                if (scalar && (static_cast<uint8_t>(input[0].kind) != ref.signature[2] ||
                               target[0].kind != input[0].kind))
                    throw ParseError{4, method.signature_offset, "invalid time scalar result"};
                for (size_t i = scalar ? 1u : 0u; i < input.size(); ++i) {
                    // Only the duration names a type in the Monitor signature.
                    if (duration && i != 2) continue;
                    const bool split = i && ref.name == "Deconstruct";
                    const bool pair = split && ref.type == "System.DateTime" && input.size() == 3;
                    if (split || (ref.type == "System.TimeOnly" && i == 2 &&
                                  input[i].kind == metadata::ElementType::ByRef)) {
                        const auto output = [pair](const auto& slot) {
                            const auto kind = pair ? metadata::ElementType::ValueType : metadata::ElementType::I4;
                            return slot.kind == metadata::ElementType::ByRef && slot.children.size() == 1 &&
                                   slot.children.front().kind == kind;
                        };
                        if (!output(input[i]) || !output(target[i]))
                            throw ParseError{4, method.signature_offset, "invalid time component output"};
                        if (!pair) continue;
                    }
                    if (i && input[i].kind == target[i].kind &&
                        (input[i].kind == metadata::ElementType::I4 || input[i].kind == metadata::ElementType::I8 ||
                         input[i].kind == metadata::ElementType::R8))
                        continue;
                    // DateTime.Deconstruct names DateOnly and TimeOnly inside
                    // the byrefs. Resolve those just like by-value parameters.
                    const auto& definition = pair ? target[i].children.front() : target[i];
                    const auto& argument = pair ? input[i].children.front() : input[i];
                    const auto expected_type = definition.type_token;
                    const auto actual_type = argument.type_token;
                    const auto rid = actual_type & 0xffffffu;
                    if (argument.kind != metadata::ElementType::ValueType || definition.kind != argument.kind ||
                        expected_type >> 24 != 2 || actual_type >> 24 != 1 || !rid || rid > from.tables.count(1))
                        throw ParseError{4, method.signature_offset, "invalid time value token"};
                    const auto scope = from.tables.get(1, rid, 0);
                    if ((scope & 3u) != 2 || !(scope >> 2) || (from.tables.get(35, scope >> 2, 4) & 1u))
                        throw ParseError{4, method.signature_offset, "invalid time value scope"};
                    const auto declaring = metadata::read_assembly_ref(from.pe, from.tables, scope >> 2);
                    const auto name = std::string(from.tables.string(from.tables.get(1, rid, 2))) + "." +
                                      std::string(from.tables.string(from.tables.get(1, rid, 1)));
                    const auto actual = catalog.resolve(declaring, name);
                    if (ref.type == "System.Threading.Thread" &&
                        (declaring != runtime_identity || name != "System.TimeSpan"))
                        throw ParseError{4, method.signature_offset, "invalid Thread.Sleep duration identity"};
                    if ((duration && name != "System.TimeSpan") || actual.module != binding.declaring_module ||
                        actual.type_rid != (expected_type & 0xffffffu))
                        throw ParseError{4, method.signature_offset, "mismatched time value definition"};
                }
            } else if (method.signature_size != ref.signature.size() ||
                       !std::equal(ref.signature.begin(), ref.signature.end(), image.bytes.data() + method.signature_offset)) {
                throw ParseError{4, method.signature_offset, "mismatched time signature"};
            }
        } else if (wide_int) {
            const auto request = from.signatures().read(token);
            const auto result = module.signatures().read(method.token);
            const auto& input = request.signature.children;
            const auto& target = result.signature.children;
            if (request.generic_arity || result.generic_arity ||
                input.size() != target.size() || input.size() != 1u + ref.signature[1])
                throw ParseError{4, method.signature_offset, "invalid wide integer signature arity"};
            const auto check_type = [&](const metadata::TypeNode& arg, const metadata::TypeNode& def) {
                if (arg.kind != def.kind)
                    throw ParseError{4, method.signature_offset, "mismatched wide integer signature kind"};
                if (arg.kind != metadata::ElementType::ValueType) return;
                const auto actual_type = arg.type_token;
                const auto expected_type = def.type_token;
                const auto rid = actual_type & 0xffffffu;
                if (expected_type >> 24 != 2 || actual_type >> 24 != 1 || !rid || rid > from.tables.count(1))
                    throw ParseError{4, method.signature_offset, "invalid wide integer value token"};
                const auto scope = from.tables.get(1, rid, 0);
                if ((scope & 3u) != 2 || !(scope >> 2) || (from.tables.get(35, scope >> 2, 4) & 1u))
                    throw ParseError{4, method.signature_offset, "invalid wide integer value scope"};
                const auto declaring = metadata::read_assembly_ref(from.pe, from.tables, scope >> 2);
                const auto name = std::string(from.tables.string(from.tables.get(1, rid, 2))) + "." +
                                  std::string(from.tables.string(from.tables.get(1, rid, 1)));
                const auto actual = catalog.resolve(declaring, name);
                if (actual.module != binding.declaring_module || actual.type_rid != (expected_type & 0xffffffu))
                    throw ParseError{4, method.signature_offset, "mismatched wide integer value definition"};
            };
            for (size_t i = 0; i < input.size(); ++i) {
                if (input[i].kind == metadata::ElementType::ByRef) {
                    if (target[i].kind != metadata::ElementType::ByRef ||
                        input[i].children.size() != 1 || target[i].children.size() != 1)
                        throw ParseError{4, method.signature_offset, "invalid wide integer byref slot"};
                    check_type(input[i].children.front(), target[i].children.front());
                } else if (input[i].kind == metadata::ElementType::GenericInst) {
                    if (target[i].kind != metadata::ElementType::GenericInst ||
                        input[i].children.size() != 3 || target[i].children.size() != 3)
                        throw ParseError{4, method.signature_offset, "invalid wide integer tuple slot"};
                    for (size_t j = 0; j < 3; ++j) check_type(input[i].children[j], target[i].children[j]);
                } else {
                    check_type(input[i], target[i]);
                }
            }
        } else if (rune) {
            typed::LinkedSignature expected_rune, actual;
            typed::LinkedRuneTypes names;
            if (!typed::linked_rune_shape(ref.name, ref.signature, names, expected_rune) ||
                !typed::linked_rune_signature(module.view(), method, actual) ||
                actual.result != expected_rune.result || actual.parameters != expected_rune.parameters ||
                actual.signature.instance != expected_rune.signature.instance)
                throw ParseError{4, method.signature_offset, "invalid Rune method identity"};
            const auto check = [&](uint32_t named, uint32_t definition) {
                if (named >> 24 != 1 || !(named & 0xffffffu) || (named & 0xffffffu) > from.tables.count(1) ||
                    definition >> 24 != 2)
                    throw ParseError{4, method.signature_offset, "invalid Rune type token"};
                const auto path = metadata::read_reference_path(from.tables, named);
                if (!path.assembly_ref) throw ParseError{4, method.signature_offset, "missing Rune type scope"};
                const auto exact = catalog.resolve(from.index, path.assembly_ref, path.type);
                if (exact.module != type.module || exact.type_rid != (definition & 0xffffffu))
                    throw ParseError{4, method.signature_offset, "mismatched Rune type reference"};
            };
            if (names.rune) check(names.rune, binding.declaring_type);
            if (names.enum_result || names.span) {
                const auto target = module.signatures().read(method.token);
                const auto& slots = target.signature.children;
                if (slots.size() != actual.parameters.size() + 1 || slots.size() < 2 ||
                    (names.span && slots[1].children.size() != 2))
                    throw ParseError{4, method.signature_offset, "invalid Rune declaration"};
                if (names.enum_result) check(names.enum_result, slots.front().type_token);
                if (names.span) check(names.span, slots[1].children.front().type_token);
            }
        } else if (guid) {
            typed::GuidRequest req;
            if (!typed::linked_guid_request(from.view(), token, req))
                throw ParseError{4, method.signature_offset, "invalid Guid method signature"};
        } else if (const auto tuple = typed::linked_sincos_result(ref.type, ref.name, ref.signature)) {
            const auto* data = image.bytes.data() + method.signature_offset;
            const auto tuple_type = typed::linked_sincos_result(
                method.type, method.name, {data, data + method.signature_size});
            if (module.identity != core_identity || binding.hierarchy.size() != 1 || method.type != ref.type ||
                tuple >> 24 != 1 || tuple_type >> 24 != 2 || (tuple & 0xffffffu) > from.tables.count(1))
                throw ParseError{4, method.signature_offset, "invalid SinCos tuple signature"};
            const auto path = metadata::read_reference_path(from.tables, tuple);
            const auto actual = catalog.resolve_scope(from.index, path.assembly_ref, path.type);
            if (actual.module != binding.declaring_module || actual.type_rid != (tuple_type & 0xffffffu))
                throw ParseError{4, method.signature_offset, "mismatched SinCos tuple definition"};
        } else if (const auto mode = typed::linked_round_parameter(ref.type, ref.name, ref.signature)) {
            const auto* data = image.bytes.data() + method.signature_offset;
            const auto mode_type = typed::linked_round_parameter(
                method.type, method.name, {data, data + method.signature_size});
            typed::LinkedEnum actual;
            if (module.identity != core_identity || binding.hierarchy.size() != 1 || method.type != ref.type ||
                (mode >> 24) != 1 || (mode_type >> 24) != 2 || data[1] != ref.signature[1] ||
                enum_definition({&source, mode}, actual) != 8 || !(actual == typed::LinkedEnum{&image, mode_type}))
                throw ParseError{4, method.signature_offset, "mismatched MidpointRounding argument"};
        } else if (const auto category = typed::linked_category_result(ref.type, ref.name, ref.signature)) {
            // The caller names a TypeRef, possibly through a facade. The target
            // must declare that exact enum, including its defining image.
            const auto* data = image.bytes.data() + method.signature_offset;
            const auto result = typed::linked_category_result(method.type, method.name,
                {data, data + method.signature_size});
            typed::LinkedEnum actual;
            typed::LinkedSignature slots;
            if (module.identity != core_identity || binding.hierarchy.size() != 1 || method.type != ref.type ||
                (category >> 24) != 1 || (result >> 24) != 2 ||
                enum_definition({&source, category}, actual) != 8 || !(actual == typed::LinkedEnum{&image, result}) ||
                !typed::linked_span_signature(module.view(), method, slots) || slots.result != 0x11)
                throw ParseError{4, method.signature_offset, "mismatched UnicodeCategory result"};
        } else if (bit_conv) {
            typed::BitConverterRequest bc_req;
            if (!typed::linked_bit_converter_request(from.view(), token, bc_req))
                throw ParseError{4, method.signature_offset, "unsupported BitConverter signature"};
        } else if (current) {
            if (!typed::linked_current_thread_result(from.view(), token, module.view(), method))
                throw ParseError{4, method.signature_offset, "invalid Thread return identity"};
        } else if (!append && (method.signature_size != ref.signature.size() ||
                              !std::equal(ref.signature.begin(), ref.signature.end(),
                                          image.bytes.data() + method.signature_offset))) {
            // The hierarchy binder matched the referenced method. Independently
            // check both System.Exception TypeRefs before ignoring a RID change.
            typed::LinkedSignature requested, defined;
            const auto* data = image.bytes.data() + method.signature_offset;
            const auto same_slot = [&](typed::Type a, typed::Type b) {
                if (a == b) return true;
                if (a.kind != typed::Kind::Exception || b.kind != typed::Kind::Exception) return false;
                const auto* left = typed::framework_exception_name(from.view(), a.token);
                const auto* right = typed::framework_exception_name(module.view(), b.token);
                return left && right && std::string_view(left) == std::string_view(right);
            };
            if (module.identity == core_identity || from.identity == core_identity ||
                !typed::linked_exception_signature(from.view(), ref.signature, requested) ||
                !typed::linked_exception_signature(module.view(), {data, data + method.signature_size}, defined) ||
                requested.result != defined.result || requested.parameters != defined.parameters ||
                !same_slot(requested.signature.result, defined.signature.result) ||
                !std::equal(requested.signature.parameters.begin(), requested.signature.parameters.end(),
                            defined.signature.parameters.begin(), defined.signature.parameters.end(),
                            same_slot))
                throw ParseError{4, method.signature_offset, "mismatched managed signature"};
        }
        return {&image, &method, {}, binding.hierarchy.size() > 1};
    }

    static int32_t strict(void* user, const Image& source, uint32_t token, const MemberIdentity& ref,
                          const Image*& image, const Method*& method) {
        if (!scalar(ref)) return 5;
        const auto selected = static_cast<const Index*>(user)->resolve(source, token, ref);
        if (!selected.arguments.empty() || selected.inherited) return 5;
        image = selected.image;
        method = selected.method;
        return 0;
    }

    ir::Program scalar_graph(const Image& source, uint32_t token, const MemberIdentity& ref);
    ir::Program scalar_graph(const typed::LinkedTarget& selected, const MemberIdentity* ref);
    bool verified_scalar(const Image& source, uint32_t token, const MemberIdentity& ref) override {
        return scalar(ref) && !scalar_graph(source, token, ref).functions.empty();
    }

    metadata::AssemblyCatalog catalog;
    std::map<std::pair<const Image*, uint32_t>, std::shared_ptr<const typed::LinkedSequence>> sequences;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedLinqExtra>> linq_extra_calls;
    std::vector<std::shared_ptr<Module>> modules;
    std::map<const Image*, const Module*> by_image;
    std::unique_ptr<typed::LinkedListSpan> list_projection;
    std::unique_ptr<typed::LinkedListCursor> list_cursor;
    std::map<std::tuple<const Image*, uint32_t, uint32_t>, const Method*> cursor_sites;
    std::map<const Image*, std::set<uint32_t>> span_sites;
    // Array method definitions are shared across disjoint element stores.
    std::map<std::pair<const Method*, uint8_t>, std::unique_ptr<typed::LinkedListItem>> item_entries;
    std::map<const Method*, std::unique_ptr<typed::LinkedValueArray>> value_array_entries;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedValueArray*> value_array_sites;
    std::map<const Method*, std::shared_ptr<const typed::LinkedArrayFill::CoreGraph>> array_fill_graphs;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedArrayFill>> array_fill_sites;
    std::shared_ptr<const typed::LinkedStringReader::CoreGraph> string_reader_graph;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedStringReader>> string_reader_sites;
    std::unique_ptr<typed::LinkedStringReader> string_reader_dispose_site;
    std::unique_ptr<typed::LinkedEncodingUtf32> encoding_utf32_shared;
    std::map<uint32_t, std::unique_ptr<typed::LinkedEncodingUtf32>> encoding_utf32_graphs;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedEncodingUtf32*> encoding_utf32_sites;
    std::shared_ptr<const typed::LinkedBufferedStream::CoreGraph> buffered_stream_graph;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedBufferedStream>> buffered_stream_sites;
    std::array<std::unique_ptr<typed::LinkedBufferedStream>,
               static_cast<size_t>(typed::LinkedBufferedStream::EntryKind::Count)> buffered_stream_ops;
    // Predicate TypeSpec tokens are local to the calling image.
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedListItem>> predicate_entries;
    // Source identity, original call token, constrained receiver and closed scalar operation.
    using InterpolationSite = std::tuple<const Image*, uint32_t, uint32_t, uint32_t>;
    std::map<InterpolationSite, std::unique_ptr<const typed::LinkedInterpolation>> interpolations;
    using DateFormatSite = std::tuple<const Image*, uint32_t, uint32_t>;
    std::map<DateFormatSite, std::unique_ptr<const typed::LinkedDateFormat>> date_formats;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedListItem*> item_sites;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedTypeQuery*> type_query_sites;
    using SpanTransfers = std::map<uint32_t, std::unique_ptr<typed::LinkedSpanTransfer>>;
    std::map<std::pair<const Image*, uint32_t>, SpanTransfers> span_transfers;
    using MemoryOpsMap = std::map<uint32_t, std::unique_ptr<typed::LinkedMemoryOps>>;
    std::map<std::pair<const Image*, uint32_t>, MemoryOpsMap> memory_ops;
    std::map<typed::LinkedTypeQuery::Entry, std::unique_ptr<typed::LinkedTypeQuery>> type_queries;
    std::map<typed::LinkedCtorInvoke::Entry, std::unique_ptr<typed::LinkedCtorInvoke>> ctor_invokes;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedCtorInvoke>> ctor_invoke_generics;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedCtorInvoke*> ctor_invoke_sites;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedVectorIO>> vector_io_sites;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedBinaryPrimitives>> binary_primitives;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedStreamText>> stream_text_sites;
    std::map<std::pair<const Image*, uint32_t>, std::pair<const typed::LinkedStreamText*, const typed::LinkedStreamText*>> stream_text_dispose_sites;
    std::unique_ptr<typed::LinkedStreamText> stream_reader_dispose;
    std::unique_ptr<typed::LinkedStreamText> stream_writer_dispose;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedRecord>> records;
    std::map<std::tuple<const Image*, uint32_t, uint32_t>, std::unique_ptr<typed::LinkedRuntimeInfo>> runtime_info_sites;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedStopwatch>> stopwatches;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedStopwatch>> stopwatch_fields;
    std::map<const Image*, std::shared_ptr<const typed::LinkedRandom::Graph>> random_graphs;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedRandom>> randoms;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedEnvironment>> environment_readonly_sites;
    std::map<const Image*, std::shared_ptr<const typed::LinkedVersion::Program>> version_programs;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedVersion>> versions;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedBinaryIO>> binary_io_sites;
    std::map<std::pair<const Image*, uint32_t>, std::pair<const typed::LinkedBinaryIO*, const typed::LinkedBinaryIO*>> binary_io_dispose_sites;
    std::unique_ptr<typed::LinkedBinaryIO> binary_reader_dispose;
    std::unique_ptr<typed::LinkedBinaryIO> binary_writer_dispose;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedOs>> os_sites;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedTupleRead>> tuple_reads;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedDelegateIteration>> iterations;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedWeakReference>> weak_refs;
    std::map<std::tuple<const Image*, uint32_t, uint32_t>, std::unique_ptr<typed::LinkedTimeFormat>> time_formats;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedTimeFormat>> boxed_time_formats;
    std::map<std::tuple<const Image*, uint32_t, uint32_t>, std::unique_ptr<const typed::LinkedDtoFormat>> dto_formats;
    struct ReflectedTypes {
        std::map<uint32_t, ReflectedGeneric> tokens;
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> definitions;  // Image and TypeDef RID.
        std::map<uint32_t, uint32_t> arities;  // Canonical framework TypeRef to verified parameter count.
        std::map<std::pair<uint32_t, std::vector<uint32_t>>, uint32_t> instances;
    };
    std::map<const Image*, ReflectedTypes> reflected_types;
    std::map<uint32_t, std::pair<const typed::Module*, uint32_t>> registered_definitions;
    std::map<uint32_t, std::unique_ptr<typed::LinkedStringSlice>> string_slices;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedStringSlice*> string_slice_sites;
    std::map<uint32_t, std::unique_ptr<typed::LinkedStringCasing>> string_casings;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedStringCasing*> string_casing_sites;
    std::shared_ptr<const typed::LinkedBitArray::Program> bit_array_program;
    std::map<uint32_t, std::unique_ptr<typed::LinkedBitArray>> bit_arrays;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedBitArray*> bit_array_sites;
    std::map<const Image*, std::shared_ptr<const typed::LinkedConvertBase64::Shared>> convert_base64_shared;
    std::map<uint32_t, std::unique_ptr<typed::LinkedConvertBase64>> convert_base64s;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedConvertBase64*> convert_base64_sites;
    std::shared_ptr<const typed::LinkedMathHelpers::Program> math_helpers_program;
    std::map<uint32_t, std::unique_ptr<typed::LinkedMathHelpers>> math_helpers_entries;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedMathHelpers*> math_helpers_sites;
    std::map<uint32_t, std::unique_ptr<typed::LinkedPath>> path_graphs;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedPath*> path_sites;
    std::unique_ptr<typed::LinkedEncoding> encoding_program;
    std::map<uint32_t, std::unique_ptr<typed::LinkedEncoding>> encodings;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedEncoding*> encoding_sites;
    std::shared_ptr<const typed::LinkedCancellation::Graph> cancellation_graph;
    std::map<std::tuple<const Image*, uint32_t, uint32_t>, std::unique_ptr<typed::LinkedCancellation>> cancellation_sites;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedCancellation>> cancellation_dispose_sites;
    std::unique_ptr<typed::LinkedUri> uri_graph;
    std::map<std::pair<const Image*, uint32_t>, typed::LinkedUriSite> uri_sites;
    std::map<std::tuple<const Image*, uint32_t, uint8_t>, typed::LinkedUriSite> uri_overrides;
    std::map<const Image*, std::shared_ptr<const typed::LinkedConvertHex::Shared>> convert_hex_shared;
    std::map<uint32_t, std::unique_ptr<typed::LinkedConvertHex>> convert_hexes;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedConvertHex*> convert_hex_sites;
    std::map<uint32_t, std::unique_ptr<typed::LinkedCrypto>> cryptos;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedCrypto*> crypto_sites;
    std::map<uint32_t, std::unique_ptr<typed::LinkedStringEdit>> string_edits;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedStringEdit*> string_edit_sites;
    std::map<uint32_t, std::unique_ptr<typed::LinkedStringOps>> string_ops;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedStringOps*> string_ops_sites;
    std::map<uint32_t, std::unique_ptr<typed::LinkedShaHash>> sha_hash_graphs;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedShaHash*> sha_hash_sites;
    std::map<uint32_t, std::unique_ptr<typed::LinkedHmacHash>> hmac_hash_graphs;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedHmacHash*> hmac_hash_sites;
    std::shared_ptr<const typed::LinkedBigInteger::Program> big_integer_program;
    std::map<std::pair<uint32_t, bool>, std::unique_ptr<typed::LinkedBigInteger>> big_integer_graphs;
    std::map<std::tuple<const Image*, uint32_t, uint32_t>, const typed::LinkedBigInteger*> big_integer_sites;
    std::map<std::tuple<uint32_t, uint32_t, uint8_t>, std::unique_ptr<typed::LinkedEnumParse>> enum_parse_graphs;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedEnumParse*> enum_parse_sites;
    std::shared_ptr<const typed::LinkedStringFormat::Program> string_format_program;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedStringFormat>> string_format_sites;
    std::map<uint32_t, std::unique_ptr<typed::LinkedManifest>> manifests;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedThreadPool>> thread_pool_sites;
    struct InterlockedKey {
        const Image* image = nullptr;
        uint32_t token = 0;
        uint32_t call_id = 0;
        uint32_t type_kind = 0;
        uint32_t type_token = 0;
        bool operator<(const InterlockedKey& o) const noexcept {
            return std::tie(image, token, call_id, type_kind, type_token) <
                   std::tie(o.image, o.token, o.call_id, o.type_kind, o.type_token);
        }
    };
    static InterlockedKey interlocked_key(const Image& source, uint32_t token, const typed::Call& call) noexcept {
        typed::Type concrete = call.signature.result.kind != typed::Kind::Void
            ? call.signature.result
            : (call.signature.parameters.size() >= 2 ? call.signature.parameters[1] : typed::Type{});
        if (!call.signature.parameters.empty() && (call.signature.parameters[0].token >> 24) == 2 &&
            (concrete.kind == typed::Kind::I32 || concrete.kind == typed::Kind::I64)) {
            concrete.token = call.signature.parameters[0].token;
        }
        return {&source, token, call.id, static_cast<uint32_t>(concrete.kind), concrete.token};
    }
    std::shared_ptr<const typed::LinkedInterlocked::Graph> interlocked_graph;
    std::map<InterlockedKey, std::unique_ptr<typed::LinkedInterlocked>> interlocked_sites;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedLock>> lock_sites;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedManifest*> manifest_sites;
    std::unique_ptr<typed::LinkedJsonWriter> json_writer_disposer;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedJsonWriter>> json_writer_sites;
    std::unique_ptr<typed::LinkedEncodingWide> encoding_wide_program;
    std::map<uint32_t, std::unique_ptr<typed::LinkedEncodingWide>> encodings_wide;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedEncodingWide*> encoding_wide_sites;
    std::unique_ptr<typed::LinkedTypeTest> type_test;
    std::set<std::pair<const Image*, uint32_t>> type_test_sites;
    std::shared_ptr<const typed::LinkedDecimalCalc::Program> decimal_calc_program;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedDecimalCalc>> decimal_calc_sites;
    std::map<std::pair<const Method*, uint8_t>, std::unique_ptr<typed::LinkedListAdd>> capacity_entries;
    std::map<std::pair<const Image*, uint32_t>, const typed::LinkedListAdd*> capacity_sites;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedSortedList>> sorted_list_sites;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedSortedList>> sorted_list_view_sites;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedBuilderAppend>> append_sites;
    std::shared_ptr<const typed::LinkedStringWriter::CoreGraph> string_writer_graph;
    std::map<std::pair<const Image*, uint32_t>, std::unique_ptr<typed::LinkedStringWriter>> string_writer_sites;
    std::unique_ptr<typed::LinkedStringWriter> string_writer_dispose_site;
    std::unique_ptr<typed::LinkedStringWriter> string_writer_to_string_site;
};

ManagedCalls::ManagedCalls(const std::vector<const Image*>& images) : images_(images) {}
ManagedCalls::~ManagedCalls() = default;

std::pair<uint32_t, std::string> ManagedCalls::registered_struct(const typed::Module& source,
                                                              uint32_t reference) {
    const auto path = metadata::read_reference_path(source.tables, reference);
    if (!path.assembly_ref) return {};
    const auto simple = source.tables.string(source.tables.get(35, path.assembly_ref, 6));
    if (std::none_of(images_.begin(), images_.end(), [&](const Image* image) {
        return image->assembly_name == simple;
    })) return {};
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto caller = index_->by_image.find(&source.image);
    if (caller == index_->by_image.end()) throw ParseError{3, 0, "unregistered reflection caller"};
    const auto resolved = index_->catalog.resolve(caller->second->index, path.assembly_ref, path.type);
    const auto& owner = *index_->modules.at(resolved.module);
    if (&owner.image == &source.image) return {};
    const auto token = 0x02000000u | resolved.type_rid;
    const auto& type = owner.view().classes.at(token);
    if (!type.value_type || type.generic || (type.attributes & 7u) != 1u) return {};
    if (owner.tables.count(12) > 65536) throw ParseError{7, 0, "attribute count limit"};
    if (typed::byref_like_attribute(owner.image, owner.tables, token, [](uint32_t) {})) return {};
    // Count full TypeDef ranges. Equal names and equal RIDs in distinct
    // modules remain distinct, while aliases resolving to one TypeDef agree.
    uint64_t ordinal = resolved.type_rid;
    for (size_t i = 0; i < resolved.module; ++i) ordinal += index_->modules[i]->tables.count(2);
    if (ordinal > 0xffffffu) throw ParseError{7, 0, "registered type identity limit"};
    const auto id = static_cast<uint32_t>(ordinal);
    index_->registered_definitions.emplace(id, std::make_pair(&owner.view(), token));
    return {id, path.type};
}

uint32_t ManagedCalls::registered_definition(uint32_t ordinal) const {
    if (!index_) return 0;
    const auto item = index_->registered_definitions.find(ordinal);
    return item == index_->registered_definitions.end() ? 0u : item->second.second;
}

const typed::Module* ManagedCalls::registered_owner(uint32_t ordinal) const {
    if (!index_) return nullptr;
    const auto item = index_->registered_definitions.find(ordinal);
    return item == index_->registered_definitions.end() ? nullptr : item->second.first;
}

const Image* ManagedCalls::loaded_assembly(const Image& source, std::string_view simple,
                                           std::string_view display) {
    return loaded_assembly(source, simple, display, {});
}

const Image* ManagedCalls::loaded_assembly(const Image& source, std::string_view simple,
                                           std::string_view display, std::string_view culture) {
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto from = index_->by_image.find(&source);
    if (from == index_->by_image.end()) throw ParseError{3, 0, "foreign assembly request"};
    const auto equal = [](std::string_view a, std::string_view b) {
        const auto fold = [](char c) { return ('A' <= c && c <= 'Z') ? c + ('a' - 'A') : int(c); };
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
            [&](char x, char y) { return fold(x) == fold(y); });
    };
    const auto qualified = display.empty() ? std::string{} : std::string(display) + ", Flags=0";
    const Image* candidate = nullptr;
    size_t count = 0;
    for (const auto& module : index_->modules) {
        if (!equal(simple, module->image.assembly_name)) continue;
        if (!qualified.empty()) {
            if (!equal(qualified, module->identity)) continue;
        } else if (!equal(culture, module->tables.string(module->tables.get(32, 1, 8)))) continue;
        candidate = &module->image;
        ++count;
    }
    if (count < 2) return candidate;
    if (qualified.empty()) {
        // A simple request does not carry the version of a static call.
        // When several explicit versions exist use a unique declared edge,
        // never image arrival order, to disambiguate them.
        const auto& caller = *from->second;
        const Image* selected = nullptr;
        for (uint32_t row = 1; row <= caller.tables.count(35); ++row) {
            if (!equal(simple, caller.tables.string(caller.tables.get(35, row, 6))) ||
                !equal(culture, caller.tables.string(caller.tables.get(35, row, 7)))) continue;
            const auto key = metadata::read_assembly_ref(caller.pe, caller.tables, row);
            const auto& actual = index_->modules.at(index_->catalog.bind(key))->image;
            if (selected && selected != &actual) throw ParseError{4, 0, "ambiguous version request"};
            selected = &actual;
        }
        if (selected) return selected;
    }
    throw ParseError{4, 0, "ambiguous loaded assembly"};
}

uint32_t ManagedCalls::framework_type(const Image& source, uint32_t token, const Image& core) const {
    return framework_type(source, token, core, nullptr);
}

uint32_t ManagedCalls::framework_type(const Image& source, uint32_t token, const Image& core,
                                      uint32_t* reflection_module) const {
    if (!index_) throw ParseError{3, 0, "missing framework type catalog"};
    const auto from = index_->by_image.find(&source);
    if (from == index_->by_image.end()) throw ParseError{3, 0, "unregistered framework type caller"};
    const auto& caller = *from->second;
    const auto path = metadata::read_reference_path(caller.tables, token);
    if (!path.assembly_ref) throw ParseError{5, 0, "missing framework type scope"};
    const auto target = index_->catalog.resolve(caller.index, path.assembly_ref, path.type);
    const auto& owner = *index_->modules.at(target.module);
    const auto& scope = *index_->modules.at(index_->catalog.bind(
        metadata::read_assembly_ref(caller.pe, caller.tables, path.assembly_ref)));
    constexpr std::string_view tracing_identity =
        "System.Diagnostics.Tracing, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    constexpr std::string_view metadata_identity =
        "System.Reflection.Metadata, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    const bool valid_scope = !scope.module_init &&
        (!index_->private_scope || index_->registered_framework.count(&scope.image));
    // The two facades forward their public TypeRefs into CoreLib. The
    // metadata library defines its own types. Its TypeDef RID must never
    // be interpreted in the CoreLib table, even for an identical RID.
    if ((scope.identity == tracing_identity &&
         (!valid_scope || !Index::pinned(scope.image,
             "b8274d672ee21b7ab2b579aec0c55795cb9fb3e1f15e9b3c2ee07d90260a3fa2",
             "ce4f0aad8110652ff13a650fb464444d6da1f2fe3e20af2a8e58e29bf1efe6e8"))) ||
        (scope.identity == interop_identity && (!valid_scope || !Index::pinned_interop(scope.image))))
        throw ParseError{4, 0, "unverified literal type facade"};
    uint32_t module = 1;
    if (&owner.image != &core || owner.identity != core_identity) {
        if (!reflection_module || &scope != &owner || owner.identity != metadata_identity ||
            !valid_scope || !Index::pinned(scope.image,
                "5af6e802d91f1e404a95c55e23310185e7de09adac62ffd6fd56b98a6b31b15d",
                "76a5af4b8af5b281b34cf50ad5b881887b7aa0ef875ca600098cf4f688235e0a") ||
            !owner.access.visible(target.type_rid))
            throw ParseError{4, 0, "incorrect forwarded framework type owner"};
        module = 3u + static_cast<uint32_t>(target.module);
    }
    if (reflection_module) *reflection_module = module;
    return 0x02000000u | target.type_rid;
}

const typed::Module* ManagedCalls::diagnostic_module(const Image& image) const noexcept {
    if (!index_ || index_->private_scope) return nullptr;
    const auto found = index_->by_image.find(&image);
    return found == index_->by_image.end() ? nullptr : found->second->typed_view.get();
}

const typed::Module& ManagedCalls::core_definition(std::string_view name, uint32_t& definition) {
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto type = index_->catalog.resolve(core_identity, name);
    const auto& module = *index_->modules.at(type.module);
    if (module.identity != core_identity)
        throw ParseError{4, 0, "forwarded CoreLib runtime class"};
    definition = 0x02000000u | type.type_rid;
    return module.view();
}

const typed::Module* ManagedCalls::instance_class(const typed::Module& caller, uint32_t token,
                                                   uint32_t& definition) {
    return application_class(caller, token, definition, ClassUse::Instance);
}

const typed::Module* ManagedCalls::static_field_class(const typed::Module& caller, uint32_t token,
                                                      uint32_t& definition) {
    return application_class(caller, token, definition, ClassUse::StaticField);
}

const typed::Module* ManagedCalls::static_field_owner(const typed::Module& caller, uint32_t token,
                                                      uint32_t& definition) {
    return application_class(caller, token, definition, ClassUse::StaticOwner);
}

uint32_t ManagedCalls::static_module_initializer(const metadata::Image& image) const {
    if (!index_) throw ir::Error{3, 0, 0, "unbound static module registry", &image};
    const auto& module = *index_->by_image.at(&image);
    if (!module.module_init) return 0;
    const auto init = module.view().classes.at(0x02000001u).initializer;
    if (!init) throw ir::Error{3, 0, 0, "invalid static module initializer", &image};
    return init;
}

const typed::Module* ManagedCalls::array_class(const typed::Module& caller, uint32_t token,
                                              uint32_t& definition) {
    uint32_t candidate = 0;
    const auto* source = application_class(caller, token, candidate, ClassUse::Array);
    if (!source || !typed::vector_reference_argument(source->classes, candidate)) return nullptr;
    definition = candidate;
    return source;
}

const typed::Module* ManagedCalls::application_class(const typed::Module& caller, uint32_t token,
                                                    uint32_t& definition, ClassUse use) {
    const auto rid = token & 0xffffffu;
    if (token >> 24 != 1 || !rid || rid > caller.tables.count(1)) return nullptr;
    std::vector<std::string_view> nested;
    std::vector<uint32_t> visited;
    uint32_t current = rid;
    uint32_t assembly = 0;
    std::string_view outer_name, outer_space;
    size_t path_budget = 65536;
    for (;;) {
        if (!current || current > caller.tables.count(1)) return nullptr;
        if (std::find(visited.begin(), visited.end(), current) != visited.end())
            throw ParseError{3, caller.tables.offset(1, current, 0), "cyclic nested TypeRef"};
        if (nested.size() >= 64) return nullptr;
        visited.push_back(current);
        const auto scope = caller.tables.get(1, current, 0);
        const auto name = caller.tables.string(caller.tables.get(1, current, 1));
        const auto space = caller.tables.string(caller.tables.get(1, current, 2));
        if (name.empty() || name.find_first_of(".+") != name.npos || name.size() >= path_budget)
            return nullptr;
        path_budget -= name.size() + 1;
        if ((scope & 3u) == 3) {
            if (use != ClassUse::StaticOwner || !space.empty()) return nullptr;
            nested.push_back(name);
            current = scope >> 2;
            continue;
        }
        if ((scope & 3u) != 2 || !(scope >> 2) || space.find('+') != space.npos ||
            space.size() >= path_budget) return nullptr;
        assembly = scope >> 2;
        outer_name = name;
        outer_space = space;
        break;
    }
    // This import path is limited to unsigned application references. Framework
    // and strong-named calls keep their existing checked binders.
    if (caller.tables.get(35, assembly, 4) || caller.tables.blob(caller.tables.get(35, assembly, 5)).size)
        return nullptr;
    const auto simple = caller.tables.string(caller.tables.get(35, assembly, 6));
    if (std::none_of(images_.begin(), images_.end(), [&](const Image* m) {
            return m != &caller.image && m->assembly_name == simple;
        })) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& source = *index_->by_image.at(&caller.image);
    std::string path = outer_space.empty() ? std::string(outer_name)
                                           : std::string(outer_space) + "." + std::string(outer_name);
    for (auto it = nested.rbegin(); it != nested.rend(); ++it) {
        path.push_back('+');
        path.append(*it);
    }
    std::string_view redirect;
    if (index_->private_scope && index_->private_references &&
        !index_->registered_framework.count(&caller.image)) {
        const auto culture = caller.tables.string(caller.tables.get(35, assembly, 7));
        const Module* match = nullptr;
        for (const auto& candidate : index_->modules) {
            const auto& rows = candidate->tables;
            if (candidate->image.assembly_name != simple || rows.string(rows.get(32, 1, 8)) != culture) continue;
            if (match) throw ParseError{4, 0, "ambiguous private dependency"};
            match = candidate.get();
        }
        if (match && match != &source && !index_->registered_framework.count(&match->image) &&
            !match->tables.get(32, 1, 5) && !match->tables.blob(match->tables.get(32, 1, 6)).size) {
            const auto expected = metadata::read_assembly_ref(caller.pe, caller.tables, assembly);
            if (match->identity != expected) {
                if (!index_->private_references->accepts(caller.tables, assembly, match->tables, expected))
                    return nullptr;
                redirect = match->identity;
            }
        }
    }
    const auto selected = redirect.empty()
        ? index_->catalog.resolve(source.index, assembly, path)
        : index_->catalog.resolve(redirect, path);
    // A layout key is scoped by the caller AssemblyRef. A facade can
    // forward different classes to different images, so keep it out here.
    if (use != ClassUse::Array &&
        selected.module != index_->catalog.bind(redirect.empty()
            ? std::string_view(metadata::read_assembly_ref(caller.pe, caller.tables, assembly))
            : redirect))
        return nullptr;
    const auto& target = *index_->modules.at(selected.module);
    const auto row = selected.type_rid;
    const bool allow_module_init = use == ClassUse::StaticField || use == ClassUse::StaticOwner;
    if (&target.image == &caller.image || (target.module_init && !allow_module_init) ||
        (target.tables.get(2, row, 0) & 7u) != (nested.empty() ? 1u : 2u) ||
        target.tables.blob(target.tables.get(32, 1, 6)).size) return nullptr;
    const auto& view = target.view();
    uint32_t enclosing = 0x02000000u | row;
    for (const auto segment : nested) {
        const auto& cls = view.classes.at(enclosing);
        const auto cur_rid = enclosing & 0xffffffu;
        if (!cls.enclosing || (target.tables.get(2, cur_rid, 0) & 7u) != 2 ||
            target.tables.string(target.tables.get(2, cur_rid, 1)) != segment ||
            !target.tables.string(target.tables.get(2, cur_rid, 2)).empty())
            return nullptr;
        enclosing = cls.enclosing;
    }
    const auto outer_rid = enclosing & 0xffffffu;
    if (view.classes.at(enclosing).enclosing || (target.tables.get(2, outer_rid, 0) & 7u) != 1 ||
        target.tables.string(target.tables.get(2, outer_rid, 1)) != outer_name ||
        target.tables.string(target.tables.get(2, outer_rid, 2)) != outer_space)
        return nullptr;
    definition = 0x02000000u | row;
    return &view;
}

void ManagedCalls::check_private_token(const typed::Module& caller, uint32_t token) const {
    if (!index_ || !index_->private_scope || !index_->private_references ||
        index_->registered_framework.count(&caller.image)) return;
    const auto found = index_->by_image.find(&caller.image);
    if (found == index_->by_image.end()) return;
    const auto& from = *found->second;
    const auto check_ref = [&](uint32_t ref_token) {
        if ((ref_token >> 24) != 1) return;
        const auto ref_path = metadata::read_reference_path(caller.tables, ref_token);
        const auto row = ref_path.assembly_ref;
        if (!row || caller.tables.get(35, row, 4) || caller.tables.blob(caller.tables.get(35, row, 5)).size) return;
        const auto simple = caller.tables.string(caller.tables.get(35, row, 6));
        const auto culture = caller.tables.string(caller.tables.get(35, row, 7));
        const auto expected = metadata::read_assembly_ref(caller.pe, caller.tables, row);
        const Module* selected = nullptr;
        for (const auto& candidate : index_->modules) {
            const auto& rows = candidate->tables;
            if (candidate->image.assembly_name != simple || rows.string(rows.get(32, 1, 8)) != culture) continue;
            if (selected) throw ParseError{4, 0, "ambiguous private dependency"};
            selected = candidate.get();
        }
        if (!selected) {
            if (index_->catalog.has_simple_name(simple)) return;
            index_->private_references->miss(expected);
            throw ParseError{6, 0, "System.IO.FileNotFoundException"};
        }
        const auto& target = selected->tables;
        if (selected == &from || selected->identity == expected ||
            index_->registered_framework.count(&selected->image) ||
            target.get(32, 1, 5) || target.blob(target.get(32, 1, 6)).size) return;
        if (!index_->private_references->accepts(caller.tables, row, target, expected)) {
            index_->private_references->miss(expected);
            throw ParseError{6, 0, "System.IO.FileNotFoundException"};
        }
    };
    size_t budget = 4096;
    const auto check_node = [&](const auto& self, const metadata::TypeNode& node) -> void {
        if (!budget) return;
        --budget;
        if ((node.type_token >> 24) == 1) check_ref(node.type_token);
        for (const auto& child : node.children) self(self, child);
    };
    const auto inspect = [&](const auto& self, uint32_t item) -> void {
        if (!budget) return;
        --budget;
        const auto table = item >> 24;
        const auto rid = item & 0xffffffu;
        if (table == 1) {
            check_ref(item);
        } else if (table == 27 && rid && rid <= caller.tables.count(27)) {
            check_node(check_node, metadata::read_type_spec(caller.pe, caller.tables, item, {64, 64}).type);
        } else if (table == 10 && rid && rid <= caller.tables.count(10)) {
            const auto parent = caller.tables.get(10, rid, 0);
            if ((parent & 7u) == 1) check_ref(0x01000000u | (parent >> 3));
            else if ((parent & 7u) == 4) self(self, 0x1b000000u | (parent >> 3));
            const auto blob = caller.tables.blob(caller.tables.get(10, rid, 2));
            if (blob.size) {
                const auto* bytes = caller.image.bytes.data() + blob.offset;
                const metadata::SignatureContext ctx{caller.tables.count(2), caller.tables.count(1), 64, 64};
                if (bytes[0] == 6) {
                    check_node(check_node, metadata::decode_field_signature_tree(bytes, blob.size, blob.offset, ctx));
                } else {
                    const auto sig = metadata::decode_method_signature_tree(
                        bytes, blob.size, blob.offset, ctx, metadata::MethodSignatureKind::Reference);
                    check_node(check_node, sig.signature);
                }
            }
        } else if (table == 43 && rid && rid <= caller.tables.count(43)) {
            const auto spec = metadata::read_method_spec(caller.pe, caller.tables, item, {64, 64});
            if ((spec.method_token >> 24) == 10) self(self, spec.method_token);
            for (const auto& arg : spec.arguments) check_node(check_node, arg);
        }
    };
    try {
        inspect(inspect, token);
    } catch (const ParseError& error) {
        if (error.status == 6 || error.status == 4) throw;
    }
}

void ManagedCalls::check_private_locals(const typed::Module& caller, const metadata::Method& method) const {
    if (!method.local_signature || !index_ || !index_->private_scope || !index_->private_references ||
        index_->registered_framework.count(&caller.image)) return;
    const auto rid = method.local_signature & 0xffffffu;
    if ((method.local_signature >> 24) != 17 || !rid || rid > caller.tables.count(17)) return;
    const auto blob = caller.tables.blob(caller.tables.get(17, rid, 0));
    if (!blob.size) return;
    try {
        const metadata::SignatureContext ctx{caller.tables.count(2), caller.tables.count(1), 64, 64};
        const auto nodes = metadata::decode_local_signature_tree(
            caller.image.bytes.data() + blob.offset, blob.size, blob.offset, ctx);
        size_t budget = 4096;
        const auto visit = [&](const auto& self, const metadata::TypeNode& node) -> void {
            if (!budget) return;
            --budget;
            if ((node.type_token >> 24) == 1) check_private_token(caller, node.type_token);
            for (const auto& child : node.children) self(self, child);
        };
        for (const auto& node : nodes) visit(visit, node);
    } catch (const ParseError& error) {
        if (error.status == 6 || error.status == 4) throw;
    }
}

const typed::PropertyInvocation* ManagedCalls::property_site(const Image& caller, uint32_t token) const {
    if (!index_) return nullptr;
    const auto found = index_->property_sites.find({&caller, token});
    return found == index_->property_sites.end() ? nullptr : found->second.get();
}

std::pair<const typed::Module*, uint32_t> ManagedCalls::reflection_target(
    const typed::Module& caller, uint32_t token, const MemberIdentity& ref) {
    constexpr std::string_view facade =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (ref.assembly != facade && ref.assembly != core_identity) return {};
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
            return image->assembly_name == "System.Private.CoreLib";
        })) return {};
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&caller.image);
    const auto target = index_->catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index_->modules.at(target.module);
    if (core.identity != core_identity) throw ParseError{4, 0, "invalid reflection assembly"};
    const auto resolved = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index_->catalog);
    if (resolved.referenced_module != target.module || resolved.declaring_module != target.module ||
        resolved.hierarchy.size() != 1 || resolved.declaring_type != (0x02000000u | target.type_rid) ||
        resolved.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid reflection invocation declaration"};
    return {&core.view(), resolved.method_token};
}

const typed::PropertyInvocation* ManagedCalls::bind_property(const typed::Module& caller, uint32_t token) {
    if (const auto* cached = property_site(caller.image, token)) return cached;
    MemberIdentity ref;
    if (metadata::read_member_identity(caller.pe, caller.tables, token, ref) ||
        ref.type != "System.Reflection.PropertyInfo" || (ref.name != "GetValue" && ref.name != "SetValue"))
        return nullptr;
    const auto target = reflection_target(caller, token, ref);
    if (!target.first) return nullptr;
    auto body = std::make_unique<typed::PropertyInvocation>(*target.first, target.second);
    const auto key = std::make_pair(&caller.image, token);
    return index_->property_sites.emplace(key, std::move(body)).first->second.get();
}

const typed::ParameterInvocation* ManagedCalls::parameter_site(const Image& caller, uint32_t token) const {
    if (!index_) return nullptr;
    const auto found = index_->parameter_sites.find({&caller, token});
    return found == index_->parameter_sites.end() ? nullptr : found->second.get();
}

const typed::ParameterInvocation* ManagedCalls::bind_parameter(const typed::Module& caller, uint32_t token) {
    if (const auto* cached = parameter_site(caller.image, token)) return cached;
    MemberIdentity ref;
    if (metadata::read_member_identity(caller.pe, caller.tables, token, ref) ||
        (ref.type != "System.Reflection.ParameterInfo" &&
         !(ref.type == "System.Reflection.PropertyInfo" && ref.name == "GetIndexParameters") &&
         !(ref.type == "System.Reflection.MethodBase" && ref.name == "GetParameters"))) return nullptr;
    const auto target = reflection_target(caller, token, ref);
    if (!target.first) return nullptr;
    auto body = std::make_unique<typed::ParameterInvocation>(*target.first, target.second);
    const auto key = std::make_pair(&caller.image, token);
    return index_->parameter_sites.emplace(key, std::move(body)).first->second.get();
}

const typed::FieldInvocation* ManagedCalls::field_site(const Image& caller, uint32_t token) const {
    if (!index_) return nullptr;
    const auto found = index_->field_sites.find({&caller, token});
    return found == index_->field_sites.end() ? nullptr : found->second.get();
}

const typed::FieldInvocation* ManagedCalls::bind_field(const typed::Module& caller, uint32_t token) {
    if (const auto* cached = field_site(caller.image, token)) return cached;
    MemberIdentity ref;
    if (metadata::read_member_identity(caller.pe, caller.tables, token, ref) ||
        ref.type != "System.Reflection.FieldInfo" || !typed::FieldInvocation::field_candidate(ref.name))
        return nullptr;
    const auto target = reflection_target(caller, token, ref);
    if (!target.first) return nullptr;
    auto body = std::make_unique<typed::FieldInvocation>(*target.first, target.second);
    const auto key = std::make_pair(&caller.image, token);
    return index_->field_sites.emplace(key, std::move(body)).first->second.get();
}

const typed::FieldInvocation* ManagedCalls::field_member_site(const Image& caller, uint32_t token) const {
    if (!index_) return nullptr;
    const auto found = index_->field_member_sites.find({&caller, token});
    return found == index_->field_member_sites.end() ? nullptr : found->second.get();
}

const typed::FieldInvocation* ManagedCalls::bind_field_member(const typed::Module& caller, uint32_t token) {
    if (const auto* cached = field_member_site(caller.image, token)) return cached;
    MemberIdentity ref;
    if (metadata::read_member_identity(caller.pe, caller.tables, token, ref) ||
        ref.type != "System.Reflection.MemberInfo" || !typed::FieldInvocation::member_candidate(ref.name))
        return nullptr;
    const auto target = reflection_target(caller, token, ref);
    if (!target.first) return nullptr;
    auto body = std::make_unique<typed::FieldInvocation>(*target.first, target.second);
    const auto key = std::make_pair(&caller.image, token);
    return index_->field_member_sites.emplace(key, std::move(body)).first->second.get();
}

void ManagedCalls::register_property_slot(const Image& caller, const Method& declaration,
                                          uint32_t method, uint32_t owner) {
    if (!index_ || !method || !owner) throw ParseError{3, 0, "invalid property projection"};
    const auto value = std::make_pair(method, owner);
    const auto slot = index_->property_slots.emplace(std::make_pair(&caller, &declaration), value);
    if (!slot.second && slot.first->second != value)
        throw ParseError{3, 0, "inconsistent property projection"};
}

std::pair<uint32_t, uint32_t> ManagedCalls::property_slot(const Image& caller, const Method& declaration) const {
    if (!index_) return {};
    const auto found = index_->property_slots.find({&caller, &declaration});
    if (found == index_->property_slots.end()) return {};
    return found->second;
}

namespace {
std::vector<uint64_t> caller_scope(const typed::Function& caller, uint32_t constraint) {
    std::vector<uint64_t> scope{caller.method->token, constraint, caller.declaring_arguments.size()};
    for (const auto* args : {&caller.declaring_arguments, &caller.method_arguments}) {
        for (const auto type : *args) scope.push_back((static_cast<uint64_t>(type.kind) << 32) | type.token);
    }
    return scope;
}
}  // namespace

namespace {
std::vector<uint64_t> nullable_scope(const typed::Function& scope, uint32_t constraint) {
    if (!constraint && scope.method_arguments.empty() && scope.declaring_arguments.empty()) return {};
    return caller_scope(scope, constraint);
}
}  // namespace

const typed::LinkedNullable* ManagedCalls::nullable(
    const Image& caller, uint32_t token, const typed::Function& scope, uint32_t constraint) const {
    if (!index_ || scope.origin || !scope.method) return nullptr;
    const auto row = scope.method->token & 0xffffffu;
    if (!row || row > caller.methods.size() || scope.method != &caller.methods[row - 1]) return nullptr;
    const auto found = index_->nullable_calls.find({&caller, token, nullable_scope(scope, constraint)});
    return found == index_->nullable_calls.end() ? nullptr : found->second.get();
}

const typed::LinkedNullable* ManagedCalls::bind_nullable(
    const typed::Module& source, uint32_t token, const typed::Function& scope, uint32_t constraint) {
    const auto call = typed::LinkedNullable::candidate(source, token, scope, constraint);
    if (call.builtin != typed::Builtin::LinkedNullable) return nullptr;
    if (const auto* cached = nullable(source.image, token, scope, constraint)) return cached;
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
        return image->assembly_name == "System.Private.CoreLib";
    })) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);
    Index::ArraySite key{&source.image, token, nullable_scope(scope, constraint)};
    const auto find_core_type = [&](const typed::Module& view, std::string_view ns, std::string_view name) {
        const auto& t = view.tables;
        uint32_t found = 0;
        for (uint32_t i = 1; i <= t.count(2); ++i) {
            if (t.string(t.get(2, i, 1)) == name && t.string(t.get(2, i, 2)) == ns) {
                if (found) throw ParseError{4, 0, "duplicate core nullable type"};
                found = 0x02000000u | i;
            }
        }
        if (!found) throw ParseError{4, 0, "missing core nullable type"};
        return found;
    };
    if (constraint) {
        MemberIdentity ref;
        if (metadata::read_member_identity(from.pe, from.tables, token, ref) || ref.type != "System.Object" ||
            (ref.assembly != runtime_identity && ref.assembly != core_identity))
            throw ParseError{4, 0, "invalid nullable object declaration"};
        const auto object = index_->catalog.resolve(ref.assembly, ref.type);
        const auto& core = *index_->modules.at(object.module);
        const auto& view = core.view();
        const auto spec = metadata::read_type_spec(from.pe, from.tables, constraint,
            {static_cast<uint32_t>(scope.declaring_arguments.size()),
             static_cast<uint32_t>(scope.method_arguments.size())});
        uint32_t owner = 0;
        if (core.identity != core_identity || core.module_init ||
            (index_->private_scope && !index_->registered_framework.count(&core.image)) ||
            index_->runtime_definition(from.view(), spec.type.children.at(0).type_token, owner) != &view)
            throw ParseError{4, 0, "invalid nullable object scope"};

        const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(),
                                                             index_->catalog);
        const auto& declaration = typed::nullable_detail::method(view, slot.method_token);
        const auto base = view.classes.at(owner).base;
        if (slot.member_token != token || slot.referenced_module != object.module ||
            slot.declaring_module != object.module || slot.target_mvid != core.image.mvid ||
            slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | object.type_rid) ||
            base >> 24 != 2 || view.classes.at(base).base != slot.declaring_type ||
            declaration.type != ref.type || declaration.name != ref.name || declaration.flags != 0x1c6 ||
            !declaration.il_size || declaration.calling_convention != 0x20)
            throw ParseError{4, 0, "invalid nullable object hierarchy"};
        typed::nullable_detail::check_parameter(view, owner, base);
        if (typed::local_nullable_enum(call.owner)) {
            if (call.owner.kind != typed::Kind::NullableNumeric || call.id < 4 || call.id > 11 ||
                (ref.name != "Equals" && ref.name != "GetHashCode") ||
                typed::enum_storage_tag(source, call.owner.token) != call.id)
                throw ParseError{5, 0, "unsupported nullable enum override"};
            const auto target = typed::nullable_detail::override_slot(view, owner, ref);
            if (core.needs_init(typed::nullable_detail::method(view, target)))
                throw ParseError{5, 0, "unsupported nullable override initializer"};
            const auto comparer = find_core_type(view, "System.Collections.Generic", "EqualityComparer`1");
            typed::TimeComparerRequest request{};
            request.receiver = typed::local_comparer_type(call.owner.token, true);
            request.enum_tag = static_cast<uint8_t>(call.id);
            request.name = ref.name;
            const auto cmp_target = typed::time_comparer_target(view, request, comparer, call.owner.token,
                                                                &from.view(), *index_);
            auto operation = std::make_shared<const typed::LinkedTimeDefault>(view, request, cmp_target, from.view());
            auto graph = std::make_unique<typed::LinkedNullable>(view, owner, target, call, slot.method_token,
                                                                 0, nullptr, std::move(operation));
            return index_->nullable_calls.emplace(std::move(key), std::move(graph)).first->second.get();
        }
        const typed::Type value{typed::Kind::Struct, call.owner.token};
        const bool closed = typed::closed_static_receiver(value);
        // A constructed struct has a pool identity, not a TypeDef token.
        // Resolve the slot against its definition and retain the exact value
        // identity on the original binding for the plan-local specialization.
        const auto payload = closed
            ? typed::generic_argument_node(source, value).children.at(0).type_token : value.token;
        if (payload >> 24 != 2 || (!closed && !source.classes.at(payload).value_type) ||
            !source.classes.at(payload).sealed || source.classes.at(payload).generic != closed ||
            typed::byref_like_attribute(source.image, source.tables, payload, [](uint32_t) {}))
            throw ParseError{5, 0, "unsupported nullable override payload"};
        const auto parent = from.tables.get(2, payload & 0xffffffu, 3);
        uint32_t resolved = 0;
        if ((parent & 3u) != 1 ||
            index_->runtime_definition(from.view(), 0x01000000u | (parent >> 2), resolved) != &view ||
            resolved != base)
            throw ParseError{4, 0, "invalid nullable value base"};
        const auto inherited = typed::nullable_detail::override_slot(view, base, ref);
        const auto target = typed::nullable_detail::override_slot(view, owner, ref);
        const bool allow_inherited = ref.name == "ToString" ||
                                     (!closed && (ref.name == "Equals" || ref.name == "GetHashCode"));
        const auto callback = typed::nullable_detail::override_slot(source, payload, ref, allow_inherited);
        if (!callback && ref.name == "GetHashCode") {
            // A custom Equals requires the field-aware ValueType strategy.
            auto equality = ref;
            equality.name = "Equals";
            equality.signature = {0x20,1,2,0x1c};
            if (typed::nullable_detail::override_slot(source, payload, equality, true))
                throw ParseError{5, 0, "unsupported nullable hash equality override"};
        }
        if (core.needs_init(typed::nullable_detail::method(view, target)) ||
            (!callback && core.needs_init(typed::nullable_detail::method(view, inherited))))
            throw ParseError{5, 0, "unsupported nullable override initializer"};
        auto graph = std::make_unique<typed::LinkedNullable>(view, owner, target, call, slot.method_token, callback,
                                                           &source);
        if (!callback && graph->inherited()->target().token != inherited)
            throw ParseError{4, 0, "incorrect nullable inherited slot"};
        return index_->nullable_calls.emplace(std::move(key), std::move(graph)).first->second.get();
    }
    if ((token >> 24) == 43) {
        if (!typed::local_nullable_enum(call.owner) || call.owner.kind != typed::Kind::NullableNumeric ||
            call.id < 4 || call.id > 11)
            throw ParseError{4, 0, "invalid nullable equality owner"};
        const auto base = from.tables.get(43, token & 0xffffffu, 0);
        const auto member = 0x0a000000u | (base >> 1);
        MemberIdentity ref;
        if (!(base & 1u) || metadata::read_member_identity(from.pe, from.tables, member, ref) ||
            ref.type != "System.Nullable" || ref.name != "Equals" ||
            (ref.assembly != runtime_identity && ref.assembly != core_identity))
            throw ParseError{4, 0, "invalid nullable equality declaration"};
        const auto nullable_type = index_->catalog.resolve(ref.assembly, ref.type);
        const auto& core = *index_->modules.at(nullable_type.module);
        if (core.identity != core_identity || core.module_init ||
            (index_->private_scope && !index_->registered_framework.count(&core.image)))
            throw ParseError{4, 0, "invalid nullable equality scope"};
        const auto closed = metadata::close_method_hierarchy(from.pe, from.tables, token, core.pe, core.tables,
                                                             {}, {}, index_->catalog);
        if (closed.origin.token != token || closed.origin.mvid != source.image.mvid ||
            closed.target_mvid != core.image.mvid || closed.target_assembly != core.image.assembly_identity ||
            closed.referenced_module != nullable_type.module || closed.declaring_module != nullable_type.module ||
            closed.declaring_type != (0x02000000u | nullable_type.type_rid) ||
            !closed.declaring_arguments.empty() || closed.arguments.size() != 1 ||
            !closed.arguments_from_source || closed.arguments.front().kind != metadata::ElementType::ValueType ||
            closed.arguments.front().type_token != call.owner.token)
            throw ParseError{4, 0, "invalid nullable equality closure"};
        if (core.needs_init(core.image.methods.at((closed.method_token & 0xffffffu) - 1)))
            throw ParseError{5, 0, "unsupported nullable equality initializer"};
        const auto& view = core.view();
        const auto nullable_owner = find_core_type(view, "System", "Nullable`1");
        const auto comparer = find_core_type(view, "System.Collections.Generic", "EqualityComparer`1");
        typed::TimeComparerRequest getter_req{};
        getter_req.receiver = typed::local_comparer_type(call.owner.token, true);
        getter_req.enum_tag = static_cast<uint8_t>(call.id);
        getter_req.name = "get_Default";
        const auto getter_target = typed::time_comparer_target(view, getter_req, comparer, call.owner.token,
                                                               &from.view(), *index_);
        auto getter = std::make_shared<const typed::LinkedTimeDefault>(view, getter_req, getter_target, from.view());
        typed::TimeComparerRequest op_req = getter_req;
        op_req.name = "Equals";
        const auto op_target = typed::time_comparer_target(view, op_req, comparer, call.owner.token,
                                                           &from.view(), *index_);
        auto operation = std::make_shared<const typed::LinkedTimeDefault>(view, op_req, op_target, from.view());
        auto graph = std::make_unique<typed::LinkedNullable>(view, nullable_owner, closed.method_token, call,
                                                             comparer, std::move(getter), std::move(operation));
        return index_->nullable_calls.emplace(std::move(key), std::move(graph)).first->second.get();
    }
    const auto path = metadata::read_linked_generic_ref(from.pe, from.tables, token);
    if (!path.assembly_ref || path.type != "System.Nullable`1")
        throw ParseError{4, 0, "invalid nullable declaration"};
    const auto assembly = metadata::read_assembly_ref(from.pe, from.tables, path.assembly_ref);
    const auto target = index_->catalog.resolve(assembly, path.type);
    const auto& core = *index_->modules.at(target.module);
    if ((assembly != runtime_identity && assembly != core_identity) || core.identity != core_identity ||
        core.module_init || (index_->private_scope && !index_->registered_framework.count(&core.image)))
        throw ParseError{4, 0, "invalid nullable scope"};

    const auto arguments = [&](const std::vector<typed::Type>& slots) {
        std::vector<metadata::TypeNode> result;
        for (const auto type : slots) result.push_back(typed::generic_argument_node(source, type));
        return result;
    };
    const auto closed = metadata::close_instance_hierarchy(from.pe, from.tables, token, core.pe, core.tables,
        arguments(scope.declaring_arguments), arguments(scope.method_arguments), index_->catalog);
    const auto payload = typed::nullable_detail::payload(call.owner, call.id);
    if (closed.origin.token != token || closed.origin.mvid != source.image.mvid ||
        closed.target_mvid != core.image.mvid || closed.target_assembly != core.image.assembly_identity ||
        closed.referenced_module != target.module || closed.declaring_module != target.module ||
        closed.hierarchy.size() != 1 || closed.declaring_type != (0x02000000u | target.type_rid) ||
        closed.declaring_arguments.size() != 1 || !closed.arguments.empty() ||
        typed::generic_argument_type(source, closed.declaring_arguments.front()) != payload)
        throw ParseError{4, 0, "invalid nullable closure"};
    if (core.needs_init(core.image.methods.at((closed.method_token & 0xffffffu) - 1)))
        throw ParseError{5, 0, "unsupported nullable initializer"};
    auto graph = std::make_unique<typed::LinkedNullable>(core.view(), closed.declaring_type,
                                                         closed.method_token, call);
    return index_->nullable_calls.emplace(std::move(key), std::move(graph)).first->second.get();
}

#include "vm/typed/linked_kvp_bind.inc"
#include "vm/typed/linked_sorted_set_bind.inc"

bool ManagedCalls::has_sorted_set_collections() const noexcept {
    return std::any_of(images_.begin(), images_.end(), [](const Image* image) {
        return image->assembly_name == "System.Collections" ||
               image->assembly_identity == typed::sorted_set_bind::kCollectionsIdentity;
    });
}

const typed::LinkedSortedSetSite* ManagedCalls::sorted_set_site(const Image& caller, uint32_t token,
                                                                uint32_t constraint) const {
    if (!index_) return nullptr;
    const auto found = index_->sorted_set_sites.find({&caller, token, constraint});
    return found == index_->sorted_set_sites.end() ? nullptr : found->second.get();
}

const typed::LinkedSortedSetGraph* ManagedCalls::sorted_set_graph(uint8_t element) const {
    if (!index_) return nullptr;
    const size_t slot = element == 14u ? 1u : (element == 8u ? 0u : 2u);
    return slot < 2u ? index_->sorted_set_graphs[slot].get() : nullptr;
}

const typed::LinkedSortedSetSite* ManagedCalls::bind_sorted_set(const typed::Module& source,
                                                                uint32_t token,
                                                                uint32_t constraint) {
    if (const auto* cached = sorted_set_site(source.image, token, constraint)) return cached;
    typed::LinkedSortedSetSite site;
    bool legacy_ok = false;
    if (!typed::sorted_set_bind::match_caller_request(source, token, constraint, site, legacy_ok))
        return nullptr;
    // A string enumeration MemberRef can be shared by multiple producers.
    // Bind the common interface and dispatch on the receiver at execution.
    // Concrete SortedSet members still register the element-specific graph.
    if (site.rev_interface) return nullptr;
    // IEnumerable<string> alone does not identify a SortedSet receiver.
    if (site.rev_interface && !sorted_set_graph(14u)) return nullptr;
    const bool has_coll = has_sorted_set_collections();
    if (!has_coll && legacy_ok) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    const Module* coll = nullptr;
    const Module* core = nullptr;
    size_t coll_count = 0;
    size_t core_count = 0;
    for (const auto& mod : index_->modules) {
        if (mod->image.assembly_name == "System.Collections" ||
            mod->identity == typed::sorted_set_bind::kCollectionsIdentity) {
            coll = mod.get();
            ++coll_count;
        }
        if (mod->image.assembly_name == "System.Private.CoreLib" ||
            mod->identity == core_identity) {
            core = mod.get();
            ++core_count;
        }
    }
    if (coll_count != 1u || core_count != 1u || !coll || !core ||
        coll->identity != typed::sorted_set_bind::kCollectionsIdentity ||
        core->identity != core_identity || coll->module_init || core->module_init ||
        (index_->private_scope && (!index_->registered_framework.count(&coll->image) ||
                                   !index_->registered_framework.count(&core->image))))
        throw ParseError{5, 0, "invalid System.Collections or CoreLib for SortedSet"};
    const size_t slot = site.element == 14u ? 1u : 0u;
    if (!index_->sorted_set_graphs[slot]) {
        index_->sorted_set_graphs[slot] =
            typed::sorted_set_bind::build_graph(coll->view(), core->view(), site.element);
    }
    return index_->sorted_set_sites.emplace(
        Index::SortedSetSiteKey{&source.image, token, constraint},
        std::make_unique<typed::LinkedSortedSetSite>(std::move(site))).first->second.get();
}

const typed::LinkedArraySegment* ManagedCalls::array_segment(
    const Image& caller, uint32_t token, const typed::Function& scope, uint32_t constraint) const {
    if (!index_ || scope.origin || !scope.method) return nullptr;
    const auto row = scope.method->token & 0xffffffu;
    if (!row || row > caller.methods.size() || scope.method != &caller.methods[row - 1]) return nullptr;
    const auto found = index_->array_segment_calls.find({&caller, token, nullable_scope(scope, constraint)});
    return found == index_->array_segment_calls.end() ? nullptr : found->second.get();
}

const typed::LinkedArraySegment* ManagedCalls::bind_array_segment(
    const typed::Module& source, uint32_t token, const typed::Function& scope, uint32_t constraint) {
    const auto call = typed::LinkedArraySegment::candidate(source, token, scope, constraint);
    if (call.builtin != typed::Builtin::LinkedArraySegment) return nullptr;
    if (const auto* cached = array_segment(source.image, token, scope, constraint)) return cached;
    const auto has = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == name;
        });
    };
    const bool has_core = has("System.Private.CoreLib");
    const bool has_runtime = has("System.Runtime");
    if (!has_core || !has_runtime) {
        if (has_core || has_runtime) throw ParseError{5, 0, "incomplete array segment dependencies"};
        return nullptr;
    }
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);
    Index::ArraySite key{&source.image, token, nullable_scope(scope, constraint)};
    if (constraint) {
        MemberIdentity ref;
        if (metadata::read_member_identity(from.pe, from.tables, token, ref) || ref.type != "System.Object" ||
            (ref.assembly != runtime_identity && ref.assembly != core_identity))
            throw ParseError{4, 0, "invalid array segment object declaration"};
        const auto object = index_->catalog.resolve(ref.assembly, ref.type);
        const auto& core = *index_->modules.at(object.module);
        index_->require_runtime_provider(core, ref);
        const auto& view = core.view();
        const auto spec = metadata::read_type_spec(from.pe, from.tables, constraint,
            {static_cast<uint32_t>(scope.declaring_arguments.size()),
             static_cast<uint32_t>(scope.method_arguments.size())});
        uint32_t owner = 0;
        if (core.identity != core_identity || core.module_init ||
            (index_->private_scope && !index_->registered_framework.count(&core.image)) ||
            spec.type.children.empty() ||
            index_->runtime_definition(from.view(), spec.type.children.at(0).type_token, owner) != &view)
            throw ParseError{4, 0, "invalid array segment object scope"};
        const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(),
                                                             index_->catalog);
        const auto& declaration = typed::array_segment_detail::method_def(view, slot.method_token);
        const auto base = view.classes.at(owner).base;
        if (slot.member_token != token || slot.referenced_module != object.module ||
            slot.declaring_module != object.module || slot.target_mvid != core.image.mvid ||
            slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | object.type_rid) ||
            base >> 24 != 2 || view.classes.at(base).base != slot.declaring_type ||
            declaration.type != ref.type || declaration.name != ref.name || declaration.flags != 0x1c6 ||
            !declaration.il_size || declaration.calling_convention != 0x20)
            throw ParseError{4, 0, "invalid array segment object hierarchy"};
        const auto target = typed::array_segment_detail::find_override_slot(view, owner, ref.name, ref.signature);
        auto graph = std::make_unique<typed::LinkedArraySegment>(view, owner, target, call, slot.method_token);
        return index_->array_segment_calls.emplace(std::move(key), std::move(graph)).first->second.get();
    }
    const auto path = metadata::read_linked_generic_ref(from.pe, from.tables, token);
    if (!path.assembly_ref || path.type != "System.ArraySegment`1")
        throw ParseError{4, 0, "invalid array segment declaration"};
    const auto assembly = metadata::read_assembly_ref(from.pe, from.tables, path.assembly_ref);
    const auto target = index_->catalog.resolve(assembly, path.type);
    const auto& core = *index_->modules.at(target.module);
    if (assembly != runtime_identity && assembly != core_identity)
        throw ParseError{4, 0, "invalid array segment scope"};
    MemberIdentity provider;
    provider.assembly = assembly;
    index_->require_runtime_provider(core, provider);

    const auto arguments = [&](const std::vector<typed::Type>& slots) {
        std::vector<metadata::TypeNode> result;
        for (const auto type : slots) result.push_back(typed::generic_argument_node(source, type));
        return result;
    };
    const auto decl_args = arguments(scope.declaring_arguments);
    const auto meth_args = arguments(scope.method_arguments);
    const auto closed = call.signature.instance
        ? metadata::close_instance_hierarchy(from.pe, from.tables, token, core.pe, core.tables,
                                             decl_args, meth_args, index_->catalog)
        : metadata::close_method_hierarchy(from.pe, from.tables, token, core.pe, core.tables,
                                           decl_args, meth_args, index_->catalog);
    const auto expected_elem = typed::array_segment_detail::metadata_element(
        typed::array_segment_detail::element_of(call.owner));
    if (closed.origin.token != token || closed.origin.mvid != source.image.mvid ||
        closed.target_mvid != core.image.mvid || closed.target_assembly != core.image.assembly_identity ||
        closed.referenced_module != target.module || closed.declaring_module != target.module ||
        closed.hierarchy.size() != 1 || closed.declaring_type != (0x02000000u | target.type_rid) ||
        closed.declaring_arguments.size() != 1 || !closed.arguments.empty() ||
        closed.declaring_arguments.front().kind != expected_elem)
        throw ParseError{4, 0, "invalid array segment closure"};
    auto graph = std::make_unique<typed::LinkedArraySegment>(core.view(), closed.declaring_type,
                                                             closed.method_token, call);
    return index_->array_segment_calls.emplace(std::move(key), std::move(graph)).first->second.get();
}

const typed::LinkedLazy* ManagedCalls::lazy(const Image& caller, uint32_t token) const {
    if (!index_) return nullptr;
    const auto found = index_->lazy_calls.find({&caller, token});
    return found == index_->lazy_calls.end() ? nullptr : found->second.get();
}

const typed::LinkedLazy* ManagedCalls::lazy_tostring(const Image& caller, uint32_t payload_token) const {
    if (!index_) return nullptr;
    const auto found = index_->lazy_tostring_calls.find({&caller, payload_token});
    return found == index_->lazy_tostring_calls.end() ? nullptr : found->second.get();
}

const typed::LinkedLazy* ManagedCalls::bind_lazy(const typed::Module& source, uint32_t token) {
    const auto call = typed::LinkedLazy::candidate(source, token);
    if (call.builtin != typed::Builtin::LinkedLazy) return nullptr;
    if (const auto* cached = lazy(source.image, token)) return cached;
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
        return image->assembly_name == "System.Private.CoreLib";
    })) throw ParseError{5, 0, "missing System.Private.CoreLib for System.Lazy<T>"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);
    const auto path = metadata::read_linked_generic_ref(from.pe, from.tables, token);
    const bool meta = typed::lazy_is_metadata(call.owner.token);
    const std::string_view expected_type = meta ? "System.Lazy`2" : "System.Lazy`1";
    if (!path.assembly_ref || path.type != expected_type)
        throw ParseError{4, 0, "invalid lazy declaration"};
    const auto assembly = metadata::read_assembly_ref(from.pe, from.tables, path.assembly_ref);
    const auto target = index_->catalog.resolve(assembly, path.type);
    const auto& core = *index_->modules.at(target.module);
    if ((assembly != runtime_identity && assembly != core_identity) || core.identity != core_identity ||
        core.module_init || (index_->private_scope && !index_->registered_framework.count(&core.image)))
        throw ParseError{4, 0, "invalid lazy CoreLib scope"};

    const auto& view = core.view();
    const uint32_t lazy1 = typed::lazy_detail::find_core_type(view, "System", "Lazy`1");
    const uint32_t lazy2 = meta ? typed::lazy_detail::find_core_type(view, "System", "Lazy`2") : 0u;
    const uint32_t helper = typed::lazy_detail::find_core_type(view, "System", "LazyHelper");
    const uint32_t resolved_owner = 0x02000000u | target.type_rid;
    if (!lazy1 || !helper || (meta && !lazy2) || resolved_owner != (meta ? lazy2 : lazy1))
        throw ParseError{4, 0, "invalid lazy CoreLib type definition"};

    const auto closed = metadata::close_instance_hierarchy(from.pe, from.tables, token, core.pe, core.tables,
        {}, {}, index_->catalog);
    if (closed.origin.token != token || closed.origin.mvid != source.image.mvid ||
        closed.target_mvid != core.image.mvid || closed.target_assembly != core.image.assembly_identity ||
        closed.referenced_module != target.module || closed.declaring_module != target.module ||
        closed.hierarchy.size() != 1 || closed.declaring_type != resolved_owner ||
        closed.declaring_arguments.size() != (meta ? 2u : 1u) || !closed.arguments.empty())
        throw ParseError{4, 0, "invalid lazy closure"};
    if (core.needs_init(core.image.methods.at((closed.method_token & 0xffffffu) - 1u)))
        throw ParseError{5, 0, "unsupported lazy initializer"};
    auto graph = std::make_unique<typed::LinkedLazy>(view, lazy1, lazy2, helper,
                                                     closed.method_token, call, source);
    return index_->lazy_calls.emplace(std::make_pair(&source.image, token), std::move(graph)).first->second.get();
}

const typed::LinkedLazy* ManagedCalls::bind_lazy_tostring(
    const typed::Module& source, typed::Type lazy_type, uint32_t object_tostring_member) {
    const auto call = typed::LinkedLazy::tostring_candidate(source, lazy_type, object_tostring_member);
    if (call.builtin != typed::Builtin::LinkedLazy) return nullptr;
    if (const auto* cached = lazy_tostring(source.image, lazy_type.token)) return cached;
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
        return image->assembly_name == "System.Private.CoreLib";
    })) throw ParseError{5, 0, "missing System.Private.CoreLib for System.Lazy<T>.ToString"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto target = index_->catalog.resolve(core_identity, "System.Lazy`1");
    const auto& core = *index_->modules.at(target.module);
    if (core.identity != core_identity || core.module_init ||
        (index_->private_scope && !index_->registered_framework.count(&core.image)))
        throw ParseError{4, 0, "invalid lazy ToString CoreLib scope"};
    const auto& view = core.view();
    const uint32_t lazy1 = 0x02000000u | target.type_rid;
    const uint32_t lazy2 = typed::lazy_is_metadata(lazy_type.token)
        ? typed::lazy_detail::find_core_type(view, "System", "Lazy`2") : 0u;
    const uint32_t helper = typed::lazy_detail::find_core_type(view, "System", "LazyHelper");
    const uint32_t tostring_tok = typed::lazy_detail::find_core_method(view, lazy1, "ToString", {0x20, 0, 0x0e});
    auto graph = std::make_unique<typed::LinkedLazy>(view, lazy1, lazy2, helper,
                                                     tostring_tok, call, source);
    return index_->lazy_tostring_calls.emplace(std::make_pair(&source.image, lazy_type.token),
                                               std::move(graph)).first->second.get();
}

const typed::LinkedValueAwaiter* ManagedCalls::value_awaiter(const Image& caller, uint32_t token) const {
    if (!index_) return nullptr;
    const auto found = index_->value_awaiters.find({&caller, token});
    return found == index_->value_awaiters.end() ? nullptr : found->second.get();
}

const typed::LinkedValueAwaiter* ManagedCalls::bind_value_awaiter(
        const typed::Module& source, uint32_t token, const typed::Call& call) {
    if (!typed::LinkedValueAwaiter::candidate(call) || token >> 24 != 10 || token != call.method)
        return nullptr;
    if (const auto* cached = value_awaiter(source.image, token)) return cached;
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
            return image->assembly_name == "System.Private.CoreLib";
        })) return nullptr;

    // A literal scalar TypeSpec and its MemberRef fully determine this
    // closure. Caller variables are never accepted by the scalar binder.
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);
    if (!typed::LinkedValueAwaiter::scalar(call.owner)) {
        MemberIdentity ref;
        const auto* owner = call.owner.kind == typed::Kind::TaskValue
            ? "System.Threading.Tasks.Task" : "System.Threading.Tasks.ValueTask";
        if (metadata::read_member_identity(from.pe, from.tables, token, ref) ||
            (ref.assembly != runtime_identity && ref.assembly != core_identity) || ref.type != owner)
            throw ParseError{4, 0, "invalid task completion reference"};
        const auto target = index_->catalog.resolve(ref.assembly, ref.type);
        const auto& core = *index_->modules.at(target.module);
        const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(),
                                                             index_->catalog);
        if (core.identity != core_identity || core.module_init ||
            (index_->private_scope && !index_->registered_framework.count(&core.image)) ||
            slot.referenced_module != target.module || slot.declaring_module != target.module ||
            slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
            slot.target_mvid != core.image.mvid || !slot.declaring_arguments.empty() || !slot.base_arguments.empty())
            throw ParseError{4, 0, "invalid task completion scope"};
        const auto& method = core.image.methods.at((slot.method_token & 0xffffffu) - 1);
        if (core.needs_init(method) || method.type != ref.type || method.name != ref.name)
            throw ParseError{5, 0, "unsupported task completion declaration"};
        auto graph = std::make_unique<typed::LinkedValueAwaiter>(core.view(), slot.method_token,
                                                               slot.declaring_type, 0, call);
        return index_->value_awaiters.emplace(std::make_pair(&source.image, token), std::move(graph)).first->second.get();
    }
    const auto path = metadata::read_linked_generic_ref(from.pe, from.tables, token);
    const bool from_awaiter = call.owner.kind == typed::Kind::TaskAwaiter;
    const auto* value_name = "System.Threading.Tasks.ValueTask`1";
    const auto* awaiter_name = "System.Runtime.CompilerServices.ValueTaskAwaiter`1";
    if (!path.assembly_ref || path.type != (from_awaiter ? awaiter_name : value_name))
        throw ParseError{4, 0, "invalid value awaiter declaration"};
    const auto assembly = metadata::read_assembly_ref(from.pe, from.tables, path.assembly_ref);
    const auto target = index_->catalog.resolve(assembly, path.type);
    const auto peer = index_->catalog.resolve(assembly, from_awaiter ? value_name : awaiter_name);
    const auto& core = *index_->modules.at(target.module);
    if ((assembly != runtime_identity && assembly != core_identity) || target.module != peer.module ||
        core.identity != core_identity || core.module_init ||
        (index_->private_scope && !index_->registered_framework.count(&core.image)))
        throw ParseError{4, 0, "invalid value awaiter scope"};
    const auto closed = metadata::close_instance_hierarchy(from.pe, from.tables, token, core.pe, core.tables,
                                                            {}, {}, index_->catalog);
    const auto* family = typed::LinkedValueAwaiter::scalar(call.owner);
    if (!family || closed.origin.token != token || closed.origin.mvid != source.image.mvid ||
        closed.target_mvid != core.image.mvid || closed.target_assembly != core.image.assembly_identity ||
        closed.referenced_module != target.module || closed.declaring_module != target.module ||
        closed.hierarchy.size() != 1 || closed.declaring_type != (0x02000000u | target.type_rid) ||
        closed_tags(closed.declaring_arguments) != Tags{family->element} || !closed.arguments.empty())
        throw ParseError{4, 0, "invalid value awaiter closure"};
    if (core.needs_init(core.image.methods.at((closed.method_token & 0xffffffu) - 1)))
        throw ParseError{5, 0, "unsupported value task initializer"};
    const auto other_type = 0x02000000u | peer.type_rid;
    auto graph = std::make_unique<typed::LinkedValueAwaiter>(core.view(), closed.method_token,
        from_awaiter ? other_type : closed.declaring_type, from_awaiter ? closed.declaring_type : other_type, call);
    return index_->value_awaiters.emplace(std::make_pair(&source.image, token), std::move(graph)).first->second.get();
}

const typed::LinkedArrayEmpty* ManagedCalls::array_empty(const Image& caller, uint32_t token,
                                                         const typed::Function* scope) const {
    if (!index_) return nullptr;
    if (scope) {
        const auto row = scope->method ? scope->method->token & 0xffffffu : 0;
        if (scope->origin || !row || row > caller.methods.size() || &caller.methods[row - 1] != scope->method)
            return nullptr;
    }
    const auto found = index_->array_factories.find(
        {&caller, token, scope ? caller_scope(*scope, 0) : std::vector<uint64_t>{}});
    return found == index_->array_factories.end() ? nullptr : found->second.get();
}

const typed::LinkedArrayEmpty* ManagedCalls::bind_array_empty(const typed::Module& source, uint32_t token,
                                                             const typed::Function* scope) {
    if (const auto* known = array_empty(source.image, token, scope)) return known;
    const auto rid = token & 0xffffffu;
    if (token >> 24 != 43 || !rid || rid > source.tables.count(43)) return nullptr;
    const auto base = source.tables.get(43, rid, 0);
    if (!(base & 1u) || !(base >> 1) || (base >> 1) > source.tables.count(10) ||
        source.tables.string(source.tables.get(10, base >> 1, 1)) != "Empty") return nullptr;
    const auto member = 0x0a000000u | (base >> 1);
    MemberIdentity ref;
    constexpr std::string_view facade =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (metadata::read_member_identity(source.pe, source.tables, member, ref) ||
        (ref.assembly != facade && ref.assembly != core_identity) || ref.type != "System.Array") return nullptr;
    if (scope && scope->origin) throw ParseError{3, 0, "foreign array caller"};
    // Keep the literal fast rejection for unsupported non-generic sites.
    if (!scope) {
        typed::Shape spec(source, source.tables.blob(source.tables.get(43, rid, 1)));
        bool supported = false;
        for (const auto& item : typed::LinkedArrayEmpty::forms)
            if (spec.end({0x0a, 1, item.tag()})) supported = true;
        if (!supported && !spec.take({0x0a, 1, 0x12}) && !spec.take({0x0a, 1, 0x15, 0x12})) return nullptr;
    }
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
            return image->assembly_name == "System.Private.CoreLib";
        })) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);
    const auto type = index_->catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index_->modules.at(type.module);
    if (core.identity != core_identity || core.module_init ||
        (index_->private_scope && !index_->registered_framework.count(&core.image)))
        throw ParseError{5, 0, "invalid array factory module"};
    // The same MethodSpec can name !n or !!n in different callers. Validate
    // both sets of arguments, including the constraints on unused slots.
    const auto close_factory = [&] {
        if (scope) return typed::linked_method_spec(source, *scope, token, index_->catalog);
        typed::Shape spec(source, source.tables.blob(source.tables.get(43, rid, 1)));
        uint32_t element = 0;
        if (!spec.take({0x0a, 1, 0x12}) || !spec.type_ref(element) || !spec.end() ||
            !typed::web_encoder::unicode_range(source, element))
            return metadata::close_method_hierarchy(from.pe, from.tables, token, core.pe,
                                                    core.tables, {}, {}, index_->catalog);

        // The shipped 10.0.14 Web implementation references System.Runtime 9
        // for UnicodeRange's Object base. Bind that one framework edge through
        // the authenticated 10.0.14 facade, without changing caller resolution.
        const auto web = index_->catalog.bind(typed::unicode_range_identity);
        const auto& provider = *index_->modules.at(web);
        if ((index_->private_scope && !index_->registered_framework.count(&provider.image)) ||
            provider.module_init ||
            !Index::pinned(provider.image, "319eb068c30ae985653a31911086141f5ba26b99e0ce7ff083f455ad42d4c584",
                           "70c0ea099b1d7cf803fd3fc2c2256747c9a446ca975b11ae45cb1f43beb72e3a"))
            throw ParseError{4, 0, "unverified web array provider"};
        auto runtime_ref = ref;
        runtime_ref.assembly = runtime_identity;
        index_->require_runtime_provider(core, runtime_ref);
        struct Scope {
            const Index& index;
            size_t web;
            size_t core;
            static const metadata::MethodSignatureReader& reader(void* user, size_t module) {
                return static_cast<const Scope*>(user)->index.modules.at(module)->signatures();
            }
            static std::optional<metadata::ResolvedType> resolve(void* user, size_t module, uint32_t row,
                                                                  std::string_view name) {
                const auto& context = *static_cast<const Scope*>(user);
                const auto& catalog = context.index.catalog;
                if (module == context.web && row && name == "System.Object") {
                    const auto& source = *context.index.modules.at(module);
                    constexpr std::string_view previous =
                        "System.Runtime, Version=9.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
                    if (metadata::read_assembly_ref(source.pe, source.tables, row) != previous)
                        throw ParseError{4, 0, "invalid web array base scope"};
                    const auto base = catalog.resolve(runtime_identity, name);
                    if (base.module != context.core) throw ParseError{4, 0, "invalid web array base"};
                    return base;
                }
                return catalog.resolve_scope(module, row, name);
            }
        } context{*index_, web, type.module};
        const metadata::MethodHierarchyResolver hierarchy{
            &context, from.index, type.module, Scope::reader, Scope::resolve};
        return metadata::close_method_hierarchy(token, {}, {}, hierarchy);
    };
    const auto closed = close_factory();
    if (closed.origin.token != token || closed.origin.mvid != source.image.mvid ||
        closed.target_mvid != core.image.mvid || closed.target_assembly != core.image.assembly_identity ||
        closed.referenced_module != type.module || closed.declaring_module != type.module ||
        closed.declaring_type != (0x02000000u | type.type_rid) || !closed.declaring_arguments.empty() ||
        closed.arguments.size() != 1)
        throw ParseError{5, 0, "invalid closed array factory"};
    const auto& argument = closed.arguments.front();
    typed::Type vector{}, projection{};
    const Image* element_image = nullptr;
    std::vector<uint32_t> views;
    uint32_t definition = 0;
    if (closed.arguments_from_source) {
        // The verification token belongs to the caller. The static slot
        // belongs to the actual definition, even through a forwarding DLL.
        const auto element_ref = argument.type_token;
        if (typed::imported_argument(argument)) {
            projection = typed::web_encoder::unicode_range(source, element_ref)
                ? typed::Type{typed::Kind::UnicodeRangeArray}
                : typed::dynamic_array(typed::dynamic_type(source, element_ref));
        }
        if (projection != typed::Type{}) {
            // These framework classes already have typed array carriers. They are
            // not ordinary imported objects, but still require a loaded definition.
            const auto row = element_ref & 0xffffffu;
            const auto& tables = source.tables;
            const auto assembly = metadata::read_assembly_ref(source.pe, tables, tables.get(1, row, 0) >> 2);
            const auto name = std::string(tables.string(tables.get(1, row, 2))) + "." +
                              std::string(tables.string(tables.get(1, row, 1)));
            const auto selected = index_->catalog.resolve(assembly, name);
            const auto& elements = *index_->modules.at(selected.module);
            const auto flags = elements.tables.get(2, selected.type_rid, 0);
            if (elements.identity != assembly || elements.module_init || (flags & 0x27u) != 1 ||
                (index_->private_scope && !index_->registered_framework.count(&elements.image)))
                throw ParseError{5, argument.file_offset, "invalid framework array element"};
            element_image = &elements.image;
            definition = 0x02000000u | selected.type_rid;
            vector = typed::imported_vector(element_ref);
        } else if (typed::imported_argument(argument)) {
            const auto* target = typed::ImportedClosure::array_element(source, argument.type_token);
            const auto* elements = typed::ImportedClosure::array_elements(source);
            if (!target || !elements)
                throw ParseError{5, argument.file_offset, "array element requires a resolved import"};
            if (!contains_image(target->module->image)) throw ParseError{3, argument.file_offset, "foreign array import"};
            element_image = &target->module->image;
            definition = target->definition;
            vector = typed::imported_vector(target->canonical);
            // Persist only caller-visible vector identities. The import
            // overlay itself is discarded at the end of planning.
            for (const auto& item : *elements) {
                if (item.first != item.second.canonical || item.first == target->canonical ||
                    item.second.module != target->module) continue;
                if (typed::vector_assignable(*target->module, item.second.definition, target->definition))
                    views.push_back(typed::imported_vector(item.first).token);
            }
        } else {
            const auto element = typed::generic_argument_type(source, argument);
            if (element.kind != typed::Kind::Object || !element.token) return nullptr;
            if (typed::closed_identity(element.token)) {
                vector = typed::closed_reference_vector(source, {typed::Kind::TypeHandle, element.token});
            } else if (element.token >> 24 == 2) {
                vector = typed::local_reference_vector(source.classes, element.token);
                element_image = &source.image;
                definition = element.token;
            }
        }
        if (!typed::typed_reference_vector(vector)) return nullptr;
    } else {
        for (const auto& item : typed::LinkedArrayEmpty::forms)
            if (argument.kind == item.argument) vector = {item.vector};
        if (!typed::LinkedArrayEmpty::supported(vector) || argument.type_token || !argument.children.empty())
            return nullptr;
    }
    if (core.needs_init(core.image.methods.at((closed.method_token & 0xffffffu) - 1)))
        throw ParseError{5, 0, "unsupported array declaration initializer"};
    auto graph = std::make_unique<typed::LinkedArrayEmpty>(
        core.view(), closed.method_token, closed.declaring_type, vector.kind, vector.token, element_image,
        definition, std::move(views), projection);
    Index::ArraySite key{&source.image, token, scope ? caller_scope(*scope, 0) : std::vector<uint64_t>{}};
    return index_->array_factories.emplace(std::move(key), std::move(graph)).first->second.get();
}

const typed::MethodInvocation* ManagedCalls::invocation(const Image& caller, uint32_t token) const {
    if (!index_) return nullptr;
    const auto found = index_->invocation_sites.find({&caller, token});
    return found == index_->invocation_sites.end() ? nullptr : found->second.get();
}

const typed::MethodInvocation* ManagedCalls::bind_invocation(const typed::Module& caller, uint32_t token) {
    if (const auto* cached = invocation(caller.image, token)) return cached;
    MemberIdentity ref;
    constexpr std::string_view facade =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (metadata::read_member_identity(caller.pe, caller.tables, token, ref) ||
        (ref.assembly != facade && ref.assembly != core_identity) ||
        ref.type != "System.Reflection.MethodBase" || ref.name != "Invoke") return nullptr;
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
            return image->assembly_name == "System.Private.CoreLib";
        })) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&caller.image);
    const auto target = index_->catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index_->modules.at(target.module);
    if (core.identity != core_identity) throw ParseError{4, 0, "invalid reflection assembly"};
    const auto resolved = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index_->catalog);
    if (resolved.referenced_module != target.module || resolved.declaring_module != target.module ||
        resolved.hierarchy.size() != 1 || resolved.declaring_type != (0x02000000u | target.type_rid) ||
        resolved.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid reflected invocation declaration"};
    auto body = std::make_unique<typed::MethodInvocation>(core.view(), resolved.method_token);
    const auto key = std::make_pair(&caller.image, token);
    return index_->invocation_sites.emplace(key, std::move(body)).first->second.get();
}

void ManagedCalls::append_framework(std::vector<const Image*>& scope) const {
    // Admit framework definitions already selected by this host. A private
    // resolution never sees its caller's registered application assemblies.
    for (const auto* image : images_) {
        if (image->assembly_name != "System.Runtime" && image->assembly_name != "System.Private.CoreLib") continue;
        const auto identity = [&] {
            if (index_) return index_->by_image.at(image)->identity;
            const metadata::PeView pe(image->bytes);
            return metadata::token_identity(pe, metadata::Tables(pe));
        }();
        if (identity == core_identity || identity == runtime_identity) scope.push_back(image);
    }
}

void ManagedCalls::restrict_to_private_scope(const Method* vector_entry, const ManagedCalls* registry,
                                             std::shared_ptr<typed::PrivateReferences> references) {
    if (!index_) index_ = std::make_unique<Index>(images_);
    index_->private_scope = true;
    index_->private_references = std::move(references);
    // A collectible image with a colliding name may not become the owner
    // of a static field that survives its unload.
    index_->registered_framework.clear();
    if (registry) {
        for (const auto* image : images_)
            if (registry->contains_image(*image)) index_->registered_framework.insert(image);
    }
    index_->vector_entry = vector_entry;
}

bool ManagedCalls::private_array_entry(const Method& candidate) const {
    return index_ && index_->private_scope && index_->vector_entry == &candidate;
}

const typed::Module* ManagedCalls::static_interface(const typed::Module& caller, uint32_t token,
                                                    uint32_t& definition, const metadata::AssemblyCatalog*& catalog,
                                                    bool numeric) {
    catalog = nullptr;
    if (const auto* application = instance_class(caller, token, definition)) {
        catalog = &index_->catalog;
        return application;
    }
    if (!numeric) return nullptr;
    const auto& tables = caller.tables;
    const auto rid = token & 0xffffffu;
    if (token >> 24 != 1 || !rid || rid > tables.count(1)) return nullptr;
    const auto scope = tables.get(1, rid, 0);
    if ((scope & 3u) != 2 || !(scope >> 2) || tables.string(tables.get(1, rid, 2)) != "System.Numerics")
        return nullptr;
    const auto name = tables.string(tables.get(1, rid, 1));
    const auto arity = metadata::numeric_interface_arity(name);
    if (!arity) return nullptr;
    const auto identity = metadata::read_assembly_ref(caller.pe, tables, scope >> 2);
    if (identity != runtime_identity && identity != core_identity) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& source = *index_->by_image.at(&caller.image);
    const auto selected = index_->catalog.resolve(source.index, scope >> 2, "System.Numerics." + std::string(name));
    const auto& target = *index_->modules.at(selected.module);
    const auto row = selected.type_rid;
    const auto owner = 0x02000000u | row;
    if (target.identity != core_identity || target.module_init || &target.image == &caller.image ||
        (target.tables.get(2, row, 0) & 7u) != 1 ||
        target.tables.string(target.tables.get(2, row, 2)) != "System.Numerics" ||
        target.tables.string(target.tables.get(2, row, 1)) != name ||
        target.signatures().type_arity(owner) != arity || !target.view().classes.at(owner).is_interface)
        throw ParseError{3, tables.offset(1, rid, 0), "dispatch: invalid numeric interface definition"};
    definition = owner;
    catalog = &index_->catalog;
    return &target.view();
}

ir::Program ManagedCalls::select(const Image& source, uint32_t token, const MemberIdentity& ref) {
    if (!scalar(ref)) return {};
    const auto name = std::string_view(ref.assembly).substr(0, ref.assembly.find(','));
    if (std::none_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == name;
        })) {
        // Only a verified scalar MemberRef to an absent application
        // assembly is a loader miss. Unsupported framework IL, malformed
        // metadata and failures in present assemblies keep their status.
        if (index_ && index_->private_scope && index_->by_image.count(&source) &&
            ref.assembly.find(", PublicKeyToken=null, Flags=0") != std::string::npos &&
            !index_->catalog.has_simple_name(name)) {
            if (index_->private_references) index_->private_references->miss(ref.assembly);
            throw ParseError{6, 0, "System.IO.FileNotFoundException"};
        }
        return {};
    }
    if (!index_) index_ = std::make_unique<Index>(images_);
    return index_->scalar_graph(source, token, ref);
}

ir::Program ManagedCalls::Index::scalar_graph(const Image& source, uint32_t token, const MemberIdentity& ref) {
    return scalar_graph(resolve(source, token, ref), &ref);
}

ir::Program ManagedCalls::Index::scalar_graph(const typed::LinkedTarget& selected, const MemberIdentity* ref) {
    const auto* image = selected.image;
    const auto* method = selected.method;
    // Inherited and constructed edges must carry their original MemberRef
    // through the typed graph rather than the direct-owner scalar adapter.
    if (!selected.arguments.empty() || selected.inherited) return {};
    if (!method->supported || !method->il_size) return {};

    ir::Linker linker;
    linker.user = this;
    linker.resolve = Index::strict;
    linker.max_functions = 128;
    ir::Program graph;
    try {
        graph = ir::compile_linked(*image, *method, linker);
    } catch (const ir::Error& e) {
        if (e.status == 5) return {}; // Unsupported IL, before any execution.
        throw;
    } catch (const ParseError& e) {
        // A nested MemberRef may need the typed binder to validate its
        // inherited declaration. The graph is still a read-only probe.
        if (ref && (e.status == 4 || e.status == 5) && typed::linked_candidate(*ref)) return {};
        throw;
    }
    for (const auto& fn : graph.functions) {
        const auto& module = *by_image.at(fn.image);
        if (module.needs_init(*fn.method)) {
            throw ParseError{4, 0, "external initializer requires typed execution"};
        }
        if (bcl::net10::requires_vm_layout(module.identity, *fn.method) || !stateless(graph, fn)) return {};
    }
    return graph;
}

ManagedBody::ManagedBody(const ManagedCalls* owner, const Image& source, uint32_t member, ir::Program graph)
    : owner_(owner), source_(&source), member_(member), program_(std::move(graph)) {}

std::shared_ptr<const ManagedBody> ManagedCalls::bind(const Image& source, const metadata::PeView& pe,
                                                       const metadata::Tables& tables, uint32_t token) {
    MemberIdentity ref;
    if (&pe.bytes() != &source.bytes) throw ParseError{3, 0, "foreign MemberRef source"};
    const auto status = metadata::read_linked_member_identity(pe, tables, token, ref);
    if (status == 3 || status == 7) throw ParseError{status, 0, "invalid managed MemberRef"};
    if (status) return {};
    auto graph = select(source, token, ref);
    if (graph.functions.empty()) return {};
    return std::shared_ptr<const ManagedBody>(new ManagedBody(this, source, token, std::move(graph)));
}

#include "vm/typed/list_span_bind.inc"
#include "vm/typed/list_cursor_bind.inc"

namespace {
bool loaded_order_reference(const typed::Module& source, uint32_t member, const std::vector<const Image*>& images) {
    const auto path = metadata::read_linked_generic_ref(source.pe, source.tables, member);
    const auto assembly = metadata::read_assembly_ref(source.pe, source.tables, path.assembly_ref);
    const auto name = std::string_view(assembly).substr(0, assembly.find(','));
    return std::any_of(images.begin(), images.end(), [&](const Image* image) {
        return image->assembly_name == name;
    });
}
}  // namespace

bool ManagedBody::matches_order(const ManagedCalls* owner, const Image& source, uint32_t member,
                                const typed::Function& caller, uint32_t constraint) const {
    return owner == owner_ && &source == source_ && member == member_ && caller.method && constraint &&
           scope_ == caller_scope(caller, constraint);
}

std::shared_ptr<const ManagedBody> ManagedCalls::bind_order(const typed::Module& source, uint32_t member,
                                                           uint32_t constraint, const typed::Function& caller) {
    // Reconstruct the open self variable and its exact CLI type. A stack I4
    // value alone cannot distinguish Int32 from an unsigned or narrow slot.
    typed::Call order;
    if (!typed::generic_number::bind(source, member, constraint, caller.method_arguments, order) ||
        !typed::generic_number::integer_order_call(order)) return {};
    if (!loaded_order_reference(source, member, images_)) return {};
    // linked_method_spec validates every caller slot, even one not used by
    // this operation. Leave non-scalar callers on their previous adapter.
    const auto project = [&](const std::vector<typed::Type>& arguments, Tags& tags) {
        for (const auto type : arguments) {
            const auto node = typed::generic_argument_node(source, type);
            if (!scalar_node(node)) return false;
            tags.push_back(static_cast<uint8_t>(node.kind));
        }
        return true;
    };
    typed::LinkedArguments scope;
    if (!project(caller.declaring_arguments, scope.declaring) ||
        !project(caller.method_arguments, scope.method)) return {};

    if (!index_) index_ = std::make_unique<Index>(images_);
    if (!caller.method || !index_->by_image.count(&source.image))
        throw ParseError{3, 0, "invalid constrained caller"};
    const auto slot = typed::linked_method_spec(source, *caller.method, member, scope, index_->catalog);
    const auto& core = *index_->modules.at(slot.declaring_module);
    if (core.identity != core_identity || closed_tags(slot.declaring_arguments) != Tags{8} ||
        !slot.arguments.empty()) throw ParseError{5, 0, "invalid integer order slot"};
    const auto target = typed::static_interface_target(core.view(), slot, metadata::ElementType::I4);
    auto graph = index_->scalar_graph(target, nullptr);
    if (graph.functions.empty() || target.method->parameter_count != order.signature.parameters.size())
        throw ParseError{5, 0, "unsupported integer order implementation"};
    std::shared_ptr<ManagedBody> body(new ManagedBody(this, source.image, member, std::move(graph)));
    body->scope_ = caller_scope(caller, constraint);
    return body;
}

// These Environment accessors have no managed body. A linked caller must
// bind the exact InternalCall, including the forwarding assembly if used.
bool ManagedCalls::bind_environment_service(const typed::Module& source, uint32_t member, typed::Call& call) {
    MemberIdentity ref;
    if (member >> 24 != 10 || !contains_image(source.image) ||
        metadata::read_member_identity(source.pe, source.tables, member, ref) ||
        (ref.assembly != runtime_identity && ref.assembly != core_identity) ||
        ref.type != "System.Environment" ||
        (ref.name != "get_ExitCode" && ref.name != "set_ExitCode" &&
         ref.name != "get_CurrentManagedThreadId")) return false;
    const bool thread = ref.name == "get_CurrentManagedThreadId";
    // Standalone plans predate framework loading. Once either platform
    // image is supplied, a missing or invalid partner is a binding error.
    if (thread && std::none_of(images_.begin(), images_.end(), [](const Image* image) {
            return image->assembly_name == "System.Runtime" || image->assembly_name == "System.Private.CoreLib";
        })) return false;
    const bool write = ref.name == "set_ExitCode";
    if (ref.signature != (write ? Tags{0, 1, 1, 8} : Tags{0, 0, 8}))
        throw ParseError{4, 0, "invalid Environment service signature"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto key = std::make_pair(&source.image, member);
    auto found = index.environment_sites.find(key);
    if (found == index.environment_sites.end()) {
        const auto target = index.resolve(source.image, member, ref);
        const auto& core = *index.by_image.at(target.image);
        const auto& method = *target.method;
        if (target.inherited || !target.arguments.empty() || target.image == &source.image ||
            core.needs_init(method) || method.type != ref.type || method.name != ref.name || method.flags != 0x0896 ||
            method.impl_flags != 0x1000 || method.calling_convention || method.parameter_count != (write ? 1u : 0u) ||
            method.rva || method.il_size || method.body_size || method.local_signature || method.has_sections)
            throw ParseError{4, 0, "invalid Environment service implementation"};
        index.require_runtime_provider(core, ref);
        found = index.environment_sites.emplace(key, target.method).first;
    }
    typed::Signature signature;
    if (write) signature.parameters.push_back({typed::Kind::I32});
    else signature.result = {typed::Kind::I32};
    const auto service = thread ? typed::Builtin::LinkedCurrentManagedThreadId : typed::Builtin::LinkedExitCode;
    call = {std::move(signature), {}, member, service, found->second->token};
    return true;
}

bool ManagedCalls::matches_environment_service(const Image& source, uint32_t member, const typed::Call& call) const {
    if (!index_ || call.method != member || call.specialization ||
        call.owner != typed::Type{} || call.signature.instance) return false;
    const auto found = index_->environment_sites.find({&source, member});
    if (found == index_->environment_sites.end() || call.id != found->second->token) return false;
    const auto& sig = call.signature;
    constexpr typed::Type integer{typed::Kind::I32};
    if (found->second->name == "get_CurrentManagedThreadId")
        return call.builtin == typed::Builtin::LinkedCurrentManagedThreadId &&
               sig.parameters.empty() && sig.result == integer;
    if (call.builtin != typed::Builtin::LinkedExitCode) return false;
    if (found->second->name == "get_ExitCode")
        return sig.parameters.empty() && sig.result == integer;
    return sig.result == typed::Type{} && sig.parameters.size() == 1 && sig.parameters.front() == integer;
}

// These JitInfo and Marshal queries have no managed body. A linked caller must
// bind the exact InternalCall, including the forwarding assembly if used.
bool ManagedCalls::bind_runtime_service(const typed::Module& source, uint32_t member, typed::Call& call) {
    MemberIdentity ref;
    if (member >> 24 != 10 || !contains_image(source.image) ||
        metadata::read_member_identity(source.pe, source.tables, member, ref)) return false;
    const bool jit = (ref.assembly == runtime_identity || ref.assembly == core_identity) &&
        ref.type == "System.Runtime.JitInfo" &&
        (ref.name == "GetCompiledILBytes" || ref.name == "GetCompiledMethodCount");
    const bool marshal = (ref.assembly == interop_identity || ref.assembly == core_identity) &&
        ref.type == "System.Runtime.InteropServices.Marshal" &&
        ref.name == "AreComObjectsAvailableForCleanup";
    if (!jit && !marshal) return false;
    const Tags expected = jit ? Tags{0, 1, 10, 2} : Tags{0, 0, 2};
    if (ref.signature != expected)
        throw ParseError{4, 0, "invalid runtime InternalCall service signature"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto key = std::make_pair(&source.image, member);
    auto found = index.runtime_service_sites.find(key);
    if (found == index.runtime_service_sites.end()) {
        const auto target = index.resolve(source.image, member, ref);
        const auto& core = *index.by_image.at(target.image);
        const auto& method = *target.method;
        if (target.inherited || !target.arguments.empty() || target.image == &source.image ||
            core.needs_init(method) || method.type != ref.type || method.name != ref.name ||
            method.flags != 0x0096 || method.impl_flags != 0x1000 || method.calling_convention ||
            method.parameter_count != (jit ? 1u : 0u) || method.rva || method.il_size ||
            method.body_size || method.local_signature || method.has_sections ||
            method.signature_offset > core.image.bytes.size() ||
            method.signature_size != expected.size() ||
            method.signature_size > core.image.bytes.size() - method.signature_offset ||
            !std::equal(expected.begin(), expected.end(),
                        core.image.bytes.data() + method.signature_offset))
            throw ParseError{4, 0, "invalid runtime InternalCall service implementation"};
        index.require_runtime_provider(core, ref);
        found = index.runtime_service_sites.emplace(key, target.method).first;
    }
    typed::Signature signature;
    if (jit) {
        signature.result = {typed::Kind::I64};
        signature.parameters.push_back({typed::Kind::I32});
    } else {
        signature.result = {typed::Kind::I32};
    }
    const auto service = jit ? typed::Builtin::LinkedJitInfo : typed::Builtin::LinkedMarshalCleanup;
    call = {std::move(signature), {}, member, service, found->second->token};
    return true;
}

bool ManagedCalls::matches_runtime_service(const Image& source, uint32_t member, const typed::Call& call) const {
    if (!index_ || call.method != member || call.specialization ||
        call.owner != typed::Type{} || call.signature.instance) return false;
    const auto found = index_->runtime_service_sites.find({&source, member});
    if (found == index_->runtime_service_sites.end() || call.id != found->second->token) return false;
    const auto& method = *found->second;
    const auto& sig = call.signature;
    constexpr typed::Type integer{typed::Kind::I32}, wide{typed::Kind::I64};
    if (method.type == "System.Runtime.JitInfo" &&
        (method.name == "GetCompiledILBytes" || method.name == "GetCompiledMethodCount"))
        return call.builtin == typed::Builtin::LinkedJitInfo &&
               sig.parameters.size() == 1 && sig.parameters.front() == integer && sig.result == wide;
    if (method.type == "System.Runtime.InteropServices.Marshal" &&
        method.name == "AreComObjectsAvailableForCleanup")
        return call.builtin == typed::Builtin::LinkedMarshalCleanup &&
               sig.parameters.empty() && sig.result == integer;
    return false;
}

const typed::LinkedTimeDefault* ManagedCalls::time_default(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->time_defaults.find({&source, member});
    return it == index_->time_defaults.end() ? nullptr : it->second.get();
}

const typed::LinkedTimeDefault* ManagedCalls::range_comparer(const Image& core, uint32_t member, uint8_t tag) const {
    if (!index_) return nullptr;
    const auto found = index_->range_comparers.find({&core, {member, tag}});
    return found == index_->range_comparers.end() ? nullptr : found->second.get();
}

std::shared_ptr<const typed::LinkedGraph> ManagedCalls::bind_time_comparer(
    const typed::Module& source, const typed::Instruction& ins, const typed::LinkedTimeDefault*& getter) {
    getter = nullptr;
    typed::TimeComparerRequest request;
    if (!request.read(source, ins.operand)) return {};
    if (ins.op != (request.getter() || request.factory() ? 0x28u : 0x6fu) || ins.constraint || ins.tail)
        throw ParseError{3, 0, "wrong comparer call form"};
    if ((request.getter() || request.scalar()) && (getter = time_default(source.image, ins.operand))) return {};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    // Keep the existing Int32 adapter only for hosts without the
    // System.Collections facade. Once registered, a broken forwarder,
    // missing implementation or invalid method must fail at this site.
    if (request.ordering_tag() == 8 && !index.catalog.has_simple_name("System.Collections")) return {};
    const auto& from = *index.by_image.at(&source.image);
    const auto owner = index.catalog.resolve(std::string(request.assembly), request.owner());
    const auto& core = *index.modules.at(owner.module);
    uint32_t element = request.local() ? request.argument : 0;
    if (core.identity != core_identity || &source.image == &core.image || core.module_init ||
        (!request.local() && !request.ordering_tag() &&
         index.runtime_definition(from.view(), request.argument, element) != &core.view()))
        throw ParseError{5, 0, "invalid comparer implementation module"};
    const auto target = typed::time_comparer_target(core.view(), request, 0x02000000u | owner.type_rid, element,
                                                    request.local() ? &from.view() : nullptr, index);
    if (request.factory()) {
        uint32_t callback = 0;
        if (index.runtime_definition(from.view(), request.argument, callback) != &core.view() ||
            callback != target.constraint) throw ParseError{5, 0, "invalid comparison delegate module"};
    }
    if (typed::order_interface(source, request)) {
        uint32_t face = 0;
        if (index.runtime_definition(from.view(), request.parent, face) != &core.view())
            throw ParseError{5, 0, "invalid ordering interface module"};
        typed::validate_order_interface(core.view(), face, target);
    }
    if (request.getter() || request.scalar()) {
        auto entry = std::make_unique<typed::LinkedTimeDefault>(core.view(), request, target, from.view());
        getter = entry.get();
        index.time_defaults.emplace(std::make_pair(&source.image, ins.operand), std::move(entry));
        return {};
    }
    if (request.local())
        return std::shared_ptr<const typed::LinkedGraph>(new typed::LinkedGraph(
            this, source.image, ins.operand, index, core.view(), request, target));
    const typed::LinkedTarget selected{&core.image, target.value, {}};
    auto graph = std::shared_ptr<typed::LinkedGraph>(
        new typed::LinkedGraph(this, source.image, ins.operand, index, selected, false));
    graph->prepend_comparer(request, target, core.view(), index);
    return graph;
}

// A constrained callvirt names the Object declaration. Resolve that slot and
// the value type in the caller's scope, then follow ordinary reuse-slot overrides.
std::shared_ptr<const typed::LinkedGraph> ManagedCalls::bind_time_override(
    const typed::Module& source, const typed::Function& caller, const typed::Instruction& ins) {
    if (ins.op != 0x6f || ins.tail || ins.operand >> 24 != 10 || ins.constraint >> 24 != 1 ||
        !caller.method || (caller.origin && caller.origin != &source.image)) return {};
    const auto rid = ins.constraint & 0xffffffu;
    const bool is_guid = rid && rid <= source.tables.count(1) && typed::runtime_type(source, rid, "Guid");
    if (!rid || rid > source.tables.count(1) ||
        (!is_guid &&
         !typed::runtime_type(source, rid, "TimeSpan") && !typed::runtime_type(source, rid, "DateTime") &&
         !typed::runtime_type(source, rid, "DateOnly") && !typed::runtime_type(source, rid, "TimeOnly") &&
         !typed::runtime_type(source, rid, "DateTimeOffset") &&
         !typed::runtime_type(source, rid, "Int128") && !typed::runtime_type(source, rid, "UInt128") &&
         !typed::runtime_type(source, rid, "Rune", "System.Text"))) return {};
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, ins.operand, ref) ||
        ref.type != "System.Object" || (ref.assembly != runtime_identity && ref.assembly != core_identity) ||
        !((ref.name == "Equals" && ref.signature == std::vector<uint8_t>{0x20, 1, 2, 0x1c}) ||
          (ref.name == "GetHashCode" && ref.signature == std::vector<uint8_t>{0x20, 0, 8}))) return {};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.catalog.has_simple_name(std::string_view(ref.assembly).substr(0, ref.assembly.find(',')))) return {};
    const auto& from = *index.by_image.at(&source.image);
    const auto object = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(object.module);
    uint32_t owner = 0;
    if (core.identity != core_identity || index.runtime_definition(from.view(), ins.constraint, owner) != &core.view())
        throw ParseError{4, 0, "invalid time override module"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), ins.operand, core.signatures(), index.catalog);
    const auto& view = core.view();
    const auto& tables = core.tables;
    const auto base = view.classes.at(owner).base;
    if (slot.declaring_module != object.module || slot.referenced_module != object.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | object.type_rid) ||
        slot.target_mvid != core.image.mvid || base >> 24 != 2 || view.classes.at(base).base != slot.declaring_type ||
        tables.string(tables.get(2, base & 0xffffffu, 1)) != "ValueType" ||
        tables.string(tables.get(2, base & 0xffffffu, 2)) != "System")
        throw ParseError{4, 0, "invalid time override hierarchy"};
    const auto& declaration = core.image.methods.at((slot.method_token & 0xffffffu) - 1);
    if (declaration.token != slot.method_token || declaration.type != "System.Object" ||
        declaration.flags != 0x1c6 || declaration.name != ref.name || declaration.impl_flags ||
        declaration.calling_convention != 0x20 || !declaration.il_size)
        throw ParseError{4, 0, "invalid Object declaration for time override"};
    const auto override_of = [&](uint32_t type) {
        const Method* match = nullptr;
        const auto row = type & 0xffffffu;
        const auto end = row == tables.count(2) ? tables.count(6) + 1 : tables.get(2, row + 1, 5);
        for (auto i = tables.get(2, row, 5); i < end; ++i) {
            const auto& method = core.image.methods.at(i - 1);
            if (method.name != ref.name || method.signature_size != ref.signature.size()) continue;
            metadata::ByteReader(core.image.bytes).require(method.signature_offset, method.signature_size,
                                                           "time override signature");
            if (!std::equal(ref.signature.begin(), ref.signature.end(),
                            core.image.bytes.data() + method.signature_offset)) continue;
            if (match || method.flags != 0xc6 || method.impl_flags || !method.il_size ||
                method.token != (0x06000000u | i) || view.owners.at(method.token) != type)
                throw ParseError{4, method.signature_offset, "invalid time override"};
            match = &method;
        }
        if (!match) throw ParseError{5, 0, "missing time override"};
        return match;
    };
    const auto* intermediate = override_of(base);
    const auto* target = override_of(owner);
    for (uint32_t i = 1; i <= tables.count(25); ++i) {
        const auto type = tables.get(25, i, 0);
        if (type != (owner & 0xffffffu) && type != (base & 0xffffffu)) continue;
        const auto declared = tables.get(25, i, 2);
        const auto row = declared >> 1;
        if ((declared & 1u) ? (!row || row > tables.count(10) || tables.string(tables.get(10, row, 1)) == ref.name)
                            : (row == (slot.method_token & 0xffffffu) || row == (intermediate->token & 0xffffffu)))
            throw ParseError{5, 0, "unsupported explicit time override"};
    }
    if (is_guid) {
        auto guid = std::make_shared<typed::LinkedGuid>(core.view(), *target,
                                                        typed::GuidRequest::constrained_object(ref.name));
        auto graph = std::shared_ptr<typed::LinkedGraph>(
            new typed::LinkedGraph(this, source.image, ins.operand, caller, std::move(guid)));
        graph->constraint_ = ins.constraint;
        graph->caller_token_ = caller.method->token;
        return graph;
    }
    const typed::LinkedTarget selected{&core.image, target, {}};
    auto graph = std::shared_ptr<typed::LinkedGraph>(
        new typed::LinkedGraph(this, source.image, ins.operand, index, selected, false));
    graph->constraint_ = ins.constraint;
    graph->caller_token_ = caller.method->token;
    return graph;
}

std::shared_ptr<const typed::LinkedGraph> ManagedCalls::bind_typed_order(
        const typed::Module& source, const typed::Function& caller, const typed::Instruction& ins) {
    using E = metadata::ElementType;
    if (ins.op != 0x28 || ins.tail || ins.constraint >> 24 != 27 || ins.operand >> 24 != 10 ||
        !caller.method || (caller.method_arguments.empty() && caller.declaring_arguments.empty())) return {};
    const auto& tables = source.tables;
    const auto row = ins.operand & 0xffffffu;
    const auto type = ins.constraint & 0xffffffu;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7u) != 4 || !type || type > tables.count(27)) return {};
    const auto name = tables.string(tables.get(10, row, 1));
    const bool clamp = name == "ClampNative";
    const bool native_default = clamp || name == "MaxNative" || name == "MinNative";
    const auto scope = metadata::method_definition_scope(tables, caller.method->token);
    const auto receiver = metadata::read_type_spec(source.pe, tables, ins.constraint, scope);
    const auto& variable = receiver.type;
    if (variable.kind != E::Var && variable.kind != E::MethodVar) return {};
    const auto& args = variable.kind == E::Var ? caller.declaring_arguments : caller.method_arguments;
    if (variable.variable >= args.size() || variable.variable >= 64) return {};
    const auto self = args[variable.variable];
    const bool named = self.kind == typed::Kind::Decimal || typed::linked_wide_integer(self.kind);
    const auto* arithmetic = typed::generic_number::integer_projection(name, named ? self.kind : typed::Kind::Void);
    if (!arithmetic && (!native_default || named)) return {};

    // Validate the open self reference. Different variables and scopes can
    // have identical closed types, even at the same call instruction.
    typed::Shape owner(source, tables.blob(tables.get(27, parent >> 3, 0)));
    const auto contract = arithmetic ? arithmetic->owner : "INumber`1";
    if (!owner.take({0x15, 0x12}) || !owner.runtime(contract, "System.Numerics")) return {};
    const auto code = static_cast<uint8_t>(variable.kind);
    const auto index = static_cast<uint8_t>(variable.variable);
    const auto arity = static_cast<uint8_t>(arithmetic ? metadata::numeric_interface_arity(contract) : 1);
    if (arithmetic ? !typed::generic_number::interface_arguments(owner, *arithmetic, arity, code, index) :
                     !owner.end({1, code, index})) return {};
    const auto kind = typed::generic_argument_node(source, self).kind;
    // An Int32 method variable already has a scalar graph for these slots.
    // A declaring variable belongs to a different scope and needs the typed graph.
    if (arithmetic && kind == E::I4 && variable.kind == E::MethodVar &&
        typed::generic_number::integer_order_id(static_cast<uint32_t>(arithmetic->op))) return {};
    if (!named && !typed::integer_order_type(kind) && !(arithmetic && kind == E::Char && contract != "INumber`1"))
        return {};
    if (!loaded_order_reference(source, ins.operand, images_)) return {};
    typed::Shape signature(source, tables.blob(tables.get(10, row, 2)));
    if (arithmetic ? !typed::generic_number::shape_matches(signature, *arithmetic,
                         static_cast<uint8_t>(arithmetic->signature.size() - 1)) :
        clamp ? !signature.end({0, 3, 0x13, 0, 0x13, 0, 0x13, 0, 0x13, 0}) :
                !signature.end({0, 2, 0x13, 0, 0x13, 0, 0x13, 0})) return {};

    if (!index_) index_ = std::make_unique<Index>(images_);
    auto slot = typed::linked_method_spec(source, caller, ins.operand, index_->catalog);
    const auto& core = *index_->modules.at(slot.declaring_module);
    const auto tag = static_cast<uint8_t>(kind);
    if (core.identity != core_identity || slot.declaring_arguments.size() != arity || !slot.arguments.empty())
        throw ParseError{5, 0, "invalid typed order slot"};
    Tags actual;
    if (named) {
        // A named type in the direct contract still belongs to the caller.
        // Resolve the exact receiver before the MethodImpl lookup in CoreLib.
        const auto from = index_->catalog.find(source.pe, tables);
        const auto path = metadata::read_reference_path(tables, self.token);
        if (!from || !path.assembly_ref || !slot.arguments_from_source || !slot.declaring_origins.empty() ||
            slot.hierarchy.size() != 1)
            throw ParseError{4, 0, "invalid constrained numeric identity"};
        if (self.kind == typed::Kind::Decimal) {
            typed::DecimalShape shape;
            shape.tokens.push_back(self.token);
            if (!index_->decimals(source.pe, tables, shape))
                throw ParseError{4, 0, "invalid constrained Decimal definition"};
        }
        const auto target = index_->catalog.resolve(*from, path.assembly_ref, path.type);
        if (target.module != slot.declaring_module)
            throw ParseError{4, 0, "invalid constrained numeric module"};
        for (auto& arg : slot.declaring_arguments) {
            if (arg.kind == E::ValueType) {
                if (arg.type_token != self.token)
                    throw ParseError{5, arg.file_offset, "invalid constrained numeric receiver"};
                arg.type_token = 0x02000000u | target.type_rid;
            }
            actual.push_back(static_cast<uint8_t>(arg.kind));
        }
        slot.arguments_from_source = false;
    } else {
        actual = closed_tags(slot.declaring_arguments);
    }
    for (unsigned i = 0; i < arity; ++i) {
        const auto expected = arithmetic ? typed::generic_number::interface_argument(*arithmetic, i, tag) : tag;
        if (actual[i] != expected) throw ParseError{5, 0, "invalid typed order argument"};
    }
    if (arithmetic) {
        auto graph = std::shared_ptr<typed::LinkedGraph>(
            new typed::LinkedGraph(this, source.image, ins, *index_, caller, core.view(), slot));
        const auto& slots = graph->root().slots;
        const auto shape = arithmetic->signature;
        const auto project = [&](char position) -> uint8_t {
            if (position == 'b') return static_cast<uint8_t>(E::Boolean);
            if (position == 'i') return static_cast<uint8_t>(E::I4);
            return actual.at(static_cast<size_t>(position - '0'));
        };
        if (slots.signature.instance || slots.parameters.size() + 1 != shape.size() ||
            slots.result != project(shape.front()))
            throw ParseError{5, 0, "invalid integer operator signature"};
        for (size_t i = 0; i < slots.parameters.size(); ++i) {
            if (slots.parameters[i] != project(shape[i + 1]))
                throw ParseError{5, 0, "invalid integer operator parameter"};
        }
        return graph;
    }
    const auto target = typed::native_order_target(core.view(), slot);
    if (target.image != &core.image)
        throw ParseError{5, 0, "unexpected order implementation"};
    auto graph = std::shared_ptr<typed::LinkedGraph>(
        new typed::LinkedGraph(this, source.image, ins.operand, *index_, target, true, &caller));
    const auto& slots = graph->root().slots;
    if (slots.signature.instance || slots.parameters != Tags(clamp ? 3 : 2, tag) || slots.result != tag)
        throw ParseError{5, 0, "invalid typed order signature"};
    graph->constraint_ = ins.constraint;
    graph->caller_token_ = caller.method->token;
    return graph;
}

bool ManagedCalls::bind_span_data(const typed::Module& source, uint32_t token, typed::Call& call) {
    uint32_t assembly = 0, member = 0;
    if (!typed::linked_span_data_request(source, token, assembly, member)) return false;
    const auto identity = metadata::read_assembly_ref(source.pe, source.tables, assembly);
    if (!index_) index_ = std::make_unique<Index>(images_);
    if (!index_->by_image.count(&source.image)) throw ParseError{3, 0, "foreign span data source"};
    const auto helpers = index_->catalog.resolve(identity, "System.Runtime.CompilerServices.RuntimeHelpers");
    const auto span = index_->catalog.resolve(identity, "System.ReadOnlySpan`1");
    const auto handle = index_->catalog.resolve(identity, "System.RuntimeFieldHandle");
    const auto& core = *index_->modules.at(helpers.module);
    if (helpers.module != span.module || span.module != handle.module || core.identity != core_identity)
        throw ParseError{4, 0, "invalid linked span data identity"};
    const auto* method = typed::linked_span_data_definition(core.view(), 0x02000000u | helpers.type_rid,
        0x02000000u | span.type_rid, 0x02000000u | handle.type_rid);
    if (!method) throw ParseError{4, 0, "invalid linked span data intrinsic"};
    index_->checked(core.image, *method);
    call = {{{typed::Kind::ReadOnlySpan, 9}, {{typed::Kind::FieldHandle}}, false}, {}, member,
            typed::Builtin::CreateSpan};
    return true;
}

std::shared_ptr<const typed::LinkedSequence> ManagedCalls::bind_sequence(
    const typed::Module& source, uint32_t token) {
    // ParallelEnumerable shares the old operation id. Require the real
    // declaring assembly and MemberRef before even considering this graph.
    const bool generic = token >> 24 == 43;
    uint32_t member = token;
    if (generic) {
        const auto base = source.tables.get(43, token & 0xffffffu, 0);
        if (!(base & 1u)) return {};
        member = 0x0a000000u | (base >> 1);
    }
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, member, ref) ||
        ref.type != "System.Linq.Enumerable" ||
        (ref.name != "Sum" && ref.name != "Min" && ref.name != "Max" && ref.name != "Average" &&
         ref.name != "Select" && ref.name != "Where" && ref.name != "Any" &&
         ref.name != "All" && ref.name != "Count" && ref.name != "LongCount" &&
         ref.name != "TryGetNonEnumeratedCount" &&
         ref.name != "First" && ref.name != "FirstOrDefault" &&
         ref.name != "Single" && ref.name != "SingleOrDefault" &&
         ref.name != "Last" && ref.name != "LastOrDefault" &&
         ref.name != "ElementAt" && ref.name != "ElementAtOrDefault" &&
         ref.name != "Contains" && ref.name != "Skip" && ref.name != "Take") ||
        ref.assembly != "System.Linq, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0")
        return {};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.catalog.has_simple_name("System.Linq")) return {};
    // Min<TSource,TResult> and Max<TSource,TResult> also project to
    // Func<Int32,Int32> in the legacy binder. They are separate overloads.
    if ((ref.name == "Min" || ref.name == "Max") &&
        (!generic || metadata::read_method_spec(source.pe, source.tables, token, {}).arguments.size() != 1))
        return {};
    const auto key = std::make_pair(&source.image, token);
    const auto found = index.sequences.find(key);
    if (found != index.sequences.end()) return found->second;
    const auto& from = *index.by_image.at(&source.image);
    const auto type = index.catalog.resolve(ref.assembly, ref.type);
    const auto& linq = *index.modules.at(type.module);
    const auto& core = *index.modules.at(index.catalog.bind(core_identity));
    // Keep the MethodSpec as the cache key. Resolve its MemberRef, then
    // verify the actual instantiation against that same declaring method.
    const auto selected = metadata::resolve_method_hierarchy(from.signatures(), member,
                                                            linq.signatures(), index.catalog);
    using E = metadata::ElementType;
    typed::ProjectionElement projected;
    if (generic) {
        const auto closed = metadata::close_method_hierarchy(from.pe, from.tables, token, linq.pe,
                                                              linq.tables, {}, {}, index.catalog);
        if (closed.origin.token != token || closed.origin.mvid != source.image.mvid ||
            closed.target_mvid != linq.image.mvid || closed.target_assembly != linq.image.assembly_identity ||
            closed.referenced_module != type.module || closed.declaring_module != type.module ||
            closed.declaring_type != selected.declaring_type || closed.method_token != selected.method_token ||
            !closed.declaring_arguments.empty() || closed.arguments.size() != (ref.name == "Select" ? 2u : 1u) ||
            closed.arguments[0].kind != E::I4)
            throw ParseError{5, 0, "unsupported sequence method instantiation"};
        if (ref.name == "Select") {
            const auto& result = closed.arguments[1];
            const auto spec = metadata::read_method_spec(from.pe, from.tables, token, {});
            if (spec.arguments.size() != 2 || spec.arguments[0].kind != E::I4 ||
                spec.arguments[1].kind != result.kind)
                throw ParseError{5, result.file_offset, "unclosed projected element"};
            if (result.kind == E::I4 || result.kind == E::I8) {
                projected.scalar = result.kind;
            } else {
                const auto& args = result.children;
                const auto& raw = spec.arguments[1].children;
                if (result.kind != E::GenericInst || args.size() != 2 || args[0].kind != E::ValueType ||
                    (args[1].kind != E::I4 && args[1].kind != E::I8) ||
                    raw.size() != 2 || raw[1].kind != args[1].kind)
                    throw ParseError{5, result.file_offset, "unsupported projected element"};
                const auto head = raw[0].type_token;
                if ((head >> 24) != 1 || !typed::runtime_type(source, head & 0xffffffu, "Nullable`1"))
                    throw ParseError{5, result.file_offset, "wrong projection result type"};
                projected = {args[1].kind, true};
            }
        }
    }
    if (selected.referenced_module != type.module || selected.declaring_module != type.module ||
        selected.declaring_type != (0x02000000u | type.type_rid) ||
        selected.target_mvid != linq.image.mvid || linq.module_init || core.module_init)
        throw ParseError{5, 0, "invalid linked sequence module"};
    const auto& method = linq.image.methods.at((selected.method_token & 0xffffffu) - 1);
    if (method.token != selected.method_token || method.type != ref.type || method.name != ref.name ||
        generic != ((method.calling_convention & 0x10u) != 0) ||
        (method.flags & 0x17u) != 0x16u || linq.needs_init(method))
        throw ParseError{5, method.signature_offset, "invalid linked sequence entry"};
    auto sequence = std::shared_ptr<const typed::LinkedSequence>(
        new typed::LinkedSequence(this, source.image, token, linq.view(), method, core.view(), index.catalog,
                                  projected));
    index.sequences.emplace(key, sequence);
    return sequence;
}

const typed::LinkedSpanTransfer* ManagedCalls::span_transfer(const Image& source, uint32_t token,
                                                            uint32_t element) const {
    if (!index_) return nullptr;
    const auto site = index_->span_transfers.find({&source, token});
    if (site == index_->span_transfers.end()) return nullptr;
    const auto item = site->second.find(element);
    return item == site->second.end() ? nullptr : item->second.get();
}

const typed::LinkedSpanTransfer* ManagedCalls::bind_span_transfer(const typed::Module& source,
                                                                 const typed::SpanTransferRequest& request,
                                                                 const typed::Function& caller) {
    const auto* cached = span_transfer(source.image, request.token, request.element.tag);
    if (cached && !request.subarray()) return cached;
    const auto loaded = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == name;
        });
    };
    if (request.extension() && !loaded("System.Memory")) return nullptr;
    if (!loaded("System.Private.CoreLib") || !loaded("System.Runtime")) {
        // Once the declaring facade is selected, a missing dependency cannot
        // redirect a string or interval overload to the standalone binding.
        if (request.text() || (request.extension() && request.char_transfer()) ||
            ((request.memory() || request.string_copy() || request.char_transfer() ||
              request.span_snapshot() || request.subarray() || request.interval()) &&
             (loaded("System.Private.CoreLib") || loaded("System.Runtime"))))
            throw ParseError{5, 0, "incomplete view dependencies"};
        return nullptr;
    }
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& core = *index_->modules.at(index_->catalog.bind(core_identity));
    const auto type = request.subarray() ? "System.Runtime.CompilerServices.RuntimeHelpers" :
                      request.interval() ? (request.range_receiver() ? "System.Range" : "System.Index") :
                      request.extension() ? "System.MemoryExtensions" :
                      request.string_copy() ? "System.String" :
                      request.memory() ? (request.readonly ? "System.ReadOnlyMemory`1" : "System.Memory`1") :
                      request.readonly ? "System.ReadOnlySpan`1" : "System.Span`1";
    constexpr std::string_view memory =
        "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
    const auto owner = index_->catalog.resolve(request.extension() ? memory : runtime_identity, type);
    if (request.memory() &&
        (index_->catalog.resolve(runtime_identity, "System.Memory`1").module != core.index ||
         index_->catalog.resolve(runtime_identity, "System.ReadOnlyMemory`1").module != core.index))
        throw ParseError{4, 0, "invalid memory implementation"};
    using SpanOp = typed::SpanTransferRequest::Operation;
    if (request.operation == SpanOp::StringIndex || request.operation == SpanOp::StringRange) {
        const auto name = request.operation == SpanOp::StringIndex ? "System.Index" : "System.Range";
        if (index_->catalog.resolve(runtime_identity, name).module != core.index)
            throw ParseError{4, 0, "invalid string span parameter type"};
    }
    const auto span = index_->catalog.resolve(runtime_identity, "System.Span`1");
    const auto read = index_->catalog.resolve(runtime_identity, "System.ReadOnlySpan`1");
    if (core.identity != core_identity || core.module_init || owner.module != core.index ||
        span.module != core.index || read.module != core.index)
        throw ParseError{4, 0, "invalid span transfer implementation"};
    // One !!0 operand can be shared by different closed callers. Revalidate
    // each caller's complete substitution before reusing a cached body.
    uint32_t subarray_target = 0;
    if (request.subarray()) {
        const auto& from = *index_->by_image.at(&source.image);
        const auto closed = typed::LinkedArrayEmpty::scope(caller)
            ? typed::linked_method_spec(source, caller, request.token, index_->catalog)
            : metadata::close_method_hierarchy(from.pe, from.tables, request.token, core.pe, core.tables,
                                               {}, {}, index_->catalog);
        if (closed.origin.token != request.token || closed.origin.mvid != source.image.mvid ||
            closed.target_mvid != core.image.mvid || closed.target_assembly != core.image.assembly_identity ||
            closed.referenced_module != core.index || closed.declaring_module != core.index ||
            closed.declaring_type != (0x02000000u | owner.type_rid) || closed.hierarchy.size() != 1 ||
            !closed.declaring_arguments.empty() || closed.arguments.size() != 1 ||
            static_cast<uint8_t>(closed.arguments.front().kind) != request.element.tag ||
            index_->catalog.resolve(runtime_identity, "System.Range").module != core.index ||
            !closed.method_token || (cached && cached->target().token != closed.method_token))
            throw ParseError{5, 0, "invalid closed subarray target"};
        if (cached) return cached;
        subarray_target = closed.method_token;
    }
    auto graph = std::make_unique<typed::LinkedSpanTransfer>(core.view(), owner.type_rid, request);
    if (subarray_target && graph->target().token != subarray_target)
        throw ParseError{4, 0, "wrong closed subarray body"};
    if (request.interval()) {
        const auto& from = *index_->by_image.at(&source.image);
        const auto slot = metadata::resolve_method_hierarchy(from.signatures(), request.token,
                                                             core.signatures(), index_->catalog);
        if (slot.referenced_module != core.index || slot.declaring_module != core.index ||
            slot.declaring_type != (0x02000000u | owner.type_rid) || slot.hierarchy.size() != 1 ||
            slot.target_mvid != core.image.mvid || slot.method_token != graph->target().token)
            throw ParseError{4, 0, "invalid interval method binding"};
    }
    if (core.needs_init(graph->target())) throw ParseError{5, 0, "span transfer initializer required"};
    auto& entries = index_->span_transfers[{&source.image, request.token}];
    return entries.emplace(request.element.tag, std::move(graph)).first->second.get();
}

const typed::LinkedMemoryOps* ManagedCalls::memory_ops(const Image& source, uint32_t token,
                                                       uint32_t key) const {
    if (!index_) return nullptr;
    const auto site = index_->memory_ops.find({&source, token});
    if (site == index_->memory_ops.end()) return nullptr;
    const auto item = site->second.find(key);
    return item == site->second.end() ? nullptr : item->second.get();
}

const typed::LinkedMemoryOps* ManagedCalls::bind_memory_ops(const typed::Module& source,
                                                            const typed::MemoryOpsRequest& request,
                                                            const typed::Function&) {
    const auto key = request.cache_key();
    if (const auto* cached = memory_ops(source.image, request.token, key)) return cached;
    const auto loaded = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == name;
        });
    };
    if (request.extension() && !loaded("System.Memory")) return nullptr;
    if (!loaded("System.Private.CoreLib") || !loaded("System.Runtime")) {
        if (loaded("System.Private.CoreLib") || loaded("System.Runtime") || loaded("System.Memory"))
            throw ParseError{5, 0, "incomplete memory operation dependencies"};
        return nullptr;
    }
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& core = *index_->modules.at(index_->catalog.bind(core_identity));
    constexpr std::string_view memory_facade =
        "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
    const auto owner_name = request.extension() ? "System.MemoryExtensions" :
                            request.object_span() ? (request.readonly ? "System.ReadOnlySpan`1" : "System.Span`1") :
                            request.readonly ? "System.ReadOnlyMemory`1" : "System.Memory`1";
    const auto owner = index_->catalog.resolve(request.extension() ? memory_facade : runtime_identity, owner_name);
    const auto mem_def = index_->catalog.resolve(runtime_identity, "System.Memory`1");
    const auto rom_def = index_->catalog.resolve(runtime_identity, "System.ReadOnlyMemory`1");
    const auto sp_def = index_->catalog.resolve(runtime_identity, "System.Span`1");
    const auto ros_def = index_->catalog.resolve(runtime_identity, "System.ReadOnlySpan`1");
    if (core.identity != core_identity || core.module_init || owner.module != core.index ||
        mem_def.module != core.index || rom_def.module != core.index ||
        sp_def.module != core.index || ros_def.module != core.index)
        throw ParseError{4, 0, "invalid memory operation implementation"};
    using Op = typed::MemoryOpsRequest::Operation;
    if (request.operation == Op::ExtAsMemoryStringIndex || request.operation == Op::ExtAsMemoryArrayIndex) {
        if (index_->catalog.resolve(runtime_identity, "System.Index").module != core.index)
            throw ParseError{4, 0, "invalid Index implementation"};
    }
    if (request.operation == Op::ExtAsMemoryStringRange || request.operation == Op::ExtAsMemoryArrayRange) {
        if (index_->catalog.resolve(runtime_identity, "System.Range").module != core.index)
            throw ParseError{4, 0, "invalid Range implementation"};
    }
    if (request.uses_hash()) {
        if (index_->catalog.resolve(runtime_identity, "System.HashCode").module != core.index)
            throw ParseError{4, 0, "invalid HashCode implementation"};
    }
    auto graph = std::make_unique<typed::LinkedMemoryOps>(core.view(), owner.type_rid, request);
    if (core.needs_init(graph->target())) throw ParseError{5, 0, "memory operation initializer required"};
    auto& entries = index_->memory_ops[{&source.image, request.token}];
    return entries.emplace(key, std::move(graph)).first->second.get();
}

const typed::LinkedVectorIO* ManagedCalls::vector_io(const Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto it = index_->vector_io_sites.find({&source, token});
    return it == index_->vector_io_sites.end() ? nullptr : it->second.get();
}

const typed::LinkedVectorIO* ManagedCalls::bind_vector_io(const typed::Module& source, uint32_t token) {
    if (const auto* cached = vector_io(source.image, token)) return cached;
    typed::LinkedVectorIO::Request req;
    if (!typed::LinkedVectorIO::request(source, token, req)) return nullptr;
    const auto loaded = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == name;
        });
    };
    if (!loaded("System.Private.CoreLib")) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& core = *index_->modules.at(index_->catalog.bind(core_identity));
    // In the closed net10 profile the geometry facade can be implicit. An
    // explicitly loaded facade must actually forward both types to CoreLib.
    constexpr std::string_view facade =
        "System.Numerics.Vectors, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    const auto identity = loaded("System.Numerics.Vectors") ? facade : core_identity;
    const auto vector = index_->catalog.resolve(identity, req.vector_name());
    const auto owner = req.copy() || (req.load && !req.element) ? vector :
                       index_->catalog.resolve(identity, "System.Numerics.Vector");
    if (core.identity != core_identity || core.module_init || vector.module != core.index ||
        owner.module != core.index) throw ParseError{4, 0, "invalid vector memory implementation"};
    const auto core_type = [&](const char* name) {
        const auto type = index_->catalog.resolve(core_identity, name);
        if (type.module != core.index) throw ParseError{4, 0, "invalid vector memory element"};
        return 0x02000000u | type.type_rid;
    };
    const auto byte_type = req.element ? core_type("System.Byte") : 0;
    const auto span_type = req.copy() ? core_type("System.Span`1") : 0;
    auto element = req.width == 4 ? core_type("System.Single") : 0;
    if (req.element) {
        const auto index = (req.vector.token - 1) % typed::isa_detail::element_count;
        const auto& lane = typed::isa_detail::elements[index];
        if (lane.tag != req.element) throw ParseError{4, 0, "invalid vector memory lane"};
        const auto name = "System." + std::string(lane.name);
        element = core_type(name.c_str());
    }
    const auto packed = req.element ? 0x02000000u | vector.type_rid :
                        req.width == 4 ? core_type("System.Runtime.Intrinsics.Vector128`1") : 0;
    auto graph = std::make_unique<typed::LinkedVectorIO>(core.view(), owner.type_rid, vector.type_rid, req,
                                                          packed, element, byte_type, span_type);
    if (core.needs_init(graph->target())) throw ParseError{5, 0, "vector memory initializer required"};
    return index_->vector_io_sites.emplace(std::make_pair(&source.image, token), std::move(graph)).first->second.get();
}

const typed::LinkedBinaryIO* ManagedCalls::binary_io(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->binary_io_sites.find({&source, member});
    return it == index_->binary_io_sites.end() ? nullptr : it->second.get();
}

const typed::LinkedBinaryIO* ManagedCalls::bind_binary_io(const typed::Module& source, uint32_t member) {
    if (const auto* cached = binary_io(source.image, member)) return cached;
    typed::LinkedBinaryIO::Request req;
    if (!typed::LinkedBinaryIO::parse_request(source, member, req)) return nullptr;
    const auto loaded = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == name;
        });
    };
    const bool has_core = loaded("System.Private.CoreLib");
    const bool has_runtime = loaded("System.Runtime");
    if (!has_runtime) return nullptr;
    if (!has_core) throw ParseError{5, 0, "incomplete binary I/O dependencies"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& core = *index_->modules.at(index_->catalog.bind(core_identity));
    if (core.identity != core_identity || core.module_init)
        throw ParseError{4, 0, "invalid binary I/O CoreLib"};
    constexpr std::string_view required_types[] = {
        "System.IO.BinaryReader", "System.IO.BinaryWriter", "System.IO.Stream",
        "System.IO.MemoryStream", "System.Text.Encoding", "System.Span`1",
        "System.ReadOnlySpan`1", "System.IO.SeekOrigin", "System.Half"
    };
    for (const auto type_name : required_types) {
        if (index_->catalog.resolve(runtime_identity, type_name).module != core.index)
            throw ParseError{4, 0, "invalid binary I/O runtime forwarder"};
    }
    const auto owner_name = req.writer ? "System.IO.BinaryWriter" : "System.IO.BinaryReader";
    const auto owner = index_->catalog.resolve(runtime_identity, owner_name);
    if (owner.module != core.index) throw ParseError{4, 0, "invalid binary I/O owner"};
    const auto& from = *index_->by_image.at(&source.image);
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), member,
                                                         core.signatures(), index_->catalog);
    if (slot.referenced_module != core.index || slot.declaring_module != core.index ||
        slot.declaring_type != (0x02000000u | owner.type_rid) || slot.hierarchy.size() != 1 ||
        slot.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid binary I/O method binding"};
    const auto& target_method = core.image.methods.at((slot.method_token & 0xffffffu) - 1);
    if (!req.writer && core.needs_init(target_method))
        throw ParseError{5, 0, "unexpected BinaryReader initializer"};
    auto graph = std::make_unique<typed::LinkedBinaryIO>(core.view(), slot.method_token, req);
    return index_->binary_io_sites.emplace(std::make_pair(&source.image, member), std::move(graph)).first->second.get();
}

const typed::LinkedBinaryIO* ManagedCalls::binary_io_dispose(const Image& source, uint32_t member,
                                                             bool writer) const {
    if (!index_) return nullptr;
    const auto it = index_->binary_io_dispose_sites.find({&source, member});
    if (it == index_->binary_io_dispose_sites.end()) return nullptr;
    return writer ? it->second.second : it->second.first;
}

bool ManagedCalls::bind_binary_io_dispose(const typed::Module& source, uint32_t member,
                                          size_t& charged_bytes) {
    charged_bytes = 0;
    if (index_ && index_->binary_io_dispose_sites.count({&source.image, member})) return true;
    const auto loaded = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == name;
        });
    };
    if (!loaded("System.Private.CoreLib") || !loaded("System.Runtime")) return false;
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& core = *index_->modules.at(index_->catalog.bind(core_identity));
    if (core.identity != core_identity || core.module_init) return false;
    const auto br = index_->catalog.resolve(runtime_identity, "System.IO.BinaryReader");
    const auto bw = index_->catalog.resolve(runtime_identity, "System.IO.BinaryWriter");
    const auto disp = index_->catalog.resolve(runtime_identity, "System.IDisposable");
    if (br.module != core.index || bw.module != core.index || disp.module != core.index) return false;
    const auto& view = core.view();
    const auto find_dispose = [&](uint32_t rid) -> uint32_t {
        return typed::binary_io_il::find_method_by_sig(view, 0x02000000u | rid, "Dispose", {0x20, 0, 1});
    };
    if (!index_->binary_reader_dispose) {
        const uint32_t tok = find_dispose(br.type_rid);
        if (!tok) return false;
        typed::LinkedBinaryIO::Request req;
        req.token = member;
        req.writer = false;
        req.dispose_interface = true;
        req.name = "Dispose";
        req.receiver = typed::io_record::binary_reader;
        req.signature = {{}, {}, true};
        index_->binary_reader_dispose = std::make_unique<typed::LinkedBinaryIO>(view, tok, req);
        charged_bytes += index_->binary_reader_dispose->bytes();
    }
    if (!index_->binary_writer_dispose) {
        const uint32_t tok = find_dispose(bw.type_rid);
        if (!tok) return false;
        typed::LinkedBinaryIO::Request req;
        req.token = member;
        req.writer = true;
        req.dispose_interface = true;
        req.name = "Dispose";
        req.receiver = typed::io_record::binary_writer;
        req.signature = {{}, {}, true};
        index_->binary_writer_dispose = std::make_unique<typed::LinkedBinaryIO>(view, tok, req);
        charged_bytes += index_->binary_writer_dispose->bytes();
    }
    index_->binary_io_dispose_sites.emplace(
        std::make_pair(&source.image, member),
        std::make_pair(index_->binary_reader_dispose.get(), index_->binary_writer_dispose.get()));
    return true;
}

const typed::LinkedBinaryPrimitives* ManagedCalls::binary_primitive(const Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto it = index_->binary_primitives.find({&source, token});
    return it == index_->binary_primitives.end() ? nullptr : it->second.get();
}

const typed::LinkedBinaryPrimitives* ManagedCalls::bind_binary_primitive(const typed::Module& source, uint32_t token) {
    if (const auto* cached = binary_primitive(source.image, token)) return cached;
    typed::BinaryPrimitiveRequest req;
    if (!typed::BinaryPrimitiveRequest::parse(source, token, req)) return nullptr;
    const auto loaded = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == name;
        });
    };
    const bool has_core = loaded("System.Private.CoreLib");
    const bool has_runtime = loaded("System.Runtime");
    const bool has_memory = loaded("System.Memory");
    if (!has_core && !has_runtime && !has_memory) return nullptr;
    if (!has_core || (!has_memory && !has_runtime && !req.core_owner) || (req.needs_runtime() && !has_runtime))
        throw ParseError{5, 0, "incomplete binary primitive dependencies"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& core = *index_->modules.at(index_->catalog.bind(core_identity));
    constexpr std::string_view memory_identity =
        "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
    const auto owner_identity = has_memory && !req.core_owner ? memory_identity : core_identity;
    const auto owner = index_->catalog.resolve(owner_identity, "System.Buffers.Binary.BinaryPrimitives");
    if (core.identity != core_identity || core.module_init || owner.module != core.index)
        throw ParseError{4, 0, "invalid binary primitive implementation"};
    if (req.span_op()) {
        const auto span = index_->catalog.resolve(runtime_identity, "System.Span`1");
        const auto read = index_->catalog.resolve(runtime_identity, "System.ReadOnlySpan`1");
        if (span.module != core.index || read.module != core.index)
            throw ParseError{4, 0, "invalid binary primitive span type"};
    }
    if (req.named()) {
        const char* name = req.tag == 0x81 ? "System.Half" : req.tag == 0x82 ? "System.Int128" : "System.UInt128";
        if (index_->catalog.resolve(runtime_identity, name).module != core.index)
            throw ParseError{4, 0, "invalid binary primitive scalar type"};
    }
    auto graph = std::make_unique<typed::LinkedBinaryPrimitives>(core.view(), owner.type_rid, req);
    if (has_memory || req.core_owner) {
        const auto& from = *index_->by_image.at(&source.image);
        const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token,
                                                             core.signatures(), index_->catalog);
        if (slot.referenced_module != core.index || slot.declaring_module != core.index ||
            slot.declaring_type != (0x02000000u | owner.type_rid) || slot.hierarchy.size() != 1 ||
            slot.target_mvid != core.image.mvid || slot.method_token != graph->target().token)
            throw ParseError{4, 0, "invalid binary primitive method binding"};
    }
    if (core.needs_init(graph->target())) throw ParseError{5, 0, "binary primitive initializer required"};
    return index_->binary_primitives.emplace(std::make_pair(&source.image, token), std::move(graph)).first->second.get();
}

const typed::LinkedStreamText* ManagedCalls::stream_text(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->stream_text_sites.find({&source, member});
    return it == index_->stream_text_sites.end() ? nullptr : it->second.get();
}

const typed::LinkedStreamText* ManagedCalls::bind_stream_text(const typed::Module& source, uint32_t member) {
    if (const auto* cached = stream_text(source.image, member)) return cached;
    typed::LinkedStreamText::Request req;
    if (!typed::LinkedStreamText::parse_request(source, member, req)) return nullptr;
    const auto loaded = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == name;
        });
    };
    const bool has_core = loaded("System.Private.CoreLib");
    const bool has_runtime = loaded("System.Runtime");
    if (!has_runtime) return nullptr;
    if (!has_core) throw ParseError{5, 0, "incomplete text stream dependencies"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& core = *index_->modules.at(index_->catalog.bind(core_identity));
    if (core.identity != core_identity || core.module_init)
        throw ParseError{4, 0, "invalid text stream CoreLib"};
    constexpr std::string_view required_types[] = {
        "System.IO.StreamReader", "System.IO.StreamWriter",
        "System.IO.TextReader", "System.IO.TextWriter",
        "System.IO.Stream", "System.IO.MemoryStream",
        "System.Text.Encoding", "System.Span`1", "System.ReadOnlySpan`1"
    };
    for (const auto type_name : required_types) {
        if (index_->catalog.resolve(runtime_identity, type_name).module != core.index)
            throw ParseError{4, 0, "invalid text stream runtime forwarder"};
    }
    const auto owner_name = req.base_contract
        ? (req.writer ? "System.IO.TextWriter" : "System.IO.TextReader")
        : (req.writer ? "System.IO.StreamWriter" : "System.IO.StreamReader");
    const auto owner = index_->catalog.resolve(runtime_identity, owner_name);
    if (owner.module != core.index) throw ParseError{4, 0, "invalid text stream owner"};
    const auto& from = *index_->by_image.at(&source.image);
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), member,
                                                         core.signatures(), index_->catalog);
    if (slot.referenced_module != core.index || slot.declaring_module != core.index ||
        slot.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid text stream method binding"};
    auto graph = std::make_unique<typed::LinkedStreamText>(core.view(), slot.method_token, req);
    return index_->stream_text_sites.emplace(std::make_pair(&source.image, member), std::move(graph)).first->second.get();
}

const typed::LinkedStreamText* ManagedCalls::stream_text_dispose(const Image& source, uint32_t member,
                                                                 bool writer) const {
    if (!index_) return nullptr;
    const auto it = index_->stream_text_dispose_sites.find({&source, member});
    if (it == index_->stream_text_dispose_sites.end()) return nullptr;
    return writer ? it->second.second : it->second.first;
}

bool ManagedCalls::bind_stream_text_dispose(const typed::Module& source, uint32_t member,
                                            size_t& charged_bytes) {
    charged_bytes = 0;
    if (index_ && index_->stream_text_dispose_sites.count({&source.image, member})) return true;
    const auto loaded = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == name;
        });
    };
    if (!loaded("System.Private.CoreLib") || !loaded("System.Runtime")) return false;
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& core = *index_->modules.at(index_->catalog.bind(core_identity));
    if (core.identity != core_identity || core.module_init) return false;
    const auto tr = index_->catalog.resolve(runtime_identity, "System.IO.TextReader");
    const auto tw = index_->catalog.resolve(runtime_identity, "System.IO.TextWriter");
    const auto disp = index_->catalog.resolve(runtime_identity, "System.IDisposable");
    if (tr.module != core.index || tw.module != core.index || disp.module != core.index) return false;
    const auto& view = core.view();
    const auto find_dispose = [&](uint32_t rid) -> uint32_t {
        return typed::stream_text_il::find_method_by_sig(view, 0x02000000u | rid, "Dispose", {0x20, 0, 1});
    };
    if (!index_->stream_reader_dispose) {
        const uint32_t tok = find_dispose(tr.type_rid);
        if (!tok) return false;
        typed::LinkedStreamText::Request req;
        req.token = member;
        req.writer = false;
        req.base_contract = true;
        req.dispose_interface = true;
        req.name = "Dispose";
        req.receiver = typed::io_record::stream_reader;
        req.signature = {{}, {}, true};
        index_->stream_reader_dispose = std::make_unique<typed::LinkedStreamText>(view, tok, req);
        charged_bytes += index_->stream_reader_dispose->bytes();
    }
    if (!index_->stream_writer_dispose) {
        const uint32_t tok = find_dispose(tw.type_rid);
        if (!tok) return false;
        typed::LinkedStreamText::Request req;
        req.token = member;
        req.writer = true;
        req.base_contract = true;
        req.dispose_interface = true;
        req.name = "Dispose";
        req.receiver = typed::io_record::stream_writer;
        req.signature = {{}, {}, true};
        index_->stream_writer_dispose = std::make_unique<typed::LinkedStreamText>(view, tok, req);
        charged_bytes += index_->stream_writer_dispose->bytes();
    }
    index_->stream_text_dispose_sites.emplace(
        std::make_pair(&source.image, member),
        std::make_pair(index_->stream_reader_dispose.get(), index_->stream_writer_dispose.get()));
    return true;
}

#include "vm/typed/registered_generic.inc"

const typed::LinkedTypeQuery* ManagedCalls::type_query(const Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto it = index_->type_query_sites.find({&source, token});
    return it == index_->type_query_sites.end() ? nullptr : it->second;
}

const typed::LinkedTypeQuery* ManagedCalls::bind_type_query(
        const typed::Module& source, uint32_t token, bool instance) {
    using Entry = typed::LinkedTypeQuery::Entry;
    if (const auto* bound = type_query(source.image, token)) {
        if (bound->instance() != instance) throw ParseError{5, 0, "invalid generic type query opcode"};
        return bound;
    }
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
            return image->assembly_name == "System.Private.CoreLib";
        })) return nullptr;
    MemberIdentity ref;
    constexpr std::string_view facade =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    auto member = token;
    if (token >> 24 == 43) {
        const auto coded = source.tables.get(43, token & 0xffffffu, 0);
        if (!(coded & 1u)) return nullptr;
        member = 0x0a000000u | (coded >> 1);
    }
    if (metadata::read_member_identity(source.pe, source.tables, member, ref) ||
        (ref.assembly != facade && ref.assembly != core_identity)) return nullptr;
    Entry which;
    typed::Shape shape(source, source.tables.blob(source.tables.get(10, member & 0xffffffu, 2)));
    if (ref.type == "System.Reflection.MethodInfo" && ref.name == "CreateDelegate") {
        if (!instance) throw ParseError{5, 0, "invalid method delegate opcode"};
        if (token != member) {
            if (shape.end({0x30,1,0,0x1e,0})) which = Entry::GenericMethod;
            else if (shape.end({0x30,1,1,0x1e,0,0x1c})) which = Entry::BoundGenericMethod;
            else throw ParseError{5, 0, "invalid generic delegate factory signature"};
        } else {
            const bool supplied = shape.take({0x20,2});
            if ((!supplied && !shape.take({0x20,1})) || !shape.take({0x12}) || !shape.runtime("Delegate") ||
                !shape.take({0x12}) || !shape.runtime("Type") || (supplied && !shape.take({0x1c})) || !shape.end())
                throw ParseError{5, 0, "invalid delegate factory signature"};
            which = supplied ? Entry::BoundMethod : Entry::Method;
        }
    } else if (member != token) return nullptr;
    else if (ref.type == "System.Nullable" && ref.name == "GetUnderlyingType") {
        if (instance || !shape.take({0,1,0x12}) || !shape.runtime("Type") ||
            !shape.take({0x12}) || !shape.runtime("Type") || !shape.end())
            throw ParseError{5, 0, "invalid Nullable type query signature"};
        which = Entry::Underlying;
    } else if (instance && ref.type == "System.Reflection.MethodInfo" &&
               (ref.name == "MakeGenericMethod" || ref.name == "GetGenericMethodDefinition")) {
        const bool create = ref.name == "MakeGenericMethod";
        if (!(create ? shape.take({0x20,1,0x12}) : shape.take({0x20,0,0x12})) ||
            !shape.runtime("MethodInfo", "System.Reflection") ||
            (create && (!shape.take({0x1d,0x12}) || !shape.runtime("Type"))) || !shape.end())
            throw ParseError{5, 0, "invalid generic method construction signature"};
        which = create ? Entry::ConstructMethod : Entry::MethodDefinition;
    } else if (instance && ref.type == "System.Reflection.MethodBase" &&
               (ref.name == "get_IsGenericMethod" || ref.name == "get_IsGenericMethodDefinition" ||
                ref.name == "get_IsConstructedGenericMethod")) {
        if (!shape.end({0x20,0,2})) throw ParseError{5, 0, "invalid generic method flag signature"};
        which = ref.name == "get_IsGenericMethod" ? Entry::MethodGeneric :
                ref.name == "get_IsGenericMethodDefinition" ? Entry::MethodGenericDefinition : Entry::MethodConstructed;
    } else if (instance && ref.name == "GetGenericArguments" &&
               (ref.type == "System.Reflection.MethodBase" || ref.type == "System.Reflection.MethodInfo")) {
        if (!shape.take({0x20,0,0x1d,0x12}) || !shape.runtime("Type") || !shape.end())
            throw ParseError{5, 0, "invalid method arguments signature"};
        which = ref.type == "System.Reflection.MethodBase" ? Entry::MethodArguments : Entry::InfoArguments;
    } else if (instance && ref.type == "System.Reflection.MemberInfo" && ref.name == "get_MetadataToken") {
        if (!shape.end({0x20,0,8})) throw ParseError{5, 0, "invalid metadata token signature"};
        which = Entry::MetadataToken;
    } else if (instance && (ref.type == "System.Reflection.MemberInfo" || ref.type == "System.Type") &&
               ref.name == "get_DeclaringType") {
        if (!shape.take({0x20,0,0x12}) || !shape.runtime("Type") || !shape.end())
            throw ParseError{5, 0, "invalid declaring type signature"};
        which = ref.type == "System.Type" ? Entry::Declaring : Entry::MemberDeclaring;
    } else if (ref.type == "System.Type" && instance) {
        if (ref.name == "GetType") {
            if (!shape.take({0x20, 0, 0x12}) || !shape.runtime("Type") || !shape.end()) return nullptr;
            which = Entry::TypeGetType;
        } else if (ref.name == "GetField") {
            const bool flags = shape.take({0x20, 2});
            if ((!flags && !shape.take({0x20, 1})) ||
                !shape.take({0x12}) || !shape.runtime("FieldInfo", "System.Reflection") ||
                !shape.take({14}) ||
                (flags && (!shape.take({0x11}) || !shape.runtime("BindingFlags", "System.Reflection"))) ||
                !shape.end()) return nullptr;
            which = flags ? Entry::FindFieldFlags : Entry::FindField;
        } else if (ref.name == "GetFields") {
            const bool flags = shape.take({0x20, 1});
            if ((!flags && !shape.take({0x20, 0})) ||
                !shape.take({0x1d, 0x12}) || !shape.runtime("FieldInfo", "System.Reflection") ||
                (flags && (!shape.take({0x11}) || !shape.runtime("BindingFlags", "System.Reflection"))) ||
                !shape.end()) return nullptr;
            which = flags ? Entry::FindFieldsFlags : Entry::FindFields;
        } else if (ref.name == "GetProperty") {
            const bool result = shape.take({0x20, 3});
            if ((!result && !shape.take({0x20, 2})) ||
                !shape.take({0x12}) || !shape.runtime("PropertyInfo", "System.Reflection") ||
                !shape.take({14}) || (result && (!shape.take({0x12}) || !shape.runtime("Type"))) ||
                !shape.take({0x1d, 0x12}) || !shape.runtime("Type") || !shape.end()) return nullptr;
            which = result ? Entry::FindTypedProperty : Entry::FindProperty;
        } else if (ref.name == "GetMethod" || ref.name == "GetConstructor") {
            const bool ctor = ref.name == "GetConstructor";
            if (ctor) {
                const bool flags = shape.take({0x20, 2});
                if ((!flags && !shape.take({0x20, 1})) ||
                    !shape.take({0x12}) || !shape.runtime("ConstructorInfo", "System.Reflection") ||
                    (flags && (!shape.take({0x11}) || !shape.runtime("BindingFlags", "System.Reflection"))) ||
                    !shape.take({0x1d,0x12}) || !shape.runtime("Type") || !shape.end()) return nullptr;
                which = flags ? Entry::FindConstructorFlags : Entry::FindConstructor;
            } else {
                const bool seven = shape.take({0x20, 7});
                const bool six = !seven && shape.take({0x20, 6});
                const bool four = !seven && !six && shape.take({0x20, 4});
                const bool three = !seven && !six && !four && shape.take({0x20, 3});
                const bool two = !seven && !six && !four && !three && shape.take({0x20, 2});
                if ((!seven && !six && !four && !three && !two) ||
                    !shape.take({0x12}) || !shape.runtime("MethodInfo", "System.Reflection") ||
                    !shape.take({14})) return nullptr;
                // Three-parameter overloads split on I4 (genericParameterCount) vs BindingFlags.
                // Four-parameter overloads split on BindingFlags vs Type[] + ParameterModifier[].
                const bool count = !two && shape.take({8});
                if ((seven || six || four) && !count) return nullptr;
                const bool flags = seven || six || (three && !count) ||
                    (four && shape.take({0x11}) && shape.runtime("BindingFlags", "System.Reflection"));
                if ((seven || six || (three && !count)) &&
                    (!shape.take({0x11}) || !shape.runtime("BindingFlags", "System.Reflection"))) return nullptr;
                if ((seven || six) && (!shape.take({0x12}) || !shape.runtime("Binder", "System.Reflection")))
                    return nullptr;
                if (seven && (!shape.take({0x11}) || !shape.runtime("CallingConventions", "System.Reflection")))
                    return nullptr;
                if (!shape.take({0x1d, 0x12}) || !shape.runtime("Type")) return nullptr;
                const bool modifiers = seven || six || (four && !flags);
                if (modifiers && (!shape.take({0x1d, 0x11}) || !shape.runtime("ParameterModifier", "System.Reflection")))
                    return nullptr;
                if (!shape.end()) return nullptr;
                which = seven ? Entry::FindMethodCountConvention :
                        six ? Entry::FindMethodCountBinder :
                        count ? (flags ? Entry::FindMethodCountFlags :
                                 modifiers ? Entry::FindMethodCountModifiers : Entry::FindMethodCount) :
                        flags ? Entry::FindMethodFlags : Entry::FindMethod;
            }
        } else if (ref.name == "get_Namespace") {
            if (!shape.end({0x20,0,14})) throw ParseError{5, 0, "invalid namespace signature"};
            // The historical property projection is retained for partial catalogs.
            if (ref.assembly == facade &&
                std::none_of(images_.begin(), images_.end(), [](const Image* image) {
                    return image->assembly_name == "System.Runtime";
                })) return nullptr;
            which = Entry::Namespace;
        } else if (ref.name == "get_DeclaringMethod") {
            if (!shape.take({0x20,0,0x12}) || !shape.runtime("MethodBase", "System.Reflection") || !shape.end())
                throw ParseError{5, 0, "invalid generic declaring method signature"};
            which = Entry::DeclaringMethod;
        } else if (ref.name == "get_IsGenericMethodParameter" || ref.name == "get_IsGenericTypeParameter") {
            if (!shape.end({0x20,0,2})) throw ParseError{5, 0, "invalid generic parameter kind signature"};
            which = ref.name == "get_IsGenericMethodParameter" ? Entry::MethodParameter : Entry::TypeParameter;
        } else if (ref.name == "get_GenericParameterPosition") {
            if (!shape.end({0x20,0,8})) throw ParseError{5, 0, "invalid generic position signature"};
            which = Entry::Position;
        } else if (ref.name == "get_IsGenericParameter" || ref.name == "get_ContainsGenericParameters") {
            if (!shape.end({0x20,0,2})) throw ParseError{5, 0, "invalid generic parameter signature"};
            which = ref.name == "get_IsGenericParameter" ? Entry::Parameter : Entry::Contains;
        } else if (ref.name == "MakeGenericType") {
            if (!shape.take({0x20,1,0x12}) || !shape.runtime("Type") || !shape.take({0x1d,0x12}) ||
                !shape.runtime("Type") || !shape.end())
                throw ParseError{5, 0, "invalid generic construction signature"};
            which = Entry::Construct;
        } else if (ref.name == "GetGenericTypeDefinition") {
            if (!shape.take({0x20,0,0x12}) || !shape.runtime("Type") || !shape.end())
                throw ParseError{5, 0, "invalid generic definition signature"};
            which = Entry::Definition;
        } else if (ref.name == "GetGenericArguments" || ref.name == "get_GenericTypeArguments" ||
                   ref.name == "GetGenericParameterConstraints") {
            if (!shape.take({0x20,0,0x1d,0x12}) || !shape.runtime("Type") || !shape.end())
                throw ParseError{5, 0, "invalid generic arguments signature"};
            which = ref.name == "GetGenericArguments" ? Entry::Arguments :
                    ref.name == "GetGenericParameterConstraints" ? Entry::Constraints : Entry::ArgumentProperty;
        } else if (ref.name == "get_IsGenericType" || ref.name == "get_IsGenericTypeDefinition") {
            if (!shape.end({0x20,0,2})) throw ParseError{5, 0, "invalid generic type flag signature"};
            which = ref.name == "get_IsGenericType" ? Entry::IsGeneric : Entry::IsDefinition;
        } else return nullptr;
    } else return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);
    const auto target = index_->catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index_->modules.at(target.module);
    if (core.identity != core_identity) throw ParseError{4, 0, "invalid generic query assembly"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), member, core.signatures(), index_->catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid) throw ParseError{4, 0, "invalid generic query declaration"};
    auto& graph = index_->type_queries[which];
    if (!graph) graph = std::make_unique<typed::LinkedTypeQuery>(core.view(), slot.method_token, which);
    index_->type_query_sites.emplace(std::make_pair(&source.image, token), graph.get());
    return graph.get();
}

const typed::LinkedCtorInvoke* ManagedCalls::ctor_invoke(const Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto it = index_->ctor_invoke_sites.find({&source, token});
    return it == index_->ctor_invoke_sites.end() ? nullptr : it->second;
}

const typed::LinkedCtorInvoke* ManagedCalls::bind_ctor_invoke(
        const typed::Module& source, uint32_t token, bool instance) {
    using Entry = typed::LinkedCtorInvoke::Entry;
    using Kind = typed::Kind;
    using E = metadata::ElementType;
    if (const auto* bound = ctor_invoke(source.image, token)) {
        if (bound->instance() != instance) throw ParseError{5, 0, "invalid constructor reflection opcode"};
        return bound;
    }
    uint32_t member = token;
    if ((token >> 24) == 43) {
        const auto row = token & 0xffffffu;
        if (!row || row > source.tables.count(43)) return nullptr;
        const auto coded = source.tables.get(43, row, 0);
        if (!(coded & 1u)) return nullptr;
        member = 0x0a000000u | (coded >> 1);
    } else if ((token >> 24) != 10) {
        return nullptr;
    }
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, member, ref) ||
        (ref.assembly != runtime_identity && ref.assembly != core_identity)) return nullptr;
    typed::Shape shape(source, source.tables.blob(source.tables.get(10, member & 0xffffffu, 2)));
    Entry which{};
    typed::Type generic_result{};
    uint32_t generic_type_id = 0;
    bool allow_missing_corelib = false;

    if (token != member) {
        if (ref.type != "System.Activator" || ref.name != "CreateInstance" ||
            !shape.end({0x10, 1, 0, 0x1e, 0})) return nullptr;
        if (instance) throw ParseError{5, 0, "invalid Activator.CreateInstance<T> opcode"};
        which = Entry::ActivatorGenericT;
        const auto spec = metadata::read_method_spec(source.pe, source.tables, token, {});
        if (spec.arguments.size() != 1) throw ParseError{5, 0, "invalid Activator.CreateInstance<T> arity"};
        const auto& arg = spec.arguments[0];
        switch (arg.kind) {
        case E::Boolean: generic_result = {Kind::I32}; generic_type_id = static_cast<uint32_t>(Kind::Boolean); break;
        case E::Char:    generic_result = {Kind::I32}; generic_type_id = static_cast<uint32_t>(Kind::Character); break;
        case E::I1:      generic_result = {Kind::I32}; generic_type_id = static_cast<uint32_t>(Kind::I8); break;
        case E::U1:      generic_result = {Kind::I32}; generic_type_id = static_cast<uint32_t>(Kind::U8); break;
        case E::I2:      generic_result = {Kind::I32}; generic_type_id = static_cast<uint32_t>(Kind::I16); break;
        case E::U2:      generic_result = {Kind::I32}; generic_type_id = static_cast<uint32_t>(Kind::U16); break;
        case E::I4:      generic_result = {Kind::I32}; generic_type_id = static_cast<uint32_t>(Kind::I32); break;
        case E::U4:      generic_result = {Kind::I32}; generic_type_id = static_cast<uint32_t>(Kind::U32); break;
        case E::I8:      generic_result = {Kind::I64}; generic_type_id = static_cast<uint32_t>(Kind::I64); break;
        case E::U8:      generic_result = {Kind::I64}; generic_type_id = static_cast<uint32_t>(Kind::U64); break;
        case E::R4:      generic_result = {Kind::F32}; generic_type_id = static_cast<uint32_t>(Kind::F32); break;
        case E::R8:      generic_result = {Kind::F64}; generic_type_id = static_cast<uint32_t>(Kind::F64); break;
        case E::String:  generic_result = {Kind::String}; generic_type_id = static_cast<uint32_t>(Kind::String); break;
        case E::Object:  generic_result = {Kind::Object}; generic_type_id = static_cast<uint32_t>(Kind::Object); break;
        case E::Class: {
            const uint32_t tok = arg.type_token;
            if ((tok >> 24) == 2 && source.classes.count(tok)) {
                generic_result = {Kind::Object, tok};
                generic_type_id = tok;
            } else if ((tok >> 24) == 1) {
                generic_result = {Kind::Object, tok};
                generic_type_id = tok;
            } else {
                throw ParseError{5, arg.file_offset, "unsupported Activator.CreateInstance<T> class argument"};
            }
            break;
        }
        case E::ValueType: {
            const uint32_t tok = arg.type_token;
            if ((tok >> 24) == 2 && source.classes.count(tok)) {
                generic_result = source.type(tok);
                generic_type_id = tok;
            } else if ((tok >> 24) == 1) {
                const uint32_t rid = tok & 0xffffffu;
                if (typed::runtime_type(source, rid, "Decimal")) {
                    generic_result = {Kind::Decimal}; generic_type_id = static_cast<uint32_t>(Kind::Decimal);
                } else if (typed::runtime_type(source, rid, "DateTime")) {
                    generic_result = {Kind::DateTime}; generic_type_id = static_cast<uint32_t>(Kind::DateTime);
                } else if (typed::runtime_type(source, rid, "TimeSpan")) {
                    generic_result = {Kind::TimeSpan}; generic_type_id = static_cast<uint32_t>(Kind::TimeSpan);
                } else {
                    generic_result = {Kind::Struct, tok};
                    generic_type_id = tok;
                }
            } else {
                throw ParseError{5, arg.file_offset, "unsupported Activator.CreateInstance<T> value argument"};
            }
            break;
        }
        default:
            throw ParseError{5, arg.file_offset, "unsupported Activator.CreateInstance<T> type argument"};
        }
    } else if (ref.type == "System.Type" && ref.name == "GetConstructor") {
        if (!instance) return nullptr;
        if (shape.take({0x20, 1, 0x12}) && shape.runtime("ConstructorInfo", "System.Reflection") &&
            shape.take({0x1d, 0x12}) && shape.runtime("Type") && shape.end()) {
            which = Entry::GetConstructor1;
        } else {
            typed::Shape s2(source, source.tables.blob(source.tables.get(10, member & 0xffffffu, 2)));
            typed::Shape s4(source, source.tables.blob(source.tables.get(10, member & 0xffffffu, 2)));
            typed::Shape s5(source, source.tables.blob(source.tables.get(10, member & 0xffffffu, 2)));
            if (s2.take({0x20, 2, 0x12}) && s2.runtime("ConstructorInfo", "System.Reflection") &&
                s2.take({0x11}) && s2.runtime("BindingFlags", "System.Reflection") &&
                s2.take({0x1d, 0x12}) && s2.runtime("Type") && s2.end()) {
                which = Entry::GetConstructor2;
            } else if (s4.take({0x20, 4, 0x12}) && s4.runtime("ConstructorInfo", "System.Reflection") &&
                       s4.take({0x11}) && s4.runtime("BindingFlags", "System.Reflection") &&
                       s4.take({0x12}) && s4.runtime("Binder", "System.Reflection") &&
                       s4.take({0x1d, 0x12}) && s4.runtime("Type") &&
                       s4.take({0x1d, 0x11}) && s4.runtime("ParameterModifier", "System.Reflection") && s4.end()) {
                which = Entry::GetConstructor4;
            } else if (s5.take({0x20, 5, 0x12}) && s5.runtime("ConstructorInfo", "System.Reflection") &&
                       s5.take({0x11}) && s5.runtime("BindingFlags", "System.Reflection") &&
                       s5.take({0x12}) && s5.runtime("Binder", "System.Reflection") &&
                       s5.take({0x11}) && s5.runtime("CallingConventions", "System.Reflection") &&
                       s5.take({0x1d, 0x12}) && s5.runtime("Type") &&
                       s5.take({0x1d, 0x11}) && s5.runtime("ParameterModifier", "System.Reflection") && s5.end()) {
                which = Entry::GetConstructor5;
            } else return nullptr;
        }
    } else if (ref.type == "System.Type" && ref.name == "GetConstructors") {
        if (!instance) return nullptr;
        if (shape.take({0x20, 0, 0x1d, 0x12}) && shape.runtime("ConstructorInfo", "System.Reflection") && shape.end()) {
            which = Entry::GetConstructors0;
            allow_missing_corelib = true;
        } else {
            typed::Shape s1(source, source.tables.blob(source.tables.get(10, member & 0xffffffu, 2)));
            if (s1.take({0x20, 1, 0x1d, 0x12}) && s1.runtime("ConstructorInfo", "System.Reflection") &&
                s1.take({0x11}) && s1.runtime("BindingFlags", "System.Reflection") && s1.end()) {
                which = Entry::GetConstructors1;
                allow_missing_corelib = true;
            } else return nullptr;
        }
    } else if (ref.type == "System.Reflection.ConstructorInfo" && ref.name == "Invoke") {
        if (!instance) return nullptr;
        if (shape.end({0x20, 1, 0x1c, 0x1d, 0x1c})) {
            which = Entry::CtorInvoke1;
        } else {
            typed::Shape s4(source, source.tables.blob(source.tables.get(10, member & 0xffffffu, 2)));
            if (s4.take({0x20, 4, 0x1c, 0x11}) && s4.runtime("BindingFlags", "System.Reflection") &&
                s4.take({0x12}) && s4.runtime("Binder", "System.Reflection") &&
                s4.take({0x1d, 0x1c, 0x12}) && s4.runtime("CultureInfo", "System.Globalization") && s4.end()) {
                which = Entry::CtorInvoke4;
            } else return nullptr;
        }
    } else if (ref.type == "System.Activator" && ref.name == "CreateInstance") {
        if (instance) return nullptr;
        const auto blob = source.tables.blob(source.tables.get(10, member & 0xffffffu, 2));
        typed::Shape s1(source, blob), s2b(source, blob), s2a(source, blob), s5(source, blob), s6(source, blob);
        if (s1.take({0, 1, 0x1c, 0x12}) && s1.runtime("Type") && s1.end()) {
            which = Entry::ActivatorType;
        } else if (s2b.take({0, 2, 0x1c, 0x12}) && s2b.runtime("Type") && s2b.end({2})) {
            which = Entry::ActivatorTypeBool;
        } else if (s2a.take({0, 2, 0x1c, 0x12}) && s2a.runtime("Type") && s2a.end({0x1d, 0x1c})) {
            which = Entry::ActivatorTypeArgs;
        } else if (s5.take({0, 5, 0x1c, 0x12}) && s5.runtime("Type") &&
                   s5.take({0x11}) && s5.runtime("BindingFlags", "System.Reflection") &&
                   s5.take({0x12}) && s5.runtime("Binder", "System.Reflection") &&
                   s5.take({0x1d, 0x1c, 0x12}) && s5.runtime("CultureInfo", "System.Globalization") && s5.end()) {
            which = Entry::ActivatorType5;
        } else if (s6.take({0, 6, 0x1c, 0x12}) && s6.runtime("Type") &&
                   s6.take({0x11}) && s6.runtime("BindingFlags", "System.Reflection") &&
                   s6.take({0x12}) && s6.runtime("Binder", "System.Reflection") &&
                   s6.take({0x1d, 0x1c, 0x12}) && s6.runtime("CultureInfo", "System.Globalization") &&
                   s6.end({0x1d, 0x1c})) {
            which = Entry::ActivatorType6;
        } else return nullptr;
    } else {
        return nullptr;
    }

    const bool has_corelib = std::any_of(images_.begin(), images_.end(), [](const Image* img) {
        return img->assembly_name == "System.Private.CoreLib";
    });
    const bool has_runtime = std::any_of(images_.begin(), images_.end(), [](const Image* img) {
        return img->assembly_name == "System.Runtime";
    });
    if (allow_missing_corelib && !has_corelib && (ref.assembly != runtime_identity || !has_runtime))
        return nullptr;
    if (!has_corelib)
        throw ParseError{4, 0, "constructor reflection requires System.Private.CoreLib"};
    if (ref.assembly == runtime_identity && !has_runtime)
        throw ParseError{4, 0, "constructor reflection requires System.Runtime"};

    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);
    const auto target = index_->catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index_->modules.at(target.module);
    if (core.identity != core_identity || core.module_init || &core.image == &source.image)
        throw ParseError{4, 0, "invalid constructor reflection assembly"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), member, core.signatures(), index_->catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid constructor reflection declaration"};

    const typed::LinkedCtorInvoke* bound = nullptr;
    if (which == Entry::ActivatorGenericT) {
        auto graph = std::make_unique<typed::LinkedCtorInvoke>(
            core.view(), slot.method_token, which, generic_result, generic_type_id);
        bound = index_->ctor_invoke_generics.emplace(std::make_pair(&source.image, token),
                                                     std::move(graph)).first->second.get();
    } else {
        auto& graph = index_->ctor_invokes[which];
        if (!graph) graph = std::make_unique<typed::LinkedCtorInvoke>(core.view(), slot.method_token, which);
        bound = graph.get();
    }
    index_->ctor_invoke_sites.emplace(std::make_pair(&source.image, token), bound);
    return bound;
}

const typed::LinkedStringSlice* ManagedCalls::string_slice(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->string_slice_sites.find({&source, member});
    return it == index_->string_slice_sites.end() ? nullptr : it->second;
}

const typed::LinkedStringSlice* ManagedCalls::bind_string_slice(const typed::Module& source, uint32_t token) {
    if (const auto* bound = string_slice(source.image, token)) return bound;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        (ref.assembly != runtime_identity && ref.assembly != core_identity) || ref.type != "System.String")
        throw ParseError{5, 0, "invalid string slice reference"};
    const bool slice = (ref.name == "Substring" || ref.name == "Remove") &&
                       (ref.signature == Tags{0x20, 1, 14, 8} || ref.signature == Tags{0x20, 2, 14, 8, 8});
    const bool pad = (ref.name == "PadLeft" || ref.name == "PadRight") &&
                     (ref.signature == Tags{0x20, 1, 14, 8} || ref.signature == Tags{0x20, 2, 14, 8, 3});
    if (!slice && !pad) throw ParseError{5, 0, "invalid string slice reference"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.catalog.has_simple_name("System.Private.CoreLib") ||
        (ref.assembly == runtime_identity && !index.catalog.has_simple_name("System.Runtime"))) return nullptr;
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity) throw ParseError{5, 0, "invalid string slice assembly"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid) throw ParseError{5, 0, "invalid string slice declaration"};
    auto& graph = index.string_slices[slot.method_token];
    if (!graph) graph = std::make_unique<typed::LinkedStringSlice>(core.view(), slot.method_token);
    if (graph->target().name != ref.name || graph->target().parameter_count != ref.signature[1])
        throw ParseError{5, 0, "conflicting string slice declaration"};
    index.string_slice_sites.emplace(std::make_pair(&source.image, token), graph.get());
    return graph.get();
}

const typed::LinkedStringCasing* ManagedCalls::string_casing(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->string_casing_sites.find({&source, member});
    return it == index_->string_casing_sites.end() ? nullptr : it->second;
}

const typed::LinkedStringCasing* ManagedCalls::bind_string_casing(const typed::Module& source, uint32_t token) {
    if (const auto* bound = string_casing(source.image, token)) return bound;
    MemberIdentity ref;
    if ((token >> 24) != 10 || metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        (ref.assembly != runtime_identity && ref.assembly != core_identity) || ref.type != "System.String" ||
        ref.signature.size() < 3)
        throw ParseError{5, 0, "invalid string casing reference"};
    const bool known = ref.name == "ToLowerInvariant" || ref.name == "ToUpperInvariant" ||
                       ref.name == "Equals" || ref.name == "Compare" ||
                       ref.name == "StartsWith" || ref.name == "EndsWith" ||
                       ref.name == "Contains" || ref.name == "IndexOf" || ref.name == "LastIndexOf";
    if (!known) throw ParseError{5, 0, "invalid string casing reference"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const bool has_core = index.catalog.has_simple_name("System.Private.CoreLib");
    const bool has_runtime = index.catalog.has_simple_name("System.Runtime");
    if (!has_core && !has_runtime) return nullptr;
    if (!has_core) throw ParseError{5, 0, "string casing requires System.Private.CoreLib"};
    if (ref.assembly == runtime_identity && !has_runtime)
        throw ParseError{5, 0, "string casing requires System.Runtime"};
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || core.module_init || &core.image == &source.image)
        throw ParseError{5, 0, "invalid string casing assembly"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid)
        throw ParseError{5, 0, "invalid string casing declaration"};
    auto& graph = index.string_casings[slot.method_token];
    if (!graph) graph = std::make_unique<typed::LinkedStringCasing>(core.view(), slot.method_token);
    if (graph->target().name != ref.name || graph->parameter_count() != ref.signature[1] ||
        graph->is_instance() != ((ref.signature[0] & 0x20u) != 0))
        throw ParseError{5, 0, "conflicting string casing declaration"};
    index.string_casing_sites.emplace(std::make_pair(&source.image, token), graph.get());
    return graph.get();
}

const typed::LinkedMathHelpers* ManagedCalls::math_helpers(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->math_helpers_sites.find({&source, member});
    return it == index_->math_helpers_sites.end() ? nullptr : it->second;
}

const typed::LinkedMathHelpers* ManagedCalls::bind_math_helpers(const typed::Module& source, uint32_t token) {
    if (const auto* bound = math_helpers(source.image, token)) return bound;
    MemberIdentity ref;
    if (token >> 24 != 10 || metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        (ref.assembly != runtime_identity && ref.assembly != core_identity) ||
        (ref.name != "DivRem" && ref.name != "BigMul" && ref.name != "FusedMultiplyAdd"))
        throw ParseError{5, 0, "invalid Math helper reference"};
    // Pure standalone bare loads (neither System.Runtime nor System.Private.CoreLib
    // registered) keep legacy standalone behavior. Once either framework assembly is
    // registered, require complete, authentic CoreLib (+ forwarding Runtime) with zero fallback.
    const bool has_framework = std::any_of(images_.begin(), images_.end(), [](const Image* img) {
        return img->assembly_name == "System.Runtime" || img->assembly_name == "System.Private.CoreLib";
    });
    if (!has_framework) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    size_t core_count = 0;
    size_t runtime_count = 0;
    const Module* core_entry = nullptr;
    const Module* runtime_entry = nullptr;
    for (const auto& entry : index.modules) {
        if (entry->image.assembly_name == "System.Private.CoreLib") {
            ++core_count;
            core_entry = entry.get();
        } else if (entry->image.assembly_name == "System.Runtime") {
            ++runtime_count;
            runtime_entry = entry.get();
        }
    }
    if (core_count != 1u || !core_entry || core_entry->identity != core_identity || core_entry->module_init)
        throw ParseError{5, 0, "invalid or missing System.Private.CoreLib for Math helpers"};
    if (runtime_count > 1u || (runtime_entry && (runtime_entry->identity != runtime_identity || runtime_entry->module_init)))
        throw ParseError{5, 0, "invalid System.Runtime for Math helpers"};
    if (ref.assembly == runtime_identity && runtime_count != 1u)
        throw ParseError{5, 0, "missing System.Runtime facade for Math helpers"};
    const auto from_it = index.by_image.find(&source.image);
    if (from_it == index.by_image.end()) throw ParseError{5, 0, "unregistered caller for Math helpers"};
    const auto& from = *from_it->second;
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (&core != core_entry || core.identity != core_identity)
        throw ParseError{5, 0, "invalid Math helper target assembly"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1u || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid)
        throw ParseError{5, 0, "invalid Math helper declaration"};
    // Primitive DivRem and FMA enter the same CoreLib graph through the
    // facade. Check its shared Math owners even for primitive entry points.
    if (ref.assembly == runtime_identity) {
        for (const auto name : {"System.Math", "System.MathF", "System.ValueTuple`2"}) {
            if (index.catalog.resolve(runtime_identity, name).module != core.index)
                throw ParseError{5, 0, "invalid Math helper forwarder"};
        }
    }
    if (!index.math_helpers_program) {
        index.math_helpers_program = typed::LinkedMathHelpers::compile_program(core.view());
    }
    auto& graph = index.math_helpers_entries[slot.method_token];
    if (!graph) {
        graph = std::make_unique<typed::LinkedMathHelpers>(index.math_helpers_program, slot.method_token);
    }
    if (graph->target().name != ref.name || graph->target().parameter_count != ref.signature[1])
        throw ParseError{5, 0, "conflicting Math helper declaration"};
    index.math_helpers_sites.emplace(std::make_pair(&source.image, token), graph.get());
    return graph.get();
}

const typed::LinkedBitArray* ManagedCalls::bit_array(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->bit_array_sites.find({&source, member});
    return it == index_->bit_array_sites.end() ? nullptr : it->second;
}

const typed::LinkedBitArray* ManagedCalls::bind_bit_array(const typed::Module& source, uint32_t token) {
    if (const auto* bound = bit_array(source.image, token)) return bound;
    constexpr std::string_view collections_identity =
        "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        ref.assembly != collections_identity || ref.type != "System.Collections.BitArray" ||
        ref.name == "GetEnumerator")
        return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const bool has_col = index.catalog.has_simple_name("System.Collections");
    const bool has_core = index.catalog.has_simple_name("System.Private.CoreLib");
    const bool has_rt = index.catalog.has_simple_name("System.Runtime");
    if (!has_col && !has_core && !has_rt) return nullptr;
    const auto& from = *index.by_image.at(&source.image);
    // Authenticate System.Runtime, System.Collections -> ExportedType forwarder -> CoreLib.
    const auto rt_obj = index.catalog.resolve(runtime_identity, "System.Object");
    const auto target = index.catalog.resolve(collections_identity, "System.Collections.BitArray");
    const auto& core = *index.modules.at(target.module);
    if (target.module != rt_obj.module || core.identity != core_identity || core.module_init ||
        &source.image == &core.image)
        throw ParseError{4, 0, "invalid BitArray assembly"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    const uint32_t ba_type = 0x02000000u | target.type_rid;
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != ba_type ||
        slot.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid BitArray declaration"};
    if (!index.bit_array_program) index.bit_array_program = typed::LinkedBitArray::compile(core.view(), ba_type);
    auto& graph = index.bit_arrays[slot.method_token];
    if (!graph) graph = std::make_unique<typed::LinkedBitArray>(index.bit_array_program, slot.method_token);
    if (graph->target().name != ref.name)
        throw ParseError{5, 0, "conflicting BitArray declaration"};
    index.bit_array_sites.emplace(std::make_pair(&source.image, token), graph.get());
    return graph.get();
}

bool ManagedCalls::has_interlocked_platform() const {
    if (index_) {
        return index_->catalog.has_simple_name("System.Private.CoreLib") ||
               index_->catalog.has_simple_name("System.Threading");
    }
    for (const auto* image : images_) {
        if (!image) continue;
        try {
            const metadata::PeView pe(image->bytes);
            const metadata::Tables tables(pe);
            if (tables.count(32) == 1) {
                const auto name = tables.string(tables.get(32, 1, 7));
                if (name == "System.Private.CoreLib" || name == "System.Threading") return true;
            }
        } catch (...) {
            continue;
        }
    }
    return false;
}

bool ManagedCalls::is_interlocked_candidate(const typed::Module& source, uint32_t token) const {
    uint32_t member = token;
    if ((token >> 24) == 43) {
        const auto row = token & 0xffffffu;
        if (!row || row > source.tables.count(43)) return false;
        const auto coded = source.tables.get(43, row, 0);
        if (!(coded & 1u)) return false;
        member = 0x0a000000u | (coded >> 1);
    }
    if ((member >> 24) != 10) return false;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, member, ref)) return false;
    return typed::LinkedInterlocked::candidate(ref.assembly, ref.type, ref.name);
}

const typed::LinkedInterlocked* ManagedCalls::interlocked(const Image& source, uint32_t token,
                                                          const typed::Call& call) const {
    if (!index_) return nullptr;
    const auto found = index_->interlocked_sites.find(Index::interlocked_key(source, token, call));
    return found == index_->interlocked_sites.end() ? nullptr : found->second.get();
}

const typed::LinkedInterlocked* ManagedCalls::bind_interlocked(const typed::Module& source, uint32_t token,
                                                               const typed::Call& call) {
    if (const auto* cached = interlocked(source.image, token, call)) return cached;
    const bool generic = (token >> 24) == 43;
    uint32_t member = token;
    if (generic) {
        const auto row = token & 0xffffffu;
        if (!row || row > source.tables.count(43)) return nullptr;
        const auto coded = source.tables.get(43, row, 0);
        if (!(coded & 1u)) return nullptr;
        member = 0x0a000000u | (coded >> 1);
    }
    if ((member >> 24) != 10) return nullptr;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, member, ref) ||
        !typed::LinkedInterlocked::candidate(ref.assembly, ref.type, ref.name))
        return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const bool has_core = index.catalog.has_simple_name("System.Private.CoreLib");
    const bool has_threading = index.catalog.has_simple_name("System.Threading");
    if (!has_core && !has_threading) return nullptr;
    if (!has_core || !has_threading)
        throw ParseError{5, 0, "incomplete Interlocked/Volatile framework"};
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    try {
        index.require_runtime_provider(core, ref);
    } catch (const ParseError& err) {
        throw ParseError{5, err.offset, err.reason};
    }
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), member, core.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid || &core.image == &source.image)
        throw ParseError{5, 0, "invalid Interlocked/Volatile declaration"};
    if (!index.interlocked_graph)
        index.interlocked_graph = std::make_shared<typed::LinkedInterlocked::Graph>(core.view());
    const auto routine = index.interlocked_graph->call(slot.method_token);
    if (routine == typed::LinkedInterlocked::Routine::Unsupported ||
        index.interlocked_graph->body(routine).method->name != ref.name)
        throw ParseError{5, 0, "mismatched Interlocked/Volatile overload"};
    typed::LinkedInterlocked::GenericArg gen{};
    if (generic) {
        typed::Type concrete = call.signature.result.kind != typed::Kind::Void
            ? call.signature.result
            : (call.signature.parameters.size() >= 2 ? call.signature.parameters[1] : typed::Type{});
        if (!call.signature.parameters.empty() && (call.signature.parameters[0].token >> 24) == 2 &&
            (concrete.kind == typed::Kind::I32 || concrete.kind == typed::Kind::I64)) {
            concrete.token = call.signature.parameters[0].token;
        }
        const auto raw_tag = static_cast<uint8_t>(call.id >> 8);
        const uint8_t tag = (raw_tag == 0x11 || raw_tag == 0x1c || raw_tag == 0x0e) ? 0u : raw_tag;
        gen = typed::LinkedInterlocked::describe_generic(source, concrete, tag);
        if (!gen.valid) throw ParseError{5, 0, "unsupported Interlocked/Volatile generic type"};
    }
    auto entry = std::make_unique<typed::LinkedInterlocked>(index.interlocked_graph, routine, gen);
    return index.interlocked_sites.emplace(Index::interlocked_key(source.image, token, call),
                                           std::move(entry)).first->second.get();
}

const typed::LinkedLock* ManagedCalls::linked_lock(const Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto found = index_->lock_sites.find({&source, token});
    return found == index_->lock_sites.end() ? nullptr : found->second.get();
}

const typed::LinkedLock* ManagedCalls::bind_lock(const typed::Module& source, uint32_t token) {
    if (const auto* cached = linked_lock(source.image, token)) return cached;
    typed::Call call{};
    typed::LinkedLock::Op op = typed::LinkedLock::Op::None;
    if (!typed::LinkedLock::candidate(source, token, call, op)) return nullptr;
    // read_member_identity only handles an AssemblyRef as the immediate
    // resolution scope. Lock.Scope.Dispose is a nested TypeRef.
    const auto rid = token & 0xffffffu;
    const auto parent = source.tables.get(10, rid, 0);
    const auto path = metadata::read_reference_path(source.tables, 0x01000000u | (parent >> 3));
    const auto expected = op == typed::LinkedLock::Op::ScopeDispose
        ? "System.Threading.Lock+Scope" : "System.Threading.Lock";
    if (!path.assembly_ref || path.type != expected ||
        (source.tables.get(35, path.assembly_ref, 4) & 1u))
        throw ParseError{5, 0, "invalid Lock declaring path"};
    MemberIdentity ref;
    ref.assembly = metadata::read_assembly_ref(source.pe, source.tables, path.assembly_ref);
    ref.type = path.type;
    ref.name = source.tables.string(source.tables.get(10, rid, 1));
    if (ref.assembly != runtime_identity)
        throw ParseError{5, 0, "invalid Lock facade identity"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    // Bare-load standalone execution without CoreLib keeps existing SyncPrimitive fallback.
    if (!index.catalog.has_simple_name("System.Private.CoreLib")) return nullptr;
    if (!index.catalog.has_simple_name("System.Runtime")) {
        throw ParseError{5, 0, "missing System.Runtime facade for linked Lock"};
    }
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    index.require_runtime_provider(core, ref);
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid || &core.image == &source.image) {
        throw ParseError{5, 0, "invalid CoreLib Lock declaration"};
    }
    auto graph = std::make_unique<typed::LinkedLock>(core.view(), slot.method_token, op, call);
    if (graph->entry().name != ref.name) throw ParseError{5, 0, "mismatched CoreLib Lock overload"};
    return index.lock_sites.emplace(std::make_pair(&source.image, token), std::move(graph)).first->second.get();
}

const typed::LinkedConvertBase64* ManagedCalls::convert_base64(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->convert_base64_sites.find({&source, member});
    return it == index_->convert_base64_sites.end() ? nullptr : it->second;
}

const typed::LinkedConvertBase64* ManagedCalls::bind_convert_base64(const typed::Module& source, uint32_t token,
                                                                    const typed::Call& call) {
    if (const auto* bound = convert_base64(source.image, token)) return bound;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        (ref.assembly != runtime_identity && ref.assembly != core_identity) || ref.type != "System.Convert" ||
        (ref.name != "ToBase64String" && ref.name != "ToBase64CharArray" &&
         ref.name != "TryToBase64Chars" && ref.name != "FromBase64String" &&
         ref.name != "FromBase64CharArray" && ref.name != "TryFromBase64String" &&
         ref.name != "TryFromBase64Chars") ||
        ref.signature.size() < 3 || ref.signature[0] != 0)
        throw ParseError{5, 0, "invalid convert base64 reference"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto simple = std::string_view(ref.assembly).substr(0, ref.assembly.find(','));
    if (!index.catalog.has_simple_name(simple)) return nullptr;
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity) throw ParseError{5, 0, "invalid convert base64 assembly"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid) throw ParseError{5, 0, "invalid convert base64 declaration"};
    auto& shared = index.convert_base64_shared[&core.image];
    if (!shared) shared = typed::LinkedConvertBase64::share(core.view());
    auto& graph = index.convert_base64s[slot.method_token];
    if (!graph) graph = std::make_unique<typed::LinkedConvertBase64>(shared, slot.method_token);
    if (graph->target().name != ref.name || graph->target().parameter_count != ref.signature[1] ||
        !graph->matches_call(call))
        throw ParseError{5, 0, "conflicting convert base64 declaration"};
    index.convert_base64_sites.emplace(std::make_pair(&source.image, token), graph.get());
    return graph.get();
}

const typed::LinkedBigInteger* ManagedCalls::big_integer(
        const Image& source, uint32_t member, uint32_t constraint) const {
    if (!index_) return nullptr;
    const auto it = index_->big_integer_sites.find(std::make_tuple(&source, member, constraint));
    return it == index_->big_integer_sites.end() ? nullptr : it->second;
}

const typed::LinkedBigInteger* ManagedCalls::bind_big_integer(
        const typed::Module& source, uint32_t token, uint32_t constraint) {
    if (const auto* bound = big_integer(source.image, token, constraint)) return bound;
    typed::BigIntegerRequest request{};
    if (!typed::BigIntegerRequest::parse(source, token, constraint, request)) return nullptr;
    size_t numerics_count = 0;
    size_t core_count = 0;
    size_t runtime_count = 0;
    for (const auto* img : images_) {
        if (img->assembly_name == "System.Runtime.Numerics") ++numerics_count;
        else if (img->assembly_name == "System.Private.CoreLib") ++core_count;
        else if (img->assembly_name == "System.Runtime") ++runtime_count;
    }
    if (numerics_count == 0) return nullptr;
    if (numerics_count != 1) throw ParseError{5, 0, "duplicate System.Runtime.Numerics assembly"};
    if (core_count != 1) throw ParseError{5, 0, "System.Numerics.BigInteger requires a unique System.Private.CoreLib"};
    if (runtime_count != 1) throw ParseError{5, 0, "System.Numerics.BigInteger requires a unique System.Runtime"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto from_it = index.by_image.find(&source.image);
    if (from_it == index.by_image.end()) throw ParseError{5, 0, "unregistered BigInteger caller"};
    const auto& from = *from_it->second;
    const uint32_t numerics_mod = [&]() -> uint32_t {
        for (uint32_t i = 0; i < index.modules.size(); ++i)
            if (index.modules[i]->image.assembly_name == "System.Runtime.Numerics") return i;
        throw ParseError{5, 0, "missing System.Runtime.Numerics module"};
    }();
    const uint32_t core_mod = [&]() -> uint32_t {
        for (uint32_t i = 0; i < index.modules.size(); ++i)
            if (index.modules[i]->image.assembly_name == "System.Private.CoreLib") return i;
        throw ParseError{5, 0, "missing System.Private.CoreLib module"};
    }();
    const uint32_t runtime_mod = [&]() -> uint32_t {
        for (uint32_t i = 0; i < index.modules.size(); ++i)
            if (index.modules[i]->image.assembly_name == "System.Runtime") return i;
        throw ParseError{5, 0, "missing System.Runtime module"};
    }();
    const auto& numerics = *index.modules.at(numerics_mod);
    const auto& core = *index.modules.at(core_mod);
    const auto& runtime = *index.modules.at(runtime_mod);
    if (numerics.identity != numerics_identity || numerics.module_init || &numerics.image == &source.image)
        throw ParseError{5, 0, "invalid System.Runtime.Numerics assembly"};
    if (core.identity != core_identity || core.module_init || &core.image == &source.image)
        throw ParseError{5, 0, "invalid System.Private.CoreLib assembly"};
    if (runtime.identity != runtime_identity || runtime.module_init)
        throw ParseError{5, 0, "invalid System.Runtime assembly"};
    if (index.private_scope &&
        (!index.registered_framework.count(&numerics.image) || !index.registered_framework.count(&core.image)))
        throw ParseError{5, 0, "invalid System.Numerics.BigInteger framework scope"};

    MemberIdentity ref;
    uint32_t expected_method_token = 0;
    if (!constraint) {
        if (metadata::read_member_identity(source.pe, source.tables, token, ref) ||
            ref.assembly != numerics_identity || ref.type != "System.Numerics.BigInteger")
            throw ParseError{5, 0, "invalid System.Numerics.BigInteger reference"};
        const auto target = index.catalog.resolve(ref.assembly, ref.type);
        if (target.module != numerics_mod)
            throw ParseError{5, 0, "invalid System.Numerics.BigInteger target module"};
        const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, numerics.signatures(),
                                                             index.catalog);
        if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
            slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
            slot.target_mvid != numerics.image.mvid)
            throw ParseError{5, 0, "invalid System.Numerics.BigInteger declaration"};
        expected_method_token = slot.method_token;
    } else {
        if (metadata::read_member_identity(source.pe, source.tables, token, ref) ||
            (ref.assembly != runtime_identity && ref.assembly != core_identity) ||
            ref.type != "System.Object" || (ref.name != "GetHashCode" && ref.name != "Equals"))
            throw ParseError{5, 0, "invalid constrained BigInteger reference"};
        const auto obj_target = index.catalog.resolve(ref.assembly, ref.type);
        if (obj_target.module != core_mod)
            throw ParseError{5, 0, "invalid constrained BigInteger Object target"};
        const auto obj_slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(),
                                                                 index.catalog);
        if (obj_slot.referenced_module != core_mod || obj_slot.declaring_module != core_mod ||
            obj_slot.hierarchy.size() != 1 || obj_slot.declaring_type != (0x02000000u | obj_target.type_rid) ||
            obj_slot.target_mvid != core.image.mvid)
            throw ParseError{5, 0, "invalid constrained BigInteger Object declaration"};
        const auto path = metadata::read_reference_path(source.tables, constraint);
        if (!path.assembly_ref || path.type != "System.Numerics.BigInteger")
            throw ParseError{5, 0, "invalid constrained BigInteger receiver type"};
        const auto resolved = index.catalog.resolve(from.index, path.assembly_ref, path.type);
        if (resolved.module != numerics_mod)
            throw ParseError{5, 0, "invalid constrained BigInteger receiver module"};
    }

    if (!index.big_integer_program)
        index.big_integer_program = typed::LinkedBigInteger::bind_program(numerics.view(), core.view());
    auto& graph = index.big_integer_graphs[{request.member_id, request.constrained}];
    if (!graph) {
        graph = std::make_unique<typed::LinkedBigInteger>(
            index.big_integer_program, request.member_id, request.constrained, request.signature);
    }
    if ((expected_method_token && graph->target().token != expected_method_token) ||
        graph->target().name != ref.name ||
        graph->target().parameter_count != request.signature.parameters.size())
        throw ParseError{5, 0, "conflicting System.Numerics.BigInteger declaration"};
    index.big_integer_sites.emplace(std::make_tuple(&source.image, token, constraint), graph.get());
    return graph.get();
}

const typed::LinkedEnumParse* ManagedCalls::enum_parse(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->enum_parse_sites.find({&source, member});
    return it == index_->enum_parse_sites.end() ? nullptr : it->second;
}

const typed::LinkedEnumParse* ManagedCalls::bind_enum_parse(const typed::Module& source, uint32_t token) {
    if (const auto* bound = enum_parse(source.image, token)) return bound;
    typed::LinkedEnumParse::Request request{};
    if (!typed::LinkedEnumParse::parse(source, token, request)) return nullptr;
    uint32_t member = token;
    if ((token >> 24) == 43u) {
        const uint32_t rid = token & 0xffffffu;
        if (!rid || rid > source.tables.count(43)) throw ParseError{5, 0, "invalid System.Enum MethodSpec"};
        const uint32_t coded = source.tables.get(43, rid, 0);
        member = ((coded & 1u) ? 0x0a000000u : 0x06000000u) | (coded >> 1);
    }
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, member, ref) ||
        (ref.assembly != runtime_identity && ref.assembly != core_identity) ||
        ref.type != "System.Enum")
        throw ParseError{5, 0, "invalid System.Enum reference"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.catalog.has_simple_name("System.Private.CoreLib"))
        throw ParseError{5, 0, "System.Enum requires System.Private.CoreLib"};
    if (ref.assembly == runtime_identity && !index.catalog.has_simple_name("System.Runtime"))
        throw ParseError{5, 0, "System.Enum requires System.Runtime"};
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || core.module_init || &core.image == &source.image)
        throw ParseError{5, 0, "invalid System.Enum assembly"};
    // Pin the implementation and forwarding images before exposing Enum VM services.
    try {
        index.require_runtime_provider(core, ref);
    } catch (const ParseError& error) {
        if (error.status != 4) throw;
        throw ParseError{5, error.offset, error.reason};
    }
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), member, core.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid)
        throw ParseError{5, 0, "invalid System.Enum declaration"};
    const auto key = std::make_tuple(slot.method_token, request.enum_token, request.storage_tag);
    auto& graph = index.enum_parse_graphs[key];
    if (!graph) graph = std::make_unique<typed::LinkedEnumParse>(core.view(), slot.method_token, request);
    if (graph->entry() != request.entry || graph->target().name != ref.name ||
        graph->target().parameter_count != request.signature.parameters.size())
        throw ParseError{5, 0, "conflicting System.Enum declaration"};
    index.enum_parse_sites.emplace(std::make_pair(&source.image, token), graph.get());
    return graph.get();
}

const typed::LinkedStringFormat* ManagedCalls::string_format(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->string_format_sites.find({&source, member});
    return it == index_->string_format_sites.end() ? nullptr : it->second.get();
}

const typed::LinkedStringFormat* ManagedCalls::bind_string_format(const typed::Module& source, uint32_t token) {
    if (const auto* bound = string_format(source.image, token)) return bound;
    const bool generic = (token >> 24) == 43;
    uint32_t member = token;
    std::array<uint8_t, 3> type_args{};
    uint8_t generic_arity = 0;
    if (generic) {
        const uint32_t row = token & 0xffffffu;
        if (!row || row > source.tables.count(43)) return nullptr;
        const uint32_t coded = source.tables.get(43, row, 0);
        if (!(coded & 1u)) return nullptr;
        member = 0x0a000000u | (coded >> 1);
    } else if ((token >> 24) != 10) {
        return nullptr;
    }

    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, member, ref)) return nullptr;
    const bool is_string = ref.type == "System.String" && ref.name == "Format";
    const bool is_cf = ref.type == "System.Text.CompositeFormat" &&
                       (ref.name == "Parse" || ref.name == "get_Format" || ref.name == "get_MinimumArgumentCount");
    if (!is_string && !is_cf) return nullptr;
    if (ref.assembly != runtime_identity && ref.assembly != core_identity) return nullptr;

    const auto& tables = source.tables;
    typed::Shape shape(source, tables.blob(tables.get(10, member & 0xffffffu, 2)));
    const auto take_ifmt = [&](typed::Shape& s) {
        return s.take({0x12}) && s.runtime("IFormatProvider");
    };
    const auto take_cf = [&](typed::Shape& s) {
        return s.take({0x12}) && s.runtime("CompositeFormat", "System.Text");
    };
    const auto take_ros_obj = [&](typed::Shape& s) {
        return s.take({0x15, 0x11}) && s.runtime("ReadOnlySpan`1") && s.take({1, 0x1c});
    };
    const auto stack_type_for_tag = [](uint8_t tag) -> typed::Type {
        if (tag >= 2 && tag <= 9) return {typed::Kind::I32};
        if (tag == 10 || tag == 11) return {typed::Kind::I64};
        if (tag == 14) return {typed::Kind::String};
        if (tag == 0x1c) return {typed::Kind::Object};
        return {};
    };

    typed::Signature sig{};
    typed::Type receiver{};
    bool matched = false;

    if (is_cf && !generic) {
        if (ref.name == "Parse") {
            auto s = shape;
            if (s.take({0, 1}) && take_cf(s) && s.end({0x0e})) {
                sig = {{typed::Kind::CompositeFormat}, {{typed::Kind::String}}, false};
                matched = true;
            }
        } else if (ref.name == "get_Format") {
            if (shape.end({0x20, 0, 0x0e})) {
                receiver = {typed::Kind::CompositeFormat};
                sig = {{typed::Kind::String}, {}, true};
                matched = true;
            }
        } else if (ref.name == "get_MinimumArgumentCount") {
            if (shape.end({0x20, 0, 8})) {
                receiver = {typed::Kind::CompositeFormat};
                sig = {{typed::Kind::I32}, {}, true};
                matched = true;
            }
        }
    } else if (is_string && !generic) {
        // 10 non-CompositeFormat overloads + 2 non-generic CompositeFormat overloads
        if (auto s = shape; s.end({0, 2, 0x0e, 0x0e, 0x1c})) {
            sig = {{typed::Kind::String}, {{typed::Kind::String}, {typed::Kind::Object}}, false};
            matched = true;
        } else if (auto s2 = shape; s2.end({0, 3, 0x0e, 0x0e, 0x1c, 0x1c})) {
            sig = {{typed::Kind::String}, {{typed::Kind::String}, {typed::Kind::Object}, {typed::Kind::Object}}, false};
            matched = true;
        } else if (auto s3 = shape; s3.end({0, 4, 0x0e, 0x0e, 0x1c, 0x1c, 0x1c})) {
            sig = {{typed::Kind::String}, {{typed::Kind::String}, {typed::Kind::Object}, {typed::Kind::Object}, {typed::Kind::Object}}, false};
            matched = true;
        } else if (auto s4 = shape; s4.end({0, 2, 0x0e, 0x0e, 0x1d, 0x1c})) {
            sig = {{typed::Kind::String}, {{typed::Kind::String}, {typed::Kind::ObjectArray}}, false};
            matched = true;
        } else if (auto s5 = shape; s5.take({0, 2, 0x0e, 0x0e}) && take_ros_obj(s5) && s5.end()) {
            sig = {{typed::Kind::String}, {{typed::Kind::String}, {typed::Kind::ReadOnlyObjectSpan}}, false};
            matched = true;
        } else if (auto s6 = shape; s6.take({0, 3, 0x0e}) && take_ifmt(s6) && s6.end({0x0e, 0x1c})) {
            sig = {{typed::Kind::String}, {typed::number_provider, {typed::Kind::String}, {typed::Kind::Object}}, false};
            matched = true;
        } else if (auto s7 = shape; s7.take({0, 4, 0x0e}) && take_ifmt(s7) && s7.end({0x0e, 0x1c, 0x1c})) {
            sig = {{typed::Kind::String}, {typed::number_provider, {typed::Kind::String}, {typed::Kind::Object}, {typed::Kind::Object}}, false};
            matched = true;
        } else if (auto s8 = shape; s8.take({0, 5, 0x0e}) && take_ifmt(s8) && s8.end({0x0e, 0x1c, 0x1c, 0x1c})) {
            sig = {{typed::Kind::String}, {typed::number_provider, {typed::Kind::String}, {typed::Kind::Object}, {typed::Kind::Object}, {typed::Kind::Object}}, false};
            matched = true;
        } else if (auto s9 = shape; s9.take({0, 3, 0x0e}) && take_ifmt(s9) && s9.end({0x0e, 0x1d, 0x1c})) {
            sig = {{typed::Kind::String}, {typed::number_provider, {typed::Kind::String}, {typed::Kind::ObjectArray}}, false};
            matched = true;
        } else if (auto s10 = shape; s10.take({0, 3, 0x0e}) && take_ifmt(s10) && s10.take({0x0e}) && take_ros_obj(s10) && s10.end()) {
            sig = {{typed::Kind::String}, {typed::number_provider, {typed::Kind::String}, {typed::Kind::ReadOnlyObjectSpan}}, false};
            matched = true;
        } else if (auto s11 = shape; s11.take({0, 3, 0x0e}) && take_ifmt(s11) && take_cf(s11) && s11.end({0x1d, 0x1c})) {
            sig = {{typed::Kind::String}, {typed::number_provider, {typed::Kind::CompositeFormat}, {typed::Kind::ObjectArray}}, false};
            matched = true;
        } else if (auto s12 = shape; s12.take({0, 3, 0x0e}) && take_ifmt(s12) && take_cf(s12) && take_ros_obj(s12) && s12.end()) {
            sig = {{typed::Kind::String}, {typed::number_provider, {typed::Kind::CompositeFormat}, {typed::Kind::ReadOnlyObjectSpan}}, false};
            matched = true;
        }
    } else if (is_string && generic) {
        // 3 generic CompositeFormat overloads: Format<T0>, Format<T0,T1>, Format<T0,T1,T2>
        if (auto g1 = shape; g1.take({0x10, 1, 3, 0x0e}) && take_ifmt(g1) && take_cf(g1) && g1.end({0x1e, 0})) {
            generic_arity = 1;
        } else if (auto g2 = shape; g2.take({0x10, 2, 4, 0x0e}) && take_ifmt(g2) && take_cf(g2) && g2.end({0x1e, 0, 0x1e, 1})) {
            generic_arity = 2;
        } else if (auto g3 = shape; g3.take({0x10, 3, 5, 0x0e}) && take_ifmt(g3) && take_cf(g3) && g3.end({0x1e, 0, 0x1e, 1, 0x1e, 2})) {
            generic_arity = 3;
        }
        if (generic_arity) {
            const auto spec_blob = tables.blob(tables.get(43, token & 0xffffffu, 1));
            const auto* p = source.pe.bytes().data() + spec_blob.offset;
            if (spec_blob.size != static_cast<size_t>(2 + generic_arity) || p[0] != 0x0au || p[1] != generic_arity)
                return nullptr;
            sig.result = {typed::Kind::String};
            sig.parameters = {typed::number_provider, {typed::Kind::CompositeFormat}};
            matched = true;
            for (uint8_t k = 0; k < generic_arity; ++k) {
                const uint8_t tag = p[2 + k];
                const auto pt = stack_type_for_tag(tag);
                if (pt == typed::Type{}) { matched = false; break; }
                type_args[k] = tag;
                sig.parameters.push_back(pt);
            }
        }
    }
    if (!matched) return nullptr;

    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const bool has_core = index.catalog.has_simple_name("System.Private.CoreLib");
    const bool has_runtime = index.catalog.has_simple_name("System.Runtime");
    // Preserve bare-load compatibility when neither CoreLib nor System.Runtime is registered.
    if (!has_core && !has_runtime) return nullptr;
    if (!has_core || (ref.assembly == runtime_identity && !has_runtime))
        throw ParseError{5, 0, "incomplete string format dependencies"};

    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || core.module_init || &core.image == &source.image)
        throw ParseError{5, 0, "invalid string format assembly"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), member, core.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid)
        throw ParseError{5, 0, "invalid string format declaration"};

    if (!index.string_format_program) {
        const auto& core_view = core.view();
        typed::LinkedStringFormat::InterpHelpers helpers{};
        helpers.pool = std::make_shared<typed::LinkedInterpolation>(core_view);
        for (const auto [tag, tok] : std::array<std::pair<uint8_t, uint32_t>, 4>{
                 {{uint8_t{8}, 0x06001662u}, {uint8_t{9}, 0x060027e8u},
                  {uint8_t{10}, 0x060016f4u}, {uint8_t{11}, 0x06002879u}}}) {
            const uint32_t rid = tok & 0xffffffu;
            if (!rid || rid > core.image.methods.size())
                throw ParseError{5, 0, "missing core numeric TryFormat method"};
            const auto& m = core.image.methods[rid - 1];
            typed::Call c{};
            c.builtin = typed::Builtin::MathScalar;
            c.id = (uint32_t{tag} << 16) | (static_cast<uint32_t>(typed::ScalarMember::Format) << 8) | 0x87u;
            c.owner = {tag < 10 ? typed::Kind::I32 : typed::Kind::I64};
            c.signature = {{typed::Kind::I32},
                           {{typed::Kind::CharSpan}, {typed::Kind::ByRef},
                            {typed::Kind::ReadOnlyCharSpan}, typed::number_provider},
                           true};
            helpers.formatters[tag] = std::shared_ptr<const typed::LinkedInterpolation>(
                new typed::LinkedInterpolation(core_view, m, c));
        }
        for (const auto [tag, tok] : std::array<std::pair<uint8_t, uint32_t>, 4>{
                 {{uint8_t{8}, 0x06001661u}, {uint8_t{9}, 0x060027e7u},
                  {uint8_t{10}, 0x060016f3u}, {uint8_t{11}, 0x06002878u}}}) {
            const uint32_t rid = tok & 0xffffffu;
            if (!rid || rid > core.image.methods.size())
                throw ParseError{5, 0, "missing core numeric ToString method"};
            const auto& m = core.image.methods[rid - 1];
            typed::Call c{};
            c.builtin = typed::Builtin::MathScalar;
            c.id = (uint32_t{tag} << 16) | (static_cast<uint32_t>(typed::ScalarMember::Text) << 8) | 0x87u;
            c.owner = {tag < 10 ? typed::Kind::I32 : typed::Kind::I64};
            c.signature = {{typed::Kind::String}, {{typed::Kind::String}, typed::number_provider}, true};
            helpers.text_formatters[tag] = std::shared_ptr<const typed::LinkedInterpolation>(
                new typed::LinkedInterpolation(core_view, m, c));
        }
        index.string_format_program = typed::LinkedStringFormat::prepare(core_view, std::move(helpers));
    }

    auto graph = std::make_unique<typed::LinkedStringFormat>(
        index.string_format_program, slot.method_token, receiver, std::move(sig), type_args);
    if (graph->target().name != ref.name || graph->target().parameter_count != graph->signature().parameters.size())
        throw ParseError{5, 0, "conflicting string format declaration"};
    return index.string_format_sites.emplace(std::make_pair(&source.image, token), std::move(graph)).first->second.get();
}

const typed::LinkedThreadPool* ManagedCalls::thread_pool(const Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto found = index_->thread_pool_sites.find({&source, token});
    return found == index_->thread_pool_sites.end() ? nullptr : found->second.get();
}

const typed::LinkedJsonWriter* ManagedCalls::json_writer(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->json_writer_sites.find({&source, member});
    return it == index_->json_writer_sites.end() ? nullptr : it->second.get();
}

const typed::LinkedJsonWriter* ManagedCalls::bind_json_writer(const typed::Module& source, uint32_t member) {
    if (const auto* bound = json_writer(source.image, member)) return bound;
    if (!typed::LinkedJsonWriter::candidate_ref(source, member)) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    // Bare-load callers without System.Text.Json continue to use the legacy Stream writer path.
    if (!index.catalog.has_simple_name("System.Text.Json")) return nullptr;
    constexpr std::string_view json_id =
        "System.Text.Json, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
    constexpr std::string_view mem_id =
        "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
    constexpr std::string_view web_id =
        "System.Text.Encodings.Web, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
    const auto require_module = [&](std::string_view simple, std::string_view expected_id) -> const typed::Module& {
        if (!index.catalog.has_simple_name(simple))
            throw ParseError{5, 0, "JSON writer missing required framework assembly"};
        const typed::Module* found = nullptr;
        for (const auto& mod : index.modules) {
            if (mod->image.assembly_name != simple) continue;
            if (mod->identity != expected_id)
                throw ParseError{5, 0, "JSON writer framework assembly identity mismatch"};
            if (found) throw ParseError{5, 0, "ambiguous JSON writer framework assembly"};
            found = &mod->view();
        }
        if (!found) throw ParseError{5, 0, "missing JSON writer framework assembly"};
        return *found;
    };
    const typed::LinkedJsonWriter::Context ctx{
        require_module("System.Text.Json", json_id),
        require_module("System.Private.CoreLib", core_identity),
        require_module("System.Memory", mem_id),
        require_module("System.Runtime", runtime_identity),
        require_module("System.Text.Encodings.Web", web_id),
    };
    typed::Call call;
    uint32_t method_def = 0;
    bool is_options = false;
    bool is_ctor = false;
    if (!typed::LinkedJsonWriter::match_call(source, member, ctx.json, call, method_def, is_options, is_ctor)) {
        // Only previously bound stream operations may borrow the linked writer's buffer.
        // Identity, missing dependencies and graph verification errors never fall back.
        const auto extension = typed::bind_call(source, member);
        if (extension.builtin == typed::Builtin::JsonWriter && extension.owner.kind == typed::Kind::JsonWriter)
            return nullptr;
        throw ParseError{5, 0, "unsupported linked System.Text.Json writer member"};
    }
    if (is_ctor && !index.json_writer_disposer) {
        uint32_t dispose_def = 0;
        for (const auto& m : ctx.json.image.methods) {
            if (m.type == "System.Text.Json.Utf8JsonWriter" && m.name == "Dispose" &&
                m.parameter_count == 0 && (m.calling_convention & 0x20u) != 0) {
                if (dispose_def) throw ParseError{5, 0, "ambiguous Utf8JsonWriter.Dispose"};
                dispose_def = m.token;
            }
        }
        if (!dispose_def) throw ParseError{5, 0, "missing Utf8JsonWriter.Dispose"};
        typed::Call dispose_call{{{}, {}, true}, {typed::Kind::JsonWriter}, 0, typed::Builtin::LinkedJsonWriter, 0};
        index.json_writer_disposer = std::make_unique<typed::LinkedJsonWriter>(
            ctx, dispose_def, std::move(dispose_call), false, false, nullptr);
    }
    auto graph = std::make_unique<typed::LinkedJsonWriter>(
        ctx, method_def, std::move(call), is_options, is_ctor,
        is_ctor ? index.json_writer_disposer.get() : nullptr);
    const auto* raw = graph.get();
    index.json_writer_sites.emplace(std::make_pair(&source.image, member), std::move(graph));
    return raw;
}

const typed::LinkedDtoFormat* ManagedCalls::dto_format(const Image& source, uint32_t token,
                                                       uint32_t constraint) const {
    if (!index_) return nullptr;
    const auto it = index_->dto_formats.find(std::make_tuple(&source, token, constraint));
    return it == index_->dto_formats.end() ? nullptr : it->second.get();
}

size_t ManagedCalls::bind_dto_format(const typed::Module& source, uint32_t token, const typed::Call& call,
                                     uint32_t constraint) {
    if (!typed::LinkedDtoFormat::candidate(call) || token >> 24 != 10) return 0;
    const auto rid = token & 0xffffffu;
    const auto parent = source.tables.get(10, rid, 0);
    if ((parent & 7u) != 1) return 0;
    const auto path = metadata::read_reference_path(source.tables, 0x01000000u | (parent >> 3));
    if (!path.assembly_ref) return 0;
    const auto assembly = metadata::read_assembly_ref(source.pe, source.tables, path.assembly_ref);
    const auto simple = std::string_view(assembly).substr(0, assembly.find(','));
    const auto name = source.tables.string(source.tables.get(10, rid, 1));
    metadata::ReferencePath owner_path{};
    std::string owner_scope;
    std::string_view owner_simple;
    if (constraint) {
        owner_path = metadata::read_reference_path(source.tables, constraint);
        if (!owner_path.assembly_ref) return 0;
        owner_scope = metadata::read_assembly_ref(source.pe, source.tables, owner_path.assembly_ref);
        owner_simple = std::string_view(owner_scope).substr(0, owner_scope.find(','));
    }
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    // Bare-load (no framework facade or CoreLib registered) retains legacy fallback.
    if (!index.catalog.has_simple_name("System.Private.CoreLib") && !index.catalog.has_simple_name(simple) &&
        (!constraint || !index.catalog.has_simple_name(owner_simple)))
        return 0;
    if (!index.catalog.has_simple_name("System.Private.CoreLib") || !index.catalog.has_simple_name(simple) ||
        (constraint && !index.catalog.has_simple_name(owner_simple)))
        throw ParseError{5, 0, "missing DateTimeOffset formatting dependency"};
    if (const auto* existing = dto_format(source.image, token, constraint)) return existing->bytes();

    const auto& from = *index.by_image.at(&source.image);
    const auto type = index.catalog.resolve(assembly, path.type);
    const auto& core = *index.modules.at(type.module);
    if (core.identity != core_identity || core.module_init)
        throw ParseError{5, 0, "wrong DateTimeOffset formatting owner"};
    const auto selected = metadata::resolve_method_hierarchy(from.signatures(), token,
                                                            core.signatures(), index.catalog);
    if (selected.hierarchy.size() != 1 || selected.referenced_module != type.module ||
        selected.declaring_module != type.module || selected.declaring_type != (0x02000000u | type.type_rid) ||
        selected.target_mvid != core.image.mvid)
        throw ParseError{5, 0, "invalid DateTimeOffset formatting method binding"};
    const auto& method = core.image.methods.at((selected.method_token & 0xffffffu) - 1);
    if (method.token != selected.method_token || method.type != path.type || method.name != name)
        throw ParseError{5, method.signature_offset, "invalid DateTimeOffset formatting target"};
    const auto* body = &method;
    if (constraint) {
        typed::Call checked;
        if (!typed::bind_constrained_date(source, token, constraint, checked) ||
            checked.id != call.id || path.type != "System.Object" || !(method.flags & 0x40u))
            throw ParseError{5, method.signature_offset, "invalid DateTimeOffset object slot"};
        const auto actual = index.catalog.resolve(owner_scope, owner_path.type);
        if (actual.module != type.module || owner_path.type != "System.DateTimeOffset")
            throw ParseError{5, 0, "invalid DateTimeOffset override module"};
        body = nullptr;
        const auto& bytes = core.image.bytes;
        metadata::ByteReader(bytes).require(method.signature_offset, method.signature_size, "object slot signature");
        for (const auto& candidate : core.image.methods) {
            if (candidate.name != method.name || candidate.type != owner_path.type ||
                (candidate.flags & 0x157u) != 0x46u || candidate.signature_size != method.signature_size ||
                core.view().owners.at(candidate.token) != (0x02000000u | actual.type_rid)) continue;
            metadata::ByteReader(bytes).require(candidate.signature_offset, candidate.signature_size,
                                                "DateTimeOffset override signature");
            const auto* first = bytes.data() + method.signature_offset;
            if (!std::equal(first, first + method.signature_size, bytes.data() + candidate.signature_offset)) continue;
            if (body) throw ParseError{5, candidate.signature_offset, "ambiguous DateTimeOffset override"};
            body = &candidate;
        }
        if (!body) throw ParseError{5, method.signature_offset, "missing DateTimeOffset override"};
    }
    auto graph = std::unique_ptr<const typed::LinkedDtoFormat>(
        new typed::LinkedDtoFormat(core.view(), *body, call));
    const auto bytes = graph->bytes();
    index.dto_formats.emplace(std::make_tuple(&source.image, token, constraint), std::move(graph));
    return bytes;
}

const typed::LinkedThreadPool* ManagedCalls::bind_thread_pool(const typed::Module& source, uint32_t token) {
    if (const auto* cached = thread_pool(source.image, token)) return cached;
    MemberIdentity ref;
    if (token >> 24 != 10 || metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        ref.assembly != typed::ambient::pool_facade || ref.type != "System.Threading.ThreadPool" ||
        (ref.name != "QueueUserWorkItem" && ref.name != "UnsafeQueueUserWorkItem")) return nullptr;
    const auto& tables = source.tables;
    typed::Shape shape(source, tables.blob(tables.get(10, token & 0xffffffu, 2)));
    const bool state = shape.take({0, 2, 2, 0x12});
    uint32_t delegate = 0;
    if ((!state && (ref.name != "QueueUserWorkItem" || !shape.take({0, 1, 2, 0x12}))) ||
        !shape.type_ref(delegate) || !typed::ambient::wait_callback(source, delegate & 0xffffffu) ||
        !(state ? shape.end({0x1c}) : shape.end())) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.catalog.has_simple_name("System.Private.CoreLib") ||
        !index.catalog.has_simple_name("System.Threading.ThreadPool")) return nullptr;
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto callback = index.catalog.resolve(ref.assembly, "System.Threading.WaitCallback");
    const auto& core = *index.modules.at(target.module);
    index.require_runtime_provider(core, ref);
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    if (callback.module != target.module || slot.referenced_module != target.module ||
        slot.declaring_module != target.module || slot.hierarchy.size() != 1 ||
        slot.declaring_type != (0x02000000u | target.type_rid) || slot.target_mvid != core.image.mvid ||
        &core.image == &source.image) throw ParseError{4, 0, "invalid ThreadPool declaration"};
    auto graph = std::make_unique<typed::LinkedThreadPool>(core.view(), slot.method_token,
        typed::Type{typed::Kind::Delegate, delegate}, state);
    if (graph->entry().name != ref.name) throw ParseError{4, 0, "mismatched ThreadPool overload"};
    return index.thread_pool_sites.emplace(std::make_pair(&source.image, token), std::move(graph)).first->second.get();
}

const typed::LinkedPath* ManagedCalls::path(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->path_sites.find({&source, member});
    return it == index_->path_sites.end() ? nullptr : it->second;
}

const typed::LinkedPath* ManagedCalls::bind_path(const typed::Module& source, uint32_t token) {
    if (const auto* bound = path(source.image, token)) return bound;
    typed::LinkedPath::Request request{};
    if (!typed::LinkedPath::parse(source, token, request)) return nullptr;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        (ref.assembly != runtime_identity && ref.assembly != core_identity) ||
        ref.type != "System.IO.Path")
        throw ParseError{5, 0, "invalid System.IO.Path reference"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.catalog.has_simple_name("System.Private.CoreLib"))
        throw ParseError{5, 0, "System.IO.Path requires System.Private.CoreLib"};
    if (ref.assembly == runtime_identity && !index.catalog.has_simple_name("System.Runtime"))
        throw ParseError{5, 0, "System.IO.Path requires System.Runtime"};
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || core.module_init || &core.image == &source.image)
        throw ParseError{5, 0, "invalid System.IO.Path assembly"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid)
        throw ParseError{5, 0, "invalid System.IO.Path declaration"};
    auto& graph = index.path_graphs[slot.method_token];
    if (!graph) graph = std::make_unique<typed::LinkedPath>(core.view(), slot.method_token, request);
    if (graph->entry() != request.entry || graph->target().name != ref.name ||
        graph->target().parameter_count != request.signature.parameters.size())
        throw ParseError{5, 0, "conflicting System.IO.Path declaration"};
    index.path_sites.emplace(std::make_pair(&source.image, token), graph.get());
    return graph.get();
}

const typed::LinkedRandom* ManagedCalls::random_call(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->randoms.find({&source, member});
    return it == index_->randoms.end() ? nullptr : it->second.get();
}

const typed::LinkedRandom* ManagedCalls::bind_random(const typed::Module& source, uint32_t member) {
    if (const auto* bound = random_call(source.image, member)) return bound;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, member, ref) ||
        (ref.assembly != runtime_identity && ref.assembly != core_identity) ||
        ref.type != "System.Random") return nullptr;
    const auto row = member & 0xffffffu;
    typed::Shape shape(source, source.tables.blob(source.tables.get(10, row, 2)));
    const bool known =
        (ref.name == ".ctor" && shape.end({0x20, 1, 1, 8})) ||
        (ref.name == "Next" && (shape.end({0x20, 0, 8}) || shape.end({0x20, 1, 8, 8}) ||
                                shape.end({0x20, 2, 8, 8, 8}))) ||
        (ref.name == "NextInt64" && (shape.end({0x20, 0, 0x0a}) || shape.end({0x20, 1, 0x0a, 0x0a}) ||
                                     shape.end({0x20, 2, 0x0a, 0x0a, 0x0a}))) ||
        (ref.name == "NextSingle" && shape.end({0x20, 0, 0x0c})) ||
        (ref.name == "NextDouble" && shape.end({0x20, 0, 0x0d})) ||
        (ref.name == "NextBytes" &&
         (shape.end({0x20, 1, 1, 0x1d, 5}) ||
          (shape.take({0x20, 1, 1, 0x15, 0x11}) && shape.runtime("Span`1") && shape.end({1, 5}))));
    if (!known) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.catalog.has_simple_name("System.Private.CoreLib") ||
        !index.catalog.has_simple_name(std::string_view(ref.assembly).substr(0, ref.assembly.find(','))))
        return nullptr;
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || core.module_init || &source.image == &core.image)
        throw ParseError{4, 0, "invalid random assembly"};
    const auto parent = source.tables.get(10, row, 0);
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), member,
                                                         core.signatures(), index.catalog);
    if ((parent & 7u) != 1 || slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid random declaration"};
    auto& graph = index.random_graphs[&core.image];
    if (!graph) graph = typed::LinkedRandom::bind_graph(core.view());
    auto binding = std::make_unique<typed::LinkedRandom>(graph, slot.method_token);
    return index.randoms.emplace(std::make_pair(&source.image, member), std::move(binding)).first->second.get();
}

const typed::LinkedEncoding* ManagedCalls::encoding(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->encoding_sites.find({&source, member});
    return it == index_->encoding_sites.end() ? nullptr : it->second;
}

const typed::LinkedEncoding* ManagedCalls::bind_encoding(const typed::Module& source, uint32_t token) {
    if (const auto* bound = encoding(source.image, token)) return bound;
    MemberIdentity ref;
    constexpr std::string_view encoding_extensions_identity =
        "System.Text.Encoding.Extensions, Version=10.0.0.0, Culture=neutral, "
        "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (metadata::read_member_identity(source.pe, source.tables, token, ref))
        throw ParseError{5, 0, "invalid encoding reference"};
    if (ref.type == "System.Text.UnicodeEncoding") return nullptr;
    if ((ref.assembly != runtime_identity && ref.assembly != core_identity &&
         ref.assembly != encoding_extensions_identity) ||
        (ref.type != "System.Text.Encoding" && ref.type != "System.Text.UTF8Encoding" &&
         ref.type != "System.Text.ASCIIEncoding"))
        throw ParseError{5, 0, "invalid encoding reference"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto scope = std::string_view(ref.assembly).substr(0, ref.assembly.find(','));
    if (!index.catalog.has_simple_name(scope)) return nullptr;
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || core.module_init)
        throw ParseError{5, 0, "invalid encoding assembly"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    const bool direct_base = ref.type == "System.Text.Encoding";
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.target_mvid != core.image.mvid ||
        (direct_base ? (slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid))
                     : (slot.hierarchy.size() != 1 && slot.hierarchy.size() != 2)))
        throw ParseError{5, 0, "invalid encoding declaration"};
    auto& graph = index.encodings[slot.method_token];
    if (!graph) {
        if (!index.encoding_program) {
            graph = std::make_unique<typed::LinkedEncoding>(core.view(), slot.method_token);
            index.encoding_program = std::make_unique<typed::LinkedEncoding>(*graph, slot.method_token);
        } else {
            graph = std::make_unique<typed::LinkedEncoding>(*index.encoding_program, slot.method_token);
        }
    }
    if (graph->target().name != ref.name) throw ParseError{5, 0, "conflicting encoding declaration"};
    index.encoding_sites.emplace(std::make_pair(&source.image, token), graph.get());
    return graph.get();
}

bool ManagedCalls::has_cancellation_platform() const noexcept {
    return std::any_of(images_.begin(), images_.end(), [](const Image* image) {
        return image->assembly_name == "System.Runtime" || image->assembly_name == "System.Private.CoreLib";
    });
}

const typed::LinkedCancellation* ManagedCalls::cancellation(const Image& source, uint32_t member,
                                                            uint32_t constraint) const {
    if (!index_) return nullptr;
    const auto it = index_->cancellation_sites.find({&source, member, constraint});
    return it == index_->cancellation_sites.end() ? nullptr : it->second.get();
}

const typed::LinkedCancellation* ManagedCalls::bind_cancellation(const typed::Module& source, uint32_t token,
                                                                 const typed::Call& call, uint32_t constraint) {
    if (!has_cancellation_platform()) return nullptr;
    if (const auto* bound = cancellation(source.image, token, constraint)) {
        if (!bound->matches(call)) throw ParseError{5, 0, "conflicting cancellation binding"};
        return bound;
    }
    if ((token >> 24) != 10 || !contains_image(source.image))
        throw ParseError{3, 0, "invalid cancellation call site"};
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        (ref.assembly != runtime_identity && ref.assembly != core_identity))
        throw ParseError{5, 0, "invalid cancellation member reference"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.catalog.has_simple_name("System.Private.CoreLib") ||
        (ref.assembly == runtime_identity && !index.catalog.has_simple_name("System.Runtime")))
        throw ParseError{4, 0, "missing cancellation framework image"};
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || &core.image == &source.image)
        throw ParseError{5, 0, "invalid cancellation implementation target"};
    index.require_runtime_provider(core, ref);
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid)
        throw ParseError{5, 0, "invalid cancellation declaration"};

    uint32_t target_token = slot.method_token;
    if (constraint) {
        if ((constraint >> 24) != 1 || !typed::LinkedCancellation::constrained_candidate(call))
            throw ParseError{5, 0, "invalid constrained cancellation call"};
        const auto row = constraint & 0xffffffu;
        const auto type_name = source.tables.string(source.tables.get(1, row, 1));
        const auto type_ns = source.tables.string(source.tables.get(1, row, 2));
        const std::string full = type_ns.empty() ? std::string(type_name)
                                                 : std::string(type_ns) + "." + std::string(type_name);
        const auto scope_ref = source.tables.get(1, row, 0);
        if ((scope_ref & 3u) != 2u) throw ParseError{5, 0, "invalid constrained cancellation scope"};
        const auto scope_asm = metadata::read_assembly_ref(source.pe, source.tables, scope_ref >> 2);
        if (scope_asm != runtime_identity && scope_asm != core_identity)
            throw ParseError{5, 0, "invalid constrained cancellation assembly"};
        const auto owner = index.catalog.resolve(scope_asm, full);
        const auto& owner_mod = *index.modules.at(owner.module);
        if (&owner_mod != &core) throw ParseError{5, 0, "mismatched constrained cancellation module"};
        const auto type_rid = owner.type_rid;
        const auto start = core.first(type_rid);
        const auto end = core.first(type_rid + 1);
        target_token = 0;
        for (uint32_t m = start; m < end; ++m) {
            const auto& cand = core.image.methods.at(m - 1);
            if (cand.name == ref.name && cand.parameter_count == 0 && (cand.calling_convention & 0x20u)) {
                target_token = cand.token;
                break;
            }
        }
        if (!target_token) throw ParseError{5, 0, "missing constrained cancellation override"};
    }

    const auto entry = typed::LinkedCancellation::entry_for_token(target_token);
    if (entry == typed::LinkedCancellation::Entry::Count)
        throw ParseError{5, 0, "unsupported cancellation CoreLib method"};
    if (!index.cancellation_graph) index.cancellation_graph = typed::LinkedCancellation::build(core.view());
    if (index.cancellation_graph->core != &core.view())
        throw ParseError{5, 0, "inconsistent cancellation CoreLib module"};
    auto item = std::make_unique<typed::LinkedCancellation>(index.cancellation_graph, entry, target_token, call);
    if (item->target().name != ref.name || item->target().parameter_count != call.signature.parameters.size())
        throw ParseError{5, 0, "conflicting cancellation declaration"};
    const auto* ptr = item.get();
    index.cancellation_sites.emplace(std::make_tuple(&source.image, token, constraint), std::move(item));
    return ptr;
}

const typed::LinkedCancellation* ManagedCalls::cancellation_dispose(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->cancellation_dispose_sites.find({&source, member});
    return it == index_->cancellation_dispose_sites.end() ? nullptr : it->second.get();
}

const typed::LinkedCancellation* ManagedCalls::bind_cancellation_dispose(const typed::Module& source, uint32_t token,
                                                                         const typed::Call& call) {
    if (!has_cancellation_platform()) return nullptr;
    if (const auto* bound = cancellation_dispose(source.image, token)) return bound;
    if ((token >> 24) != 10 || !contains_image(source.image)) return nullptr;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        (ref.assembly != runtime_identity && ref.assembly != core_identity) ||
        ref.type != "System.IDisposable" || ref.name != "Dispose" || ref.signature != Tags{0x20, 0, 1})
        return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.catalog.has_simple_name("System.Private.CoreLib") ||
        (ref.assembly == runtime_identity && !index.catalog.has_simple_name("System.Runtime")))
        return nullptr;
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || &core.image == &source.image) return nullptr;
    index.require_runtime_provider(core, ref);
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.target_mvid != core.image.mvid)
        return nullptr;
    if (!index.cancellation_graph) index.cancellation_graph = typed::LinkedCancellation::build(core.view());
    if (index.cancellation_graph->core != &core.view()) return nullptr;
    auto item = std::make_unique<typed::LinkedCancellation>(
        index.cancellation_graph, typed::LinkedCancellation::Entry::SourceDispose, 0x06003FA0u, call);
    const auto* ptr = item.get();
    index.cancellation_dispose_sites.emplace(std::make_pair(&source.image, token), std::move(item));
    return ptr;
}

const typed::LinkedUri* ManagedCalls::uri_graph() const {
    return index_ ? index_->uri_graph.get() : nullptr;
}

const typed::LinkedUriSite* ManagedCalls::uri_site(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->uri_sites.find({&source, member});
    return it == index_->uri_sites.end() ? nullptr : &it->second;
}

const typed::LinkedUriSite* ManagedCalls::uri_override(const Image& source, uint32_t member, uint8_t kind) const {
    if (!index_) return nullptr;
    const auto it = index_->uri_overrides.find({&source, member, kind});
    return it == index_->uri_overrides.end() ? nullptr : &it->second;
}

const typed::LinkedUriSite* ManagedCalls::bind_uri(const typed::Module& source, uint32_t token) {
    if (const auto* bound = uri_site(source.image, token)) return bound;
    if (token >> 24 != 10) return nullptr;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        !typed::LinkedUri::is_supported_uri_member(ref)) return nullptr;

    size_t uri_count = 0, core_count = 0, runtime_count = 0;
    for (const auto* img : images_) {
        if (img->assembly_name == "System.Private.Uri") ++uri_count;
        else if (img->assembly_name == "System.Private.CoreLib") ++core_count;
        else if (img->assembly_name == "System.Runtime") ++runtime_count;
    }
    const bool direct = (ref.assembly == typed::uri_private_identity);
    if (!direct && uri_count == 0) return nullptr;
    if (uri_count != 1) throw ParseError{5, 0, "missing or duplicate System.Private.Uri"};
    if (core_count != 1) throw ParseError{5, 0, "missing or duplicate System.Private.CoreLib for System.Uri"};
    if (!direct && runtime_count != 1) throw ParseError{5, 0, "missing or duplicate System.Runtime for System.Uri"};

    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto& from = *index.by_image.at(&source.image);
    const auto uri_target = index.catalog.resolve(ref.assembly, "System.Uri");
    const auto& uri_mod = *index.modules.at(uri_target.module);
    if (uri_mod.identity != typed::uri_private_identity)
        throw ParseError{5, 0, "invalid System.Private.Uri assembly identity"};
    const auto core_target = index.catalog.resolve(typed::uri_core_identity, "System.Object");
    const auto& core_mod = *index.modules.at(core_target.module);
    if (core_mod.identity != typed::uri_core_identity)
        throw ParseError{5, 0, "invalid System.Private.CoreLib assembly identity"};

    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, uri_mod.signatures(), index.catalog);
    if (slot.referenced_module != uri_target.module || slot.declaring_module != uri_target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | uri_target.type_rid) ||
        slot.target_mvid != uri_mod.image.mvid)
        throw ParseError{5, 0, "invalid System.Uri method declaration"};

    if (!index.uri_graph) {
        index.uri_graph = std::make_unique<typed::LinkedUri>(uri_mod.view(), core_mod.view());
    }
    const size_t charged = index.uri_graph->verify_reachable(slot.method_token);
    const auto& method = index.uri_graph->method_at(slot.method_token);
    typed::LinkedUriSite site;
    site.graph = index.uri_graph.get();
    site.method_token = slot.method_token;
    site.is_ctor = (method.name == ".ctor");
    site.has_this = (ref.signature[0] & 0x20u) != 0;
    site.has_out_uri = (method.name == "TryCreate");
    site.returns_void = (ref.signature.size() >= 3 && ref.signature[2] == 0x01u);
    site.returns_string = (ref.signature.size() >= 3 && ref.signature[2] == 0x0eu);
    site.returns_uri = (ref.signature.size() >= 3 && ref.signature[2] == 0x12u);
    site.charged_bytes = charged;
    const auto inserted = index.uri_sites.emplace(std::make_pair(&source.image, token), site);
    return &inserted.first->second;
}

const typed::LinkedUriSite* ManagedCalls::bind_uri_override(const typed::Module& source, uint32_t token, uint8_t kind) {
    if (const auto* bound = uri_override(source.image, token, kind)) return bound;
    if (token >> 24 != 10) return nullptr;
    size_t uri_count = 0, core_count = 0, runtime_count = 0;
    for (const auto* img : images_) {
        if (img->assembly_name == "System.Private.Uri") ++uri_count;
        else if (img->assembly_name == "System.Private.CoreLib") ++core_count;
        else if (img->assembly_name == "System.Runtime") ++runtime_count;
    }
    if (uri_count == 0) return nullptr;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        (ref.assembly != typed::uri_runtime_identity && ref.assembly != typed::uri_core_identity) ||
        ref.type != "System.Object") return nullptr;
    if (uri_count != 1 || core_count != 1 || (ref.assembly == typed::uri_runtime_identity && runtime_count != 1))
        throw ParseError{5, 0, "incomplete framework set for System.Uri override"};

    const auto okind = static_cast<typed::UriOverrideKind>(kind);
    if (okind == typed::UriOverrideKind::ToString && (ref.name != "ToString" || ref.signature != Tags{0x20, 0, 0x0e}))
        return nullptr;
    if (okind == typed::UriOverrideKind::GetHashCode && (ref.name != "GetHashCode" || ref.signature != Tags{0x20, 0, 0x08}))
        return nullptr;
    if (okind == typed::UriOverrideKind::EqualsObject &&
        !(ref.name == "Equals" && (ref.signature == Tags{0x20, 1, 0x02, 0x1c} || ref.signature == Tags{0x00, 2, 0x02, 0x1c, 0x1c})))
        return nullptr;

    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto uri_target = index.catalog.resolve(typed::uri_private_identity, "System.Uri");
    const auto& uri_mod = *index.modules.at(uri_target.module);
    if (uri_mod.identity != typed::uri_private_identity)
        throw ParseError{5, 0, "invalid System.Private.Uri assembly identity"};
    const auto core_target = index.catalog.resolve(typed::uri_core_identity, "System.Object");
    const auto& core_mod = *index.modules.at(core_target.module);
    if (core_mod.identity != typed::uri_core_identity)
        throw ParseError{5, 0, "invalid System.Private.CoreLib assembly identity"};

    if (!index.uri_graph) {
        index.uri_graph = std::make_unique<typed::LinkedUri>(uri_mod.view(), core_mod.view());
    }
    const uint32_t mtok = index.uri_graph->find_uri_override(okind);
    const size_t charged = index.uri_graph->verify_reachable(mtok);
    typed::LinkedUriSite site;
    site.graph = index.uri_graph.get();
    site.method_token = mtok;
    site.has_this = true;
    site.returns_string = (okind == typed::UriOverrideKind::ToString);
    site.charged_bytes = charged;
    const auto inserted = index.uri_overrides.emplace(std::make_tuple(&source.image, token, kind), site);
    return &inserted.first->second;
}

const typed::LinkedConvertHex* ManagedCalls::convert_hex(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->convert_hex_sites.find({&source, member});
    return it == index_->convert_hex_sites.end() ? nullptr : it->second;
}

const typed::LinkedConvertHex* ManagedCalls::bind_convert_hex(const typed::Module& source, uint32_t token,
                                                              const typed::Call& call) {
    if (const auto* bound = convert_hex(source.image, token)) return bound;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        (ref.assembly != runtime_identity && ref.assembly != core_identity) || ref.type != "System.Convert" ||
        (ref.name != "ToHexString" && ref.name != "ToHexStringLower" &&
         ref.name != "TryToHexString" && ref.name != "TryToHexStringLower" && ref.name != "FromHexString") ||
        ref.signature.size() < 3 || ref.signature[0] != 0)
        throw ParseError{5, 0, "invalid convert hex reference"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto simple = std::string_view(ref.assembly).substr(0, ref.assembly.find(','));
    if (!index.catalog.has_simple_name(simple)) return nullptr;
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity) throw ParseError{5, 0, "invalid convert hex assembly"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid) throw ParseError{5, 0, "invalid convert hex declaration"};
    auto& shared = index.convert_hex_shared[&core.image];
    if (!shared) shared = typed::LinkedConvertHex::share(core.view());
    auto& graph = index.convert_hexes[slot.method_token];
    if (!graph) graph = std::make_unique<typed::LinkedConvertHex>(shared, slot.method_token);
    if (graph->target().name != ref.name || graph->target().parameter_count != ref.signature[1] ||
        !graph->matches_call(call))
        throw ParseError{5, 0, "conflicting convert hex declaration"};
    index.convert_hex_sites.emplace(std::make_pair(&source.image, token), graph.get());
    return graph.get();
}

const typed::LinkedCrypto* ManagedCalls::crypto(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->crypto_sites.find({&source, member});
    return it == index_->crypto_sites.end() ? nullptr : it->second;
}

const typed::LinkedCrypto* ManagedCalls::bind_crypto(const typed::Module& source, uint32_t token) {
    if (const auto* bound = crypto(source.image, token)) return bound;
    constexpr std::string_view crypto_identity =
        "System.Security.Cryptography, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        ref.assembly != crypto_identity) return nullptr;
    const bool ops = ref.type == "System.Security.Cryptography.CryptographicOperations" &&
        (ref.name == "FixedTimeEquals" || ref.name == "ZeroMemory");
    const bool rng = ref.type == "System.Security.Cryptography.RandomNumberGenerator" &&
        (ref.name == "Fill" || ref.name == "GetInt32");
    if ((!ops && !rng) || ref.signature.size() < 3 || ref.signature[0] != 0x00) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.catalog.has_simple_name("System.Security.Cryptography")) return nullptr;
    if (!index.catalog.has_simple_name("System.Private.CoreLib"))
        throw ParseError{5, 0, "crypto requires System.Private.CoreLib"};
    if (!index.catalog.has_simple_name("System.Runtime"))
        throw ParseError{5, 0, "crypto requires System.Runtime"};
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& crypto_mod = *index.modules.at(target.module);
    if (crypto_mod.identity != crypto_identity) throw ParseError{5, 0, "invalid crypto assembly"};
    const auto core_mod_idx = index.catalog.bind(core_identity);
    const auto& core_mod = *index.modules.at(core_mod_idx);
    if (core_mod.identity != core_identity) throw ParseError{5, 0, "invalid crypto core assembly"};
    for (const char* forwarded : {
             "System.Span`1", "System.ReadOnlySpan`1", "System.ArgumentException",
             "System.ArgumentOutOfRangeException", "System.IntPtr",
             "System.Runtime.InteropServices.MemoryMarshal"}) {
        if (index.catalog.resolve(runtime_identity, forwarded).module != core_mod_idx)
            throw ParseError{5, 0, "invalid crypto runtime forwarder"};
    }
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, crypto_mod.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != crypto_mod.image.mvid) throw ParseError{5, 0, "invalid crypto declaration"};
    auto& graph = index.cryptos[slot.method_token];
    if (!graph) graph = std::make_unique<typed::LinkedCrypto>(crypto_mod.view(), core_mod.view(), slot.method_token);
    if (graph->target().name != ref.name || graph->target().parameter_count != ref.signature[1])
        throw ParseError{5, 0, "conflicting crypto declaration"};
    index.crypto_sites.emplace(std::make_pair(&source.image, token), graph.get());
    return graph.get();
}

const typed::LinkedStringEdit* ManagedCalls::string_edit(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->string_edit_sites.find({&source, member});
    return it == index_->string_edit_sites.end() ? nullptr : it->second;
}

const typed::LinkedStringEdit* ManagedCalls::bind_string_edit(const typed::Module& source, uint32_t token) {
    if (const auto* bound = string_edit(source.image, token)) return bound;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        (ref.assembly != runtime_identity && ref.assembly != core_identity) || ref.type != "System.String" ||
        !((ref.name == "Replace" && (ref.signature == Tags{0x20, 2, 14, 3, 3} ||
                                     ref.signature == Tags{0x20, 2, 14, 14, 14})) ||
          (ref.name == "Insert" && ref.signature == Tags{0x20, 2, 14, 8, 14}) ||
          (ref.name == "CopyTo" && ref.signature == Tags{0x20, 4, 1, 8, 29, 3, 8, 8})))
        throw ParseError{5, 0, "invalid string edit reference"};
    const auto loaded = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == name;
        });
    };
    const bool has_core = loaded("System.Private.CoreLib");
    const bool has_runtime = loaded("System.Runtime");
    if (!has_core && !has_runtime) return nullptr;
    if (!has_core || (ref.assembly == runtime_identity && !has_runtime))
        throw ParseError{5, 0, "incomplete string edit dependencies"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity) throw ParseError{5, 0, "invalid string edit assembly"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid) throw ParseError{5, 0, "invalid string edit declaration"};
    auto& graph = index.string_edits[slot.method_token];
    if (!graph) graph = std::make_unique<typed::LinkedStringEdit>(core.view(), slot.method_token);
    if (graph->target().name != ref.name || graph->target().parameter_count != ref.signature[1])
        throw ParseError{5, 0, "conflicting string edit declaration"};
    index.string_edit_sites.emplace(std::make_pair(&source.image, token), graph.get());
    return graph.get();
}

const typed::LinkedStringOps* ManagedCalls::string_ops(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->string_ops_sites.find({&source, member});
    return it == index_->string_ops_sites.end() ? nullptr : it->second;
}

const typed::LinkedStringOps* ManagedCalls::bind_string_ops(const typed::Module& source, uint32_t token) {
    if (const auto* bound = string_ops(source.image, token)) return bound;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, token, ref))
        return nullptr;
    if (!typed::LinkedStringOps::matches_signature(source, token, ref))
        return nullptr;
    if (ref.assembly != runtime_identity && ref.assembly != core_identity)
        throw ParseError{5, 0, "invalid string op assembly"};
    const bool has_framework = std::any_of(images_.begin(), images_.end(), [](const Image* img) {
        return img && (img->assembly_name == "System.Runtime" || img->assembly_name == "System.Private.CoreLib");
    });
    if (!has_framework) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity) throw ParseError{5, 0, "invalid string op core assembly"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid) throw ParseError{5, 0, "invalid string op declaration"};
    auto& graph = index.string_ops[slot.method_token];
    if (!graph) graph = std::make_unique<typed::LinkedStringOps>(core.view(), slot.method_token);
    if (graph->target().name != ref.name || graph->target().parameter_count != ref.signature[1])
        throw ParseError{5, 0, "conflicting string op declaration"};
    index.string_ops_sites.emplace(std::make_pair(&source.image, token), graph.get());
    return graph.get();
}

const typed::LinkedShaHash* ManagedCalls::sha_hash(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->sha_hash_sites.find({&source, member});
    return it == index_->sha_hash_sites.end() ? nullptr : it->second;
}

const typed::LinkedShaHash* ManagedCalls::bind_sha_hash(const typed::Module& source, uint32_t token) {
    if (const auto* bound = sha_hash(source.image, token)) return bound;
    typed::LinkedShaHash::Request request{};
    if (!typed::LinkedShaHash::parse(source, token, request)) return nullptr;
    constexpr std::string_view crypto_identity =
        "System.Security.Cryptography, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        ref.assembly != crypto_identity ||
        (ref.type != "System.Security.Cryptography.SHA256" &&
         ref.type != "System.Security.Cryptography.SHA512"))
        throw ParseError{5, 0, "invalid System.Security.Cryptography SHA reference"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.catalog.has_simple_name("System.Security.Cryptography"))
        throw ParseError{5, 0, "SHA256/SHA512 requires System.Security.Cryptography"};
    if (!index.catalog.has_simple_name("System.Private.CoreLib"))
        throw ParseError{5, 0, "SHA256/SHA512 requires System.Private.CoreLib"};
    if (!index.catalog.has_simple_name("System.Runtime"))
        throw ParseError{5, 0, "SHA256/SHA512 requires System.Runtime"};
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(crypto_identity, ref.type);
    const auto& crypto = *index.modules.at(target.module);
    if (crypto.identity != crypto_identity || crypto.module_init || &crypto.image == &source.image)
        throw ParseError{5, 0, "invalid System.Security.Cryptography assembly"};
    const auto core_target = index.catalog.resolve(runtime_identity, "System.ReadOnlySpan`1");
    const auto& core = *index.modules.at(core_target.module);
    if (core.identity != core_identity || core.module_init || &core.image == &source.image)
        throw ParseError{5, 0, "invalid System.Private.CoreLib assembly for SHA"};
    for (const std::string_view forwarded : {"System.Span`1", "System.ArgumentException",
                                             "System.ArgumentNullException"}) {
        const auto fwd = index.catalog.resolve(runtime_identity, forwarded);
        if (fwd.module != core_target.module)
            throw ParseError{5, 0, "invalid System.Runtime forwarding for SHA"};
    }
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, crypto.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != crypto.image.mvid)
        throw ParseError{5, 0, "invalid SHA256/SHA512 declaration"};
    auto& graph = index.sha_hash_graphs[slot.method_token];
    if (!graph) graph = std::make_unique<typed::LinkedShaHash>(crypto.view(), core.view(), slot.method_token, request);
    if (graph->entry() != request.entry || graph->target().name != ref.name ||
        graph->target().parameter_count != request.signature.parameters.size())
        throw ParseError{5, 0, "conflicting SHA256/SHA512 declaration"};
    index.sha_hash_sites.emplace(std::make_pair(&source.image, token), graph.get());
    return graph.get();
}

const typed::LinkedHmacHash* ManagedCalls::hmac_hash(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->hmac_hash_sites.find({&source, member});
    return it == index_->hmac_hash_sites.end() ? nullptr : it->second;
}

const typed::LinkedHmacHash* ManagedCalls::bind_hmac_hash(const typed::Module& source, uint32_t token) {
    if (const auto* bound = hmac_hash(source.image, token)) return bound;
    typed::LinkedHmacHash::Request request{};
    if (!typed::LinkedHmacHash::parse(source, token, request)) return nullptr;
    constexpr std::string_view crypto_identity =
        "System.Security.Cryptography, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        ref.assembly != crypto_identity ||
        (ref.type != "System.Security.Cryptography.HMACSHA256" &&
         ref.type != "System.Security.Cryptography.HMACSHA512"))
        throw ParseError{5, 0, "invalid System.Security.Cryptography HMAC reference"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.catalog.has_simple_name("System.Security.Cryptography"))
        throw ParseError{5, 0, "HMACSHA256/HMACSHA512 requires System.Security.Cryptography"};
    if (!index.catalog.has_simple_name("System.Private.CoreLib"))
        throw ParseError{5, 0, "HMACSHA256/HMACSHA512 requires System.Private.CoreLib"};
    if (!index.catalog.has_simple_name("System.Runtime"))
        throw ParseError{5, 0, "HMACSHA256/HMACSHA512 requires System.Runtime"};
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(crypto_identity, ref.type);
    const auto& crypto = *index.modules.at(target.module);
    if (crypto.identity != crypto_identity || crypto.module_init || &crypto.image == &source.image)
        throw ParseError{5, 0, "invalid System.Security.Cryptography assembly"};
    const auto core_target = index.catalog.resolve(runtime_identity, "System.ReadOnlySpan`1");
    const auto& core = *index.modules.at(core_target.module);
    if (core.identity != core_identity || core.module_init || &core.image == &source.image)
        throw ParseError{5, 0, "invalid System.Private.CoreLib assembly for HMAC"};
    for (const std::string_view forwarded : {"System.Span`1", "System.ArgumentException",
                                             "System.ArgumentNullException"}) {
        const auto fwd = index.catalog.resolve(runtime_identity, forwarded);
        if (fwd.module != core_target.module)
            throw ParseError{5, 0, "invalid System.Runtime forwarding for HMAC"};
    }
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, crypto.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != crypto.image.mvid)
        throw ParseError{5, 0, "invalid HMACSHA256/HMACSHA512 declaration"};
    auto& graph = index.hmac_hash_graphs[slot.method_token];
    if (!graph) graph = std::make_unique<typed::LinkedHmacHash>(crypto.view(), core.view(), slot.method_token, request);
    if (graph->entry() != request.entry || graph->target().name != ref.name ||
        graph->target().parameter_count != request.signature.parameters.size())
        throw ParseError{5, 0, "conflicting HMACSHA256/HMACSHA512 declaration"};
    index.hmac_hash_sites.emplace(std::make_pair(&source.image, token), graph.get());
    return graph.get();
}

const typed::LinkedManifest* ManagedCalls::manifest(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->manifest_sites.find({&source, member});
    return it == index_->manifest_sites.end() ? nullptr : it->second;
}

const typed::LinkedManifest* ManagedCalls::bind_manifest(const typed::Module& source, uint32_t token) {
    if (const auto* bound = manifest(source.image, token)) return bound;
    MemberIdentity ref;
    constexpr std::string_view facade =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        (ref.assembly != facade && ref.assembly != core_identity) || ref.type != "System.Reflection.Assembly" ||
        ref.name != "GetManifestResourceStream" || ref.signature.size() < 5 ||
        ref.signature[0] != 0x20 || (ref.signature[1] != 1 && ref.signature[1] != 2)) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.catalog.has_simple_name("System.Private.CoreLib") ||
        (ref.assembly == facade && !index.catalog.has_simple_name("System.Runtime"))) return nullptr;
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity) throw ParseError{4, 0, "invalid manifest assembly"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid) throw ParseError{4, 0, "invalid manifest declaration"};
    auto& graph = index.manifests[slot.method_token];
    if (!graph) graph = std::make_unique<typed::LinkedManifest>(core.view(), slot.method_token);
    if (graph->namespaced() != (ref.signature[1] == 2))
        throw ParseError{4, 0, "conflicting manifest declaration"};
    index.manifest_sites.emplace(std::make_pair(&source.image, token), graph.get());
    return graph.get();
}

const typed::LinkedEncodingWide* ManagedCalls::encoding_wide(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->encoding_wide_sites.find({&source, member});
    return it == index_->encoding_wide_sites.end() ? nullptr : it->second;
}

const typed::LinkedEncodingWide* ManagedCalls::bind_encoding_wide(const typed::Module& source, uint32_t token) {
    if (const auto* bound = encoding_wide(source.image, token)) return bound;
    MemberIdentity ref;
    constexpr std::string_view encoding_extensions_identity =
        "System.Text.Encoding.Extensions, Version=10.0.0.0, Culture=neutral, "
        "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (metadata::read_member_identity(source.pe, source.tables, token, ref))
        throw ParseError{5, 0, "invalid wide encoding reference"};
    if (ref.type == "System.Text.UTF8Encoding" || ref.type == "System.Text.ASCIIEncoding" ||
        ref.type == "System.Text.UTF32Encoding")
        return nullptr;
    if ((ref.assembly != runtime_identity && ref.assembly != core_identity &&
         ref.assembly != encoding_extensions_identity) ||
        (ref.type != "System.Text.Encoding" && ref.type != "System.Text.UnicodeEncoding" &&
         ref.type != "System.Text.Latin1Encoding"))
        throw ParseError{5, 0, "invalid wide encoding reference"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto scope = std::string_view(ref.assembly).substr(0, ref.assembly.find(','));
    const bool has_scope = index.catalog.has_simple_name(scope);
    const bool has_core = index.catalog.has_simple_name("System.Private.CoreLib");
    if (ref.assembly == runtime_identity) {
        if (!has_scope && !has_core) return nullptr;
    } else if (!has_scope) {
        return nullptr;
    }
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || core.module_init)
        throw ParseError{5, 0, "invalid wide encoding assembly"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    const bool direct_base = ref.type == "System.Text.Encoding";
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.target_mvid != core.image.mvid ||
        (direct_base ? (slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid))
                     : (slot.hierarchy.size() != 1 && slot.hierarchy.size() != 2)))
        throw ParseError{5, 0, "invalid wide encoding declaration"};
    auto& graph = index.encodings_wide[slot.method_token];
    if (!graph) {
        if (!index.encoding_wide_program) {
            graph = std::make_unique<typed::LinkedEncodingWide>(core.view(), slot.method_token);
            index.encoding_wide_program = std::make_unique<typed::LinkedEncodingWide>(*graph, slot.method_token);
        } else {
            graph = std::make_unique<typed::LinkedEncodingWide>(*index.encoding_wide_program, slot.method_token);
        }
    }
    if (graph->target().name != ref.name) throw ParseError{5, 0, "conflicting wide encoding declaration"};
    index.encoding_wide_sites.emplace(std::make_pair(&source.image, token), graph.get());
    return graph.get();
}

const typed::LinkedRecord* ManagedCalls::record(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->records.find({&source, member});
    return it == index_->records.end() ? nullptr : it->second.get();
}

const typed::LinkedRecord* ManagedCalls::bind_record(const typed::Module& source, uint32_t member) {
    if (const auto* bound = record(source.image, member)) return bound;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, member, ref) ||
        (ref.assembly != runtime_identity && ref.assembly != core_identity)) return nullptr;
    const bool clone = ref.name == "Clone" && ref.signature == Tags{0x20, 0, 0x1c};
    const bool contract = ref.type == "System.ICloneable" && clone;
    const bool text = ref.type == "System.String" && clone;
    if (!contract && !text && ref.type != "System.Version") return nullptr;
    if (!(clone ||
          (ref.name == ".ctor" && ref.signature == Tags{0x20, 0, 1}) ||
          ((ref.name == "get_Major" || ref.name == "get_Minor" || ref.name == "get_Build" ||
            ref.name == "get_Revision") && ref.signature == Tags{0x20, 0, 8}) ||
          ((ref.name == "get_MajorRevision" || ref.name == "get_MinorRevision") &&
           ref.signature == Tags{0x20, 0, 6}))) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.catalog.has_simple_name("System.Private.CoreLib") ||
        !index.catalog.has_simple_name(std::string_view(ref.assembly).substr(0, ref.assembly.find(',')))) return nullptr;
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || core.module_init || &source.image == &core.image)
        throw ParseError{4, 0, "invalid record assembly"};
    const auto parent = source.tables.get(10, member & 0xffffffu, 0);
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), member,
                                                         core.signatures(), index.catalog);
    if ((parent & 7u) != 1 || slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid record declaration"};
    using typed::Kind;
    const auto face = 0x01000000u | (parent >> 3);
    std::unique_ptr<typed::LinkedRecord> binding;
    if (contract) {
        const auto owner = [&](const char* name) {
            const auto type = index.catalog.resolve(core_identity, name);
            if (type.module != target.module) throw ParseError{4, 0, "invalid core interface owner"};
            return 0x02000000u | type.type_rid;
        };
        const std::map<Kind, uint32_t> implementations{
            {Kind::AppDomain, owner("System.Version")}, {Kind::String, owner("System.String")},
            {Kind::Array, owner("System.Array")}, {Kind::Delegate, owner("System.Delegate")}
        };
        binding = std::make_unique<typed::LinkedRecord>(source, member, core.view(), slot.method_token,
                                                        typed::Type{Kind::Object, face}, implementations);
    } else {
        const auto receiver = text ? typed::Type{Kind::String} : typed::Type{Kind::AppDomain, face};
        binding = std::make_unique<typed::LinkedRecord>(core.view(), slot.method_token, slot.declaring_type, receiver);
    }
    return index.records.emplace(std::make_pair(&source.image, member), std::move(binding)).first->second.get();
}

const typed::LinkedStopwatch* ManagedCalls::stopwatch(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->stopwatches.find({&source, member});
    return it == index_->stopwatches.end() ? nullptr : it->second.get();
}

const typed::LinkedStopwatch* ManagedCalls::bind_stopwatch(const typed::Module& source, uint32_t member) {
    if (const auto* bound = stopwatch(source.image, member)) return bound;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, member, ref) ||
        ref.type != "System.Diagnostics.Stopwatch" ||
        (ref.assembly != runtime_identity && ref.assembly != extensions_identity &&
         ref.assembly != core_identity)) return nullptr;
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
            return image->assembly_name == "System.Private.CoreLib" ||
                   image->assembly_name == "System.Runtime" ||
                   image->assembly_name == "System.Runtime.Extensions";
        })) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || core.module_init || &source.image == &core.image)
        throw ParseError{4, 0, "invalid Stopwatch assembly"};
    index.require_runtime_provider(core, ref);
    const auto parent = source.tables.get(10, member & 0xffffffu, 0);
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), member,
                                                         core.signatures(), index.catalog);
    if ((parent & 7u) != 1 || slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid Stopwatch declaration"};
    auto binding = std::make_unique<typed::LinkedStopwatch>(core.view(), slot.method_token,
                                                            slot.declaring_type, false);
    return index.stopwatches.emplace(std::make_pair(&source.image, member), std::move(binding)).first->second.get();
}

const typed::LinkedStopwatch* ManagedCalls::stopwatch_field(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->stopwatch_fields.find({&source, member});
    return it == index_->stopwatch_fields.end() ? nullptr : it->second.get();
}

const typed::LinkedStopwatch* ManagedCalls::bind_stopwatch_field(const typed::Module& source, uint32_t member) {
    if (const auto* bound = stopwatch_field(source.image, member)) return bound;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, member, ref) ||
        ref.type != "System.Diagnostics.Stopwatch" ||
        (ref.assembly != runtime_identity && ref.assembly != extensions_identity &&
         ref.assembly != core_identity)) return nullptr;
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
            return image->assembly_name == "System.Private.CoreLib" ||
                   image->assembly_name == "System.Runtime" ||
                   image->assembly_name == "System.Runtime.Extensions";
        })) return nullptr;
    const bool freq = ref.name == "Frequency";
    const bool high_res = ref.name == "IsHighResolution";
    if (!freq && !high_res) return nullptr;
    const Tags expected_sig = freq ? Tags{0x06, 0x0a} : Tags{0x06, 0x02};
    if (ref.signature != expected_sig) throw ParseError{4, 0, "invalid Stopwatch field signature"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || core.module_init || &source.image == &core.image)
        throw ParseError{4, 0, "invalid Stopwatch field assembly"};
    index.require_runtime_provider(core, ref);
    const uint32_t owner_token = 0x02000000u | target.type_rid;
    const auto& t = core.view().tables;
    const uint32_t first = t.get(2, target.type_rid, 4);
    const uint32_t end = target.type_rid == t.count(2) ? t.count(4) + 1 : t.get(2, target.type_rid + 1, 4);
    uint32_t field_token = 0;
    for (uint32_t rid = first; rid < end; ++rid) {
        if (t.string(t.get(4, rid, 1)) != ref.name) continue;
        if (field_token || t.get(4, rid, 0) != 0x0036u) throw ParseError{4, 0, "invalid Stopwatch static FieldDef"};
        const auto sig = t.blob(t.get(4, rid, 2));
        if (sig.size != expected_sig.size() ||
            std::memcmp(core.image.bytes.data() + sig.offset, expected_sig.data(), expected_sig.size()) != 0)
            throw ParseError{4, 0, "mismatched Stopwatch static FieldDef signature"};
        field_token = 0x04000000u | rid;
    }
    if (!field_token) throw ParseError{4, 0, "missing Stopwatch static FieldDef"};
    auto binding = std::make_unique<typed::LinkedStopwatch>(core.view(), field_token, owner_token, true);
    return index.stopwatch_fields.emplace(std::make_pair(&source.image, member), std::move(binding)).first->second.get();
}

const typed::LinkedEnvironment* ManagedCalls::environment_readonly(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->environment_readonly_sites.find({&source, member});
    return it == index_->environment_readonly_sites.end() ? nullptr : it->second.get();
}

const typed::LinkedEnvironment* ManagedCalls::bind_environment_readonly(const typed::Module& source, uint32_t member) {
    if (const auto* bound = environment_readonly(source.image, member)) return bound;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, member, ref) ||
        ref.type != "System.Environment" ||
        (ref.assembly != runtime_identity && ref.assembly != extensions_identity &&
         ref.assembly != core_identity)) return nullptr;
    if (ref.name != "get_TickCount" && ref.name != "get_TickCount64" &&
        ref.name != "get_ProcessorCount" && ref.name != "get_ProcessId" &&
        ref.name != "get_SystemPageSize" && ref.name != "get_Is64BitProcess" &&
        ref.name != "get_Is64BitOperatingSystem" && ref.name != "get_NewLine" &&
        ref.name != "get_HasShutdownStarted") return nullptr;
    // Standalone plans predate framework loading; preserve bare-load compatibility
    // when no framework image is registered. Once any platform image is supplied,
    // a missing, duplicate, or tampered partner is a hard refusal (no native downgrade).
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
            return image->assembly_name == "System.Private.CoreLib" ||
                   image->assembly_name == "System.Runtime" ||
                   image->assembly_name == "System.Runtime.Extensions";
        })) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || core.module_init || &source.image == &core.image)
        throw ParseError{4, 0, "invalid Environment assembly"};
    index.require_runtime_provider(core, ref);
    const auto parent = source.tables.get(10, member & 0xffffffu, 0);
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), member,
                                                         core.signatures(), index.catalog);
    if ((parent & 7u) != 1 || slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid Environment declaration"};
    auto binding = std::make_unique<typed::LinkedEnvironment>(core.view(), slot.method_token, slot.declaring_type);
    return index.environment_readonly_sites.emplace(std::make_pair(&source.image, member), std::move(binding))
        .first->second.get();
}

const typed::LinkedVersion* ManagedCalls::version(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->versions.find({&source, member});
    return it == index_->versions.end() ? nullptr : it->second.get();
}

const typed::LinkedVersion* ManagedCalls::bind_version(const typed::Module& source, uint32_t member) {
    if (const auto* bound = version(source.image, member)) return bound;
    if ((member >> 24) != 10) return nullptr;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, member, ref) ||
        (ref.assembly != runtime_identity && ref.assembly != core_identity) ||
        !typed::LinkedVersion::candidate(ref)) return nullptr;

    // Parse caller-side Version signature against source.tables before checking dependencies.
    const auto parent = source.tables.get(10, member & 0xffffffu, 0);
    if ((parent & 7u) != 1u) return nullptr;
    const uint32_t face = 0x01000000u | (parent >> 3);
    using typed::Kind;
    using typed::Type;
    const Type owner{Kind::AppDomain, face};
    const Type integer{Kind::I32}, text{Kind::String}, object{Kind::Object};
    typed::Shape shape(source, source.tables.blob(source.tables.get(10, member & 0xffffffu, 2)));
    const auto same_ver = [&](typed::Shape& s) {
        uint32_t ref_tok = 0;
        return s.take({0x12}) && s.type_ref(ref_tok) && ref_tok == face;
    };
    const auto span_arg = [](typed::Shape& s, bool read_only) -> Type {
        if (!s.take({0x15, 0x11}) || !s.runtime(read_only ? "ReadOnlySpan`1" : "Span`1") || !s.take({1})) return {};
        auto copy = s;
        if (copy.take({3})) {
            s.take({3});
            return {read_only ? Kind::ReadOnlyCharSpan : Kind::CharSpan};
        }
        if (s.take({5})) return {read_only ? Kind::ReadOnlyByteSpan : Kind::ByteSpan};
        return {};
    };
    typed::Signature sig{};
    Type recv{};
    bool matched = false;
    const auto set_sig = [&](Type ret, std::initializer_list<Type> params, bool inst) {
        sig = {ret, params, inst};
        recv = inst ? owner : Type{};
        matched = true;
    };
    const auto& n = ref.name;
    if (n == ".ctor") {
        if (shape.end({0x20, 1, 1, 0x0e})) set_sig({}, {text}, true);
        else if (shape.end({0x20, 2, 1, 8, 8})) set_sig({}, {integer, integer}, true);
        else if (shape.end({0x20, 3, 1, 8, 8, 8})) set_sig({}, {integer, integer, integer}, true);
        else if (shape.end({0x20, 4, 1, 8, 8, 8, 8})) set_sig({}, {integer, integer, integer, integer}, true);
    } else if (n == "GetHashCode") {
        if (shape.end({0x20, 0, 8})) set_sig(integer, {}, true);
    } else if (n == "ToString") {
        if (shape.end({0x20, 0, 0x0e})) set_sig(text, {}, true);
        else if (shape.end({0x20, 1, 0x0e, 8})) set_sig(text, {integer}, true);
    } else if (n == "CompareTo") {
        if (shape.end({0x20, 1, 8, 0x1c})) set_sig(integer, {object}, true);
        else if (shape.take({0x20, 1, 8}) && same_ver(shape) && shape.end()) set_sig(integer, {owner}, true);
    } else if (n == "Equals") {
        if (shape.end({0x20, 1, 2, 0x1c})) set_sig(integer, {object}, true);
        else if (shape.take({0x20, 1, 2}) && same_ver(shape) && shape.end()) set_sig(integer, {owner}, true);
    } else if (n == "op_Equality" || n == "op_Inequality" || n == "op_LessThan" ||
               n == "op_LessThanOrEqual" || n == "op_GreaterThan" || n == "op_GreaterThanOrEqual") {
        if (shape.take({0, 2, 2}) && same_ver(shape) && same_ver(shape) && shape.end())
            set_sig(integer, {owner, owner}, false);
    } else if (n == "TryFormat") {
        auto copy = shape;
        const bool with_count = copy.take({0x20, 3, 2});
        if (shape.take({0x20, static_cast<uint8_t>(with_count ? 3 : 2), 2})) {
            const auto target = span_arg(shape, false);
            if (target.kind != Kind::Void && (!with_count || shape.take({8})) && shape.end({0x10, 8})) {
                if (with_count) set_sig(integer, {target, integer, {Kind::ByRef}}, true);
                else set_sig(integer, {target, {Kind::ByRef}}, true);
            }
        }
    } else if (n == "Parse") {
        if (shape.take({0, 1}) && same_ver(shape)) {
            auto copy = shape;
            if (copy.end({0x0e})) set_sig(owner, {text}, false);
            else {
                const auto input = span_arg(shape, true);
                if (input.kind != Kind::Void && shape.end()) set_sig(owner, {input}, false);
            }
        }
    } else if (n == "TryParse") {
        if (shape.take({0, 2, 2})) {
            auto copy = shape;
            Type input = text;
            if (copy.take({0x0e})) shape.take({0x0e});
            else input = span_arg(shape, true);
            if (input.kind != Kind::Void && shape.take({0x10}) && same_ver(shape) && shape.end())
                set_sig(integer, {input, {Kind::ReferenceAddress, face}}, false);
        }
    }
    if (!matched) return nullptr;

    const auto loaded = [&](std::string_view simple) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == simple;
        });
    };
    const auto req_asm = std::string_view(ref.assembly).substr(0, ref.assembly.find(','));
    if (!loaded("System.Private.CoreLib") || !loaded(req_asm)) {
        // Keep bare-load standalone execution intact when no framework images are loaded;
        // once either facade or CoreLib is loaded, refuse incomplete dependencies.
        if (loaded("System.Private.CoreLib") || loaded("System.Runtime"))
            throw ParseError{5, 0, "incomplete version dependencies"};
        return nullptr;
    }

    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || core.module_init || &source.image == &core.image)
        throw ParseError{4, 0, "invalid version assembly"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), member,
                                                         core.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid version declaration"};
    auto& program = index.version_programs[&core.image];
    if (!program) program = typed::LinkedVersion::prepare(core.view());
    auto binding = std::make_unique<typed::LinkedVersion>(program, slot.method_token, recv, std::move(sig));
    return index.versions.emplace(std::make_pair(&source.image, member), std::move(binding)).first->second.get();
}

const typed::LinkedVersion* ManagedCalls::bind_version_override(const typed::Module& source, uint32_t member) {
    if (const auto* bound = version(source.image, member)) return bound;
    if ((member >> 24) != 10) return nullptr;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, member, ref) ||
        (ref.assembly != runtime_identity && ref.assembly != core_identity) ||
        ref.type != "System.Object") return nullptr;

    using typed::Kind;
    using typed::Type;
    typed::Shape shape(source, source.tables.blob(source.tables.get(10, member & 0xffffffu, 2)));
    typed::Signature sig{};
    if (ref.name == "ToString" && shape.end({0x20, 0, 0x0e})) sig = {{Kind::String}, {}, true};
    else if (ref.name == "Equals" && shape.end({0x20, 1, 2, 0x1c})) sig = {{Kind::I32}, {{Kind::Object}}, true};
    else if (ref.name == "GetHashCode" && shape.end({0x20, 0, 8})) sig = {{Kind::I32}, {}, true};
    else return nullptr;

    const auto loaded = [&](std::string_view simple) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == simple;
        });
    };
    const auto req_asm = std::string_view(ref.assembly).substr(0, ref.assembly.find(','));
    if (!loaded("System.Private.CoreLib") || !loaded(req_asm)) {
        if (loaded("System.Private.CoreLib") || loaded("System.Runtime"))
            throw ParseError{5, 0, "incomplete version dependencies"};
        return nullptr;
    }

    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, "System.Version");
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || core.module_init || &source.image == &core.image)
        throw ParseError{4, 0, "invalid version assembly"};
    // Verify the caller's System.Object virtual slot resolves cleanly in CoreLib too.
    const auto obj_slot = metadata::resolve_method_hierarchy(from.signatures(), member,
                                                             core.signatures(), index.catalog);
    const auto obj_type = index.catalog.resolve(ref.assembly, "System.Object");
    if (obj_slot.referenced_module != core.index || obj_slot.declaring_module != core.index ||
        obj_slot.hierarchy.size() != 1 || obj_slot.declaring_type != (0x02000000u | obj_type.type_rid) ||
        obj_slot.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid version object override"};
    auto& program = index.version_programs[&core.image];
    if (!program) program = typed::LinkedVersion::prepare(core.view());
    const uint32_t method_token = typed::LinkedVersion::object_override_token(*program, ref.name);
    if (!method_token) return nullptr;
    auto binding = std::make_unique<typed::LinkedVersion>(program, method_token, Type{Kind::Object}, std::move(sig));
    return index.versions.emplace(std::make_pair(&source.image, member), std::move(binding)).first->second.get();
}

const typed::LinkedOs* ManagedCalls::os(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->os_sites.find({&source, member});
    return it == index_->os_sites.end() ? nullptr : it->second.get();
}

const typed::LinkedOs* ManagedCalls::bind_os(const typed::Module& source, uint32_t member) {
    if (const auto* bound = os(source.image, member)) return bound;
    MemberIdentity ref;
    if (member >> 24 != 10 || !contains_image(source.image) ||
        metadata::read_member_identity(source.pe, source.tables, member, ref) ||
        ref.type != "System.OperatingSystem") return nullptr;
    const bool platform = ref.name == "IsOSPlatform";
    if (!platform && !typed::os_il::is_platform_guard(ref.name)) return nullptr;
    // Standalone plans predate framework loading. Once any platform image is
    // loaded, missing/duplicate/tampered dependencies must refuse with no
    // downgrade to legacy native OperatingSystem shortcuts.
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
            return image->assembly_name == "System.Private.CoreLib" ||
                   image->assembly_name == "System.Runtime" ||
                   image->assembly_name == "System.Runtime.Extensions";
        })) return nullptr;
    if (ref.assembly != runtime_identity && ref.assembly != extensions_identity &&
        ref.assembly != core_identity)
        throw ParseError{4, 0, "invalid OperatingSystem assembly identity"};
    if (ref.signature != (platform ? Tags{0, 1, 2, 0x0e} : Tags{0, 0, 2}))
        throw ParseError{4, 0, "invalid OperatingSystem signature"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || core.module_init || &source.image == &core.image)
        throw ParseError{4, 0, "invalid OperatingSystem assembly"};
    const auto parent = source.tables.get(10, member & 0xffffffu, 0);
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), member,
                                                         core.signatures(), index.catalog);
    if ((parent & 7u) != 1 || slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid OperatingSystem declaration"};
    index.require_runtime_provider(core, ref);
    auto binding = std::make_unique<typed::LinkedOs>(core.view(), slot.method_token, slot.declaring_type);
    return index.os_sites.emplace(std::make_pair(&source.image, member), std::move(binding)).first->second.get();
}

const typed::LinkedRuntimeInfo* ManagedCalls::runtime_info(const Image& source, uint32_t member,
                                                           uint32_t constraint) const {
    if (!index_) return nullptr;
    const auto it = index_->runtime_info_sites.find({&source, member, constraint});
    return it == index_->runtime_info_sites.end() ? nullptr : it->second.get();
}

const typed::LinkedRuntimeInfo* ManagedCalls::bind_runtime_info(const typed::Module& source, uint32_t member,
                                                                uint32_t constraint) {
    if (const auto* bound = runtime_info(source.image, member, constraint)) return bound;
    if ((member >> 24) != 10 || !contains_image(source.image)) return nullptr;
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, member, ref)) return nullptr;

    const auto has_framework = [&] {
        return std::any_of(images_.begin(), images_.end(), [](const Image* image) {
            return image->assembly_name == "System.Runtime" ||
                   image->assembly_name == "System.Private.CoreLib" ||
                   image->assembly_name == "System.Runtime.InteropServices.RuntimeInformation";
        });
    };
    const auto check_unique_framework = [&] {
        size_t core_count = 0, runtime_count = 0, rtinfo_count = 0;
        for (const auto* image : images_) {
            if (image->assembly_name == "System.Private.CoreLib") ++core_count;
            else if (image->assembly_name == "System.Runtime") ++runtime_count;
            else if (image->assembly_name == "System.Runtime.InteropServices.RuntimeInformation") ++rtinfo_count;
        }
        if (core_count > 1 || runtime_count > 1 || rtinfo_count > 1)
            throw ParseError{4, 0, "duplicate runtime info framework assembly"};
    };
    const auto valid_assembly = [](std::string_view id) {
        return id == runtime_identity || id == core_identity || id == runtime_info_identity;
    };

    if (constraint) {
        const auto crid = constraint & 0xffffffu;
        if ((constraint >> 24) != 1 || !crid || crid > source.tables.count(1)) return nullptr;
        const auto cname = source.tables.string(source.tables.get(1, crid, 1));
        const auto cns = source.tables.string(source.tables.get(1, crid, 2));
        if (cname != "OSPlatform" || cns != "System.Runtime.InteropServices" || ref.type != "System.Object" ||
            (ref.name != "Equals" && ref.name != "GetHashCode" && ref.name != "ToString"))
            return nullptr;
        if (!has_framework()) return nullptr;
        check_unique_framework();
        const auto cscope = source.tables.get(1, crid, 0);
        if ((cscope & 3u) != 2 || !(cscope >> 2) || (cscope >> 2) > source.tables.count(35))
            throw ParseError{4, 0, "invalid OSPlatform constraint scope"};
        const auto casm = metadata::read_assembly_ref(source.pe, source.tables, cscope >> 2);
        if (!valid_assembly(casm) || (ref.assembly != runtime_identity && ref.assembly != core_identity))
            throw ParseError{4, 0, "invalid constrained OSPlatform assembly identity"};
        const Tags expected = ref.name == "Equals" ? Tags{0x20, 1, 2, 0x1c}
                            : ref.name == "GetHashCode" ? Tags{0x20, 0, 8}
                            : Tags{0x20, 0, 0x0e};
        if (ref.signature != expected)
            throw ParseError{4, 0, "invalid constrained OSPlatform signature"};
        if (!index_) index_ = std::make_unique<Index>(images_);
        auto& index = *index_;
        const auto os_target = index.catalog.resolve(casm, "System.Runtime.InteropServices.OSPlatform");
        const auto obj_target = index.catalog.resolve(ref.assembly, "System.Object");
        const auto& core = *index.modules.at(os_target.module);
        if (core.identity != core_identity || core.module_init || &source.image == &core.image ||
            obj_target.module != os_target.module)
            throw ParseError{4, 0, "invalid constrained OSPlatform implementation"};
        index.require_runtime_provider(core, ref);
        MemberIdentity cref = ref;
        cref.assembly = casm;
        index.require_runtime_provider(core, cref);
        const uint32_t os_owner = 0x02000000u | os_target.type_rid;
        const auto& t = core.tables;
        const auto first = t.get(2, os_target.type_rid, 5);
        const auto end = os_target.type_rid == t.count(2) ? t.count(6) + 1 : t.get(2, os_target.type_rid + 1, 5);
        uint32_t override_token = 0;
        for (uint32_t mrid = first; mrid < end; ++mrid) {
            const auto& m = core.image.methods.at(mrid - 1);
            if (m.name == ref.name && m.signature_size == expected.size() &&
                std::equal(expected.begin(), expected.end(), core.image.bytes.data() + m.signature_offset)) {
                override_token = m.token;
                break;
            }
        }
        if (!override_token) throw ParseError{4, 0, "missing OSPlatform virtual override"};
        auto binding = std::make_unique<typed::LinkedRuntimeInfo>(core.view(), override_token, os_owner, true);
        return index.runtime_info_sites
            .emplace(std::make_tuple(&source.image, member, constraint), std::move(binding))
            .first->second.get();
    }

    const bool os = ref.type == "System.Runtime.InteropServices.OSPlatform" &&
        (ref.name == "get_FreeBSD" || ref.name == "get_Linux" || ref.name == "get_OSX" ||
         ref.name == "get_Windows" || ref.name == "Create" || ref.name == "Equals" ||
         ref.name == "GetHashCode" || ref.name == "ToString" ||
         ref.name == "op_Equality" || ref.name == "op_Inequality");
    const bool info = ref.type == "System.Runtime.InteropServices.RuntimeInformation" &&
        (ref.name == "get_ProcessArchitecture" || ref.name == "get_OSArchitecture" ||
         ref.name == "IsOSPlatform" || ref.name == "get_FrameworkDescription" ||
         ref.name == "get_OSDescription");
    if (!os && !info) return nullptr;
    if (!has_framework()) return nullptr;
    check_unique_framework();
    if (!valid_assembly(ref.assembly))
        throw ParseError{4, 0, "invalid runtime info assembly identity"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto& from = *index.by_image.at(&source.image);
    const auto target = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || core.module_init || &source.image == &core.image)
        throw ParseError{4, 0, "invalid runtime info assembly"};
    const auto parent = source.tables.get(10, member & 0xffffffu, 0);
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), member,
                                                         core.signatures(), index.catalog);
    if ((parent & 7u) != 1 || slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid runtime info declaration"};
    index.require_runtime_provider(core, ref);
    auto binding = std::make_unique<typed::LinkedRuntimeInfo>(core.view(), slot.method_token,
                                                              slot.declaring_type, false);
    return index.runtime_info_sites
        .emplace(std::make_tuple(&source.image, member, 0u), std::move(binding))
        .first->second.get();
}

const typed::LinkedTypeTest* ManagedCalls::type_test(const Image& source, uint32_t member) const {
    if (!index_ || !index_->type_test_sites.count({&source, member})) return nullptr;
    return index_->type_test.get();
}

const typed::LinkedDecimalCalc* ManagedCalls::decimal_calc(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto it = index_->decimal_calc_sites.find({&source, member});
    return it == index_->decimal_calc_sites.end() ? nullptr : it->second.get();
}

const typed::LinkedDecimalCalc* ManagedCalls::bind_decimal_calc(const typed::Module& source, uint32_t member) {
    if (const auto* bound = decimal_calc(source.image, member)) return bound;
    typed::DecimalCalcRequest req;
    if (!typed::DecimalCalcRequest::parse(source, member, req)) return nullptr;
    const bool has_framework = std::any_of(images_.begin(), images_.end(), [](const Image* image) {
        return image->assembly_name == "System.Runtime" || image->assembly_name == "System.Private.CoreLib";
    });
    if (!has_framework) return nullptr;
    if (req.invalid_signature) throw ParseError{5, 0, "invalid Decimal arithmetic signature"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto from_it = index.by_image.find(&source.image);
    if (from_it == index.by_image.end()) throw ParseError{5, 0, "unregistered Decimal caller image"};
    const auto& from = *from_it->second;
    const auto owner_assembly = metadata::read_assembly_ref(source.pe, source.tables, req.owner_assembly);
    const std::string_view owner_name = req.math_owner ? "System.Math" : "System.Decimal";
    const auto target = index.catalog.resolve(owner_assembly, owner_name);
    const auto& core = *index.modules.at(target.module);
    if (core.identity != core_identity || core.module_init)
        throw ParseError{4, 0, "invalid Decimal calculation assembly"};
    const auto dec_def = index.catalog.resolve(core_identity, "System.Decimal");
    if (dec_def.module != target.module) throw ParseError{4, 0, "mismatched CoreLib Decimal type"};
    const auto check_type_ref = [&](uint32_t tok, std::string_view expected_name, uint32_t expected_rid) {
        const uint32_t tbl = tok >> 24;
        const uint32_t rid = tok & 0xffffffu;
        if (tbl == 2) {
            if (&source.image != &core.image || rid != expected_rid)
                throw ParseError{4, 0, "invalid Decimal TypeDef operand"};
            return;
        }
        if (tbl != 1 || !rid || rid > source.tables.count(1))
            throw ParseError{4, 0, "invalid Decimal TypeRef operand"};
        const uint32_t scope = source.tables.get(1, rid, 0);
        if ((scope & 3u) != 2 || !(scope >> 2))
            throw ParseError{4, 0, "invalid Decimal TypeRef scope"};
        const auto ns = source.tables.string(source.tables.get(1, rid, 2));
        const auto name = source.tables.string(source.tables.get(1, rid, 1));
        if (ns != "System" || name != expected_name)
            throw ParseError{4, 0, "unexpected Decimal signature type"};
        const auto asm_id = metadata::read_assembly_ref(source.pe, source.tables, scope >> 2);
        const auto resolved = index.catalog.resolve(asm_id, std::string("System.") + std::string(expected_name));
        if (resolved.module != target.module || resolved.type_rid != expected_rid)
            throw ParseError{4, 0, "mismatched Decimal signature target"};
    };
    for (const uint32_t tok : req.decimal_refs) check_type_ref(tok, "Decimal", dec_def.type_rid);
    if (req.mode_ref) {
        const auto mr_def = index.catalog.resolve(core_identity, "System.MidpointRounding");
        if (mr_def.module != target.module) throw ParseError{4, 0, "mismatched CoreLib MidpointRounding"};
        check_type_ref(req.mode_ref, "MidpointRounding", mr_def.type_rid);
    }
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), member,
                                                         core.signatures(), index.catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid Decimal calculation declaration"};
    if (!index.decimal_calc_program)
        index.decimal_calc_program = typed::LinkedDecimalCalc::bind_program(core.view());
    auto binding = std::make_unique<typed::LinkedDecimalCalc>(
        index.decimal_calc_program, slot.method_token, req.op, req.math_owner);
    return index.decimal_calc_sites.emplace(
        std::make_pair(&source.image, member), std::move(binding)).first->second.get();
}

const typed::LinkedTypeTest* ManagedCalls::bind_type_test(const typed::Module& source, uint32_t token) {
    if (const auto* bound = type_test(source.image, token)) return bound;
    MemberIdentity ref;
    constexpr std::string_view facade =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        (ref.assembly != facade && ref.assembly != core_identity) || ref.type != "System.Type" ||
        ref.name != "IsInstanceOfType" || ref.signature != Tags{0x20,1,2,0x1c}) return nullptr;
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
            return image->assembly_name == "System.Private.CoreLib";
        })) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);
    const auto target = index_->catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index_->modules.at(target.module);
    if (core.identity != core_identity) throw ParseError{4, 0, "invalid cast assembly"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index_->catalog);
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | target.type_rid) ||
        slot.target_mvid != core.image.mvid) throw ParseError{4, 0, "invalid cast declaration"};
    if (!index_->type_test)
        index_->type_test = std::make_unique<typed::LinkedTypeTest>(core.view(), slot.method_token);
    index_->type_test_sites.emplace(&source.image, token);
    return index_->type_test.get();
}

const typed::LinkedEncodingUtf32* ManagedCalls::encoding_utf32(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto found = index_->encoding_utf32_sites.find({&source, member});
    return found == index_->encoding_utf32_sites.end() ? nullptr : found->second;
}

const typed::LinkedEncodingUtf32* ManagedCalls::bind_encoding_utf32(const typed::Module& source, uint32_t token) {
    if (const auto* bound = encoding_utf32(source.image, token)) return bound;
    MemberIdentity ref;
    constexpr std::string_view facade =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    constexpr std::string_view extensions =
        "System.Text.Encoding.Extensions, Version=10.0.0.0, Culture=neutral, "
        "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (metadata::read_member_identity(source.pe, source.tables, token, ref)) return nullptr;
    if (ref.assembly != facade && ref.assembly != core_identity && ref.assembly != extensions) return nullptr;
    if (ref.type != "System.Text.Encoding" && ref.type != "System.Text.UTF32Encoding") return nullptr;
    size_t core_count = 0;
    bool has_runtime = false;
    bool has_extensions = false;
    for (const Image* image : images_) {
        if (image->assembly_name == "System.Private.CoreLib") ++core_count;
        else if (image->assembly_name == "System.Runtime") has_runtime = true;
        else if (image->assembly_name == "System.Text.Encoding.Extensions") has_extensions = true;
    }
    if (!core_count && !has_runtime && !has_extensions) return nullptr;
    if (ref.assembly == extensions && !has_extensions) return nullptr;
    if (!core_count) throw ParseError{4, 0, "missing CoreLib for utf32 encoding"};
    if (core_count > 1) throw ParseError{4, 0, "duplicate CoreLib for utf32 encoding"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);
    const auto target = index_->catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index_->modules.at(target.module);
    if (core.identity != core_identity) throw ParseError{4, 0, "invalid utf32 encoding assembly"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index_->catalog);
    const auto owner_token = 0x02000000u | target.type_rid;
    const bool exact_owner = slot.declaring_type == owner_token;
    const bool inherited_base = ref.type == "System.Text.UTF32Encoding" && slot.hierarchy.size() == 2 &&
                                slot.declaring_module == target.module;
    if (slot.referenced_module != target.module || slot.declaring_module != target.module ||
        (!exact_owner && !inherited_base) || slot.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid utf32 encoding declaration"};
    auto& graph = index_->encoding_utf32_graphs[slot.method_token];
    if (!graph) {
        if (!index_->encoding_utf32_shared) {
            index_->encoding_utf32_shared =
                std::make_unique<typed::LinkedEncodingUtf32>(core.view(), slot.method_token);
        }
        graph = std::make_unique<typed::LinkedEncodingUtf32>(*index_->encoding_utf32_shared, slot.method_token);
    }
    index_->encoding_utf32_sites.emplace(std::make_pair(&source.image, token), graph.get());
    return graph.get();
}

const typed::LinkedInterpolation* ManagedCalls::interpolation(const Image& source, uint32_t member,
                                                               uint32_t constraint, uint32_t specialization) const {
    if (!index_) return nullptr;
    const auto found = index_->interpolations.find({&source, member, constraint, specialization});
    return found == index_->interpolations.end() ? nullptr : found->second.get();
}

size_t ManagedCalls::bind_interpolation(const typed::Module& source, uint32_t token, const typed::Call& call,
                                        uint32_t constraint) {
    if (constraint == typed::enum_object_tostring_spec) {
        return call.builtin == typed::Builtin::StringToString && token == call.method
            ? link_interpolation(source, token, token, call, 0, typed::enum_object_tostring_spec) : 0;
    }
    if (typed::integer_try_format::candidate(call))
        return token == call.method ? link_interpolation(source, token, token, call, constraint,
                                                         typed::integer_try_format::specialization(call)) : 0;
    if (!typed::LinkedInterpolation::candidate(call)) return 0;
    uint32_t member = token;
    if (token >> 24 == 43) {
        // Check the closed MethodSpec before resolving the open MemberRef
        // below, including its declaring scope, generic arity and full signature.
        const auto row = token & 0xffffffu;
        if (!row || row > source.tables.count(43)) throw ParseError{3, 0, "invalid handler MethodSpec"};
        const auto coded = source.tables.get(43, row, 0);
        const auto spec = source.tables.blob(source.tables.get(43, row, 1));
        const auto argument = call.id - static_cast<uint32_t>(typed::Interpolation::Scalar);
        if (!(coded & 1) || ((argument < 2 || argument > 11) && argument != 14) ||
            !typed::Shape(source, spec).end({0x0a, 1, static_cast<uint8_t>(argument)}))
            throw ParseError{5, 0, "unsupported handler MethodSpec"};
        member = 0x0a000000u | (coded >> 1);
    }
    return link_interpolation(source, token, member, call, constraint, 0);
}

size_t ManagedCalls::bind_scoped_interpolation(const typed::Module& source, uint32_t token,
                                               const typed::Function& caller, typed::Call& result) {
    typed::Call call;
    const auto member = typed::interpolation_member(source, token, caller, call);
    if (!member || !typed::LinkedInterpolation::candidate(call)) return 0;
    const auto bytes = link_interpolation(source, token, member, call, 0, call.id);
    if (bytes) result = std::move(call);
    return bytes;
}

size_t ManagedCalls::link_interpolation(const typed::Module& source, uint32_t token, uint32_t member,
                                        const typed::Call& call, uint32_t constraint, uint32_t specialization) {
    if (member >> 24 != 10) return 0;
    // TryWrite's handler is a nested TypeRef. Resolve the entire path and
    // its outer AssemblyRef before following any type forwarders.
    const auto rid = member & 0xffffffu;
    const auto parent = source.tables.get(10, rid, 0);
    if ((parent & 7u) != 1) return 0;
    const auto path = metadata::read_reference_path(source.tables, 0x01000000u | (parent >> 3));
    if (!path.assembly_ref) return 0;
    const auto assembly = metadata::read_assembly_ref(source.pe, source.tables, path.assembly_ref);
    const auto name = source.tables.string(source.tables.get(10, rid, 1));
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.catalog.has_simple_name("System.Private.CoreLib") ||
        !index.catalog.has_simple_name(std::string_view(assembly).substr(0, assembly.find(',')))) return 0;
    if (const auto* existing = interpolation(source.image, token, constraint, specialization)) return existing->bytes();

    const auto& from = *index.by_image.at(&source.image);
    const auto type = index.catalog.resolve(assembly, path.type);
    const auto& core = *index.modules.at(type.module);
    if (core.identity != core_identity || core.module_init)
        throw ParseError{5, 0, "wrong interpolation owner"};
    const auto selected = metadata::resolve_method_hierarchy(from.signatures(), member,
                                                            core.signatures(), index.catalog);
    if (selected.hierarchy.size() != 1 || selected.referenced_module != type.module ||
        selected.declaring_module != type.module || selected.declaring_type != (0x02000000u | type.type_rid) ||
        selected.target_mvid != core.image.mvid)
        throw ParseError{5, 0, "invalid interpolation method binding"};
    const auto& method = core.image.methods.at((selected.method_token & 0xffffffu) - 1);
    if (method.token != selected.method_token || method.type != path.type || method.name != name)
        throw ParseError{5, method.signature_offset, "invalid interpolation target"};
    const bool integer_format = typed::integer_try_format::candidate(call);
    const bool enum_object_override = specialization == typed::enum_object_tostring_spec;
    const bool enum_constrained = constraint != 0 && typed::enum_constrained_format(call);
    if (specialization && !integer_format && !enum_object_override) {
        metadata::TypeNode argument{};
        const auto scalar = static_cast<uint32_t>(typed::Interpolation::Scalar);
        argument.kind = static_cast<metadata::ElementType>(specialization - scalar);
        metadata::validate_generic_method_constraints(core.pe, core.tables, method.token, {}, {argument});
    }
    const auto* body = &method;
    auto find_enum_override = [&](const Method& slot) -> const Method* {
        const auto actual = index.catalog.resolve(assembly, "System.Enum");
        if (actual.module != type.module) throw ParseError{5, 0, "invalid enum override module"};
        const Method* found = nullptr;
        const auto& bytes = core.image.bytes;
        metadata::ByteReader(bytes).require(slot.signature_offset, slot.signature_size, "enum slot signature");
        for (const auto& candidate : core.image.methods) {
            if (candidate.name != slot.name || candidate.type != "System.Enum" ||
                (candidate.flags & 0x57u) != 0x46u || candidate.signature_size != slot.signature_size ||
                core.view().owners.at(candidate.token) != (0x02000000u | actual.type_rid)) continue;
            metadata::ByteReader(bytes).require(candidate.signature_offset, candidate.signature_size,
                                                "enum override signature");
            const auto* first = bytes.data() + slot.signature_offset;
            if (!std::equal(first, first + slot.signature_size, bytes.data() + candidate.signature_offset)) continue;
            if (found) throw ParseError{5, candidate.signature_offset, "ambiguous enum override"};
            found = &candidate;
        }
        if (!found) throw ParseError{5, slot.signature_offset, "missing enum override"};
        return found;
    };
    if (integer_format) {
        body = &typed::LinkedInterpolation::integer_target(core.view(), method, call, constraint != 0);
    } else if (enum_object_override) {
        if (constraint || call.builtin != typed::Builtin::StringToString || path.type != "System.Object" ||
            method.name != "ToString" || method.flags != 0x1c6u || method.signature_size != 3)
            throw ParseError{5, method.signature_offset, "invalid enum object slot"};
        body = find_enum_override(method);
    } else if (enum_constrained) {
        typed::Call checked;
        if (!typed::bind_constrained_enum_format(source, token, constraint, checked) ||
            checked.id != call.id || checked.owner != call.owner ||
            checked.signature.parameters != call.signature.parameters)
            throw ParseError{5, method.signature_offset, "invalid constrained enum format slot"};
        if (path.type == "System.Enum") {
            body = &method;
        } else if (path.type == "System.Object" || path.type == "System.IFormattable") {
            if (!(method.flags & 0x40u)) throw ParseError{5, method.signature_offset, "invalid enum virtual slot"};
            body = find_enum_override(method);
        } else {
            throw ParseError{5, method.signature_offset, "invalid constrained enum owner"};
        }
    } else if (constraint) {
        // Roslyn emits constrained. DefaultInterpolatedStringHandler followed
        // by callvirt Object.ToString. Verify both identities and the actual
        // override of that slot before the pinned implementation check.
        typed::Call checked;
        if (!typed::bind_constrained_interpolated(source, token, constraint, checked) ||
            checked.id != call.id || path.type != "System.Object" || !(method.flags & 0x40u))
            throw ParseError{5, method.signature_offset, "invalid handler object slot"};
        const auto owner = metadata::read_reference_path(source.tables, constraint);
        const auto scope = metadata::read_assembly_ref(source.pe, source.tables, owner.assembly_ref);
        if (!index.catalog.has_simple_name(std::string_view(scope).substr(0, scope.find(',')))) return 0;
        const auto actual = index.catalog.resolve(scope, owner.type);
        if (actual.module != type.module) throw ParseError{5, 0, "invalid handler override module"};
        body = nullptr;
        const auto& bytes = core.image.bytes;
        metadata::ByteReader(bytes).require(method.signature_offset, method.signature_size, "object slot signature");
        for (const auto& candidate : core.image.methods) {
            if (candidate.name != method.name || candidate.type != owner.type ||
                (candidate.flags & 0x157u) != 0x46u || candidate.signature_size != method.signature_size ||
                core.view().owners.at(candidate.token) != (0x02000000u | actual.type_rid)) continue;
            metadata::ByteReader(bytes).require(candidate.signature_offset, candidate.signature_size,
                                                "handler override signature");
            const auto* first = bytes.data() + method.signature_offset;
            if (!std::equal(first, first + method.signature_size, bytes.data() + candidate.signature_offset)) continue;
            if (body) throw ParseError{5, candidate.signature_offset, "ambiguous handler override"};
            body = &candidate;
        }
        if (!body) throw ParseError{5, method.signature_offset, "missing handler override"};
    }
    auto graph = std::unique_ptr<const typed::LinkedInterpolation>(
        new typed::LinkedInterpolation(core.view(), *body, call));
    const auto bytes = graph->bytes();
    index.interpolations.emplace(std::make_tuple(&source.image, token, constraint, specialization), std::move(graph));
    return bytes;
}

const typed::LinkedDateFormat* ManagedCalls::date_format(const Image& source, uint32_t member,
                                                         uint32_t constraint) const {
    if (!index_) return nullptr;
    const auto found = index_->date_formats.find({&source, member, constraint});
    return found == index_->date_formats.end() ? nullptr : found->second.get();
}

size_t ManagedCalls::bind_date_format(const typed::Module& source, uint32_t token, const typed::Call& call,
                                      uint32_t constraint) {
    if (!typed::LinkedDateFormat::candidate(call) || token >> 24 != 10) return 0;
    const auto rid = token & 0xffffffu;
    const auto parent = source.tables.get(10, rid, 0);
    if ((parent & 7u) != 1) return 0;
    const auto path = metadata::read_reference_path(source.tables, 0x01000000u | (parent >> 3));
    if (!path.assembly_ref) return 0;
    const auto assembly = metadata::read_assembly_ref(source.pe, source.tables, path.assembly_ref);
    const auto simple = std::string_view(assembly).substr(0, assembly.find(','));
    const auto name = source.tables.string(source.tables.get(10, rid, 1));
    metadata::ReferencePath owner_path{};
    std::string owner_scope;
    std::string_view owner_simple;
    if (constraint) {
        owner_path = metadata::read_reference_path(source.tables, constraint);
        if (!owner_path.assembly_ref) return 0;
        owner_scope = metadata::read_assembly_ref(source.pe, source.tables, owner_path.assembly_ref);
        owner_simple = std::string_view(owner_scope).substr(0, owner_scope.find(','));
    }
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    // Bare-load (no framework facade or CoreLib registered) retains legacy fallback.
    if (!index.catalog.has_simple_name("System.Private.CoreLib") && !index.catalog.has_simple_name(simple) &&
        (!constraint || !index.catalog.has_simple_name(owner_simple)))
        return 0;
    if (!index.catalog.has_simple_name("System.Private.CoreLib") || !index.catalog.has_simple_name(simple) ||
        (constraint && !index.catalog.has_simple_name(owner_simple)))
        throw ParseError{5, 0, "missing DateOnly formatting dependency"};
    if (const auto* existing = date_format(source.image, token, constraint)) return existing->bytes();

    const auto& from = *index.by_image.at(&source.image);
    const auto type = index.catalog.resolve(assembly, path.type);
    const auto& core = *index.modules.at(type.module);
    if (core.identity != core_identity || core.module_init)
        throw ParseError{5, 0, "wrong DateOnly formatting owner"};
    const auto selected = metadata::resolve_method_hierarchy(from.signatures(), token,
                                                            core.signatures(), index.catalog);
    if (selected.hierarchy.size() != 1 || selected.referenced_module != type.module ||
        selected.declaring_module != type.module || selected.declaring_type != (0x02000000u | type.type_rid) ||
        selected.target_mvid != core.image.mvid)
        throw ParseError{5, 0, "invalid DateOnly formatting method binding"};
    const auto& method = core.image.methods.at((selected.method_token & 0xffffffu) - 1);
    if (method.token != selected.method_token || method.type != path.type || method.name != name)
        throw ParseError{5, method.signature_offset, "invalid DateOnly formatting target"};
    const auto* body = &method;
    if (constraint) {
        typed::Call checked;
        if (!typed::bind_constrained_date(source, token, constraint, checked) ||
            checked.id != call.id || path.type != "System.Object" || !(method.flags & 0x40u))
            throw ParseError{5, method.signature_offset, "invalid DateOnly object slot"};
        const auto actual = index.catalog.resolve(owner_scope, owner_path.type);
        if (actual.module != type.module || owner_path.type != "System.DateOnly")
            throw ParseError{5, 0, "invalid DateOnly override module"};
        body = nullptr;
        const auto& bytes = core.image.bytes;
        metadata::ByteReader(bytes).require(method.signature_offset, method.signature_size, "object slot signature");
        for (const auto& candidate : core.image.methods) {
            if (candidate.name != method.name || candidate.type != owner_path.type ||
                (candidate.flags & 0x157u) != 0x46u || candidate.signature_size != method.signature_size ||
                core.view().owners.at(candidate.token) != (0x02000000u | actual.type_rid)) continue;
            metadata::ByteReader(bytes).require(candidate.signature_offset, candidate.signature_size,
                                                "DateOnly override signature");
            const auto* first = bytes.data() + method.signature_offset;
            if (!std::equal(first, first + method.signature_size, bytes.data() + candidate.signature_offset)) continue;
            if (body) throw ParseError{5, candidate.signature_offset, "ambiguous DateOnly override"};
            body = &candidate;
        }
        if (!body) throw ParseError{5, method.signature_offset, "missing DateOnly override"};
    }
    auto graph = std::unique_ptr<const typed::LinkedDateFormat>(
        new typed::LinkedDateFormat(core.view(), *body, call));
    const auto bytes = graph->bytes();
    index.date_formats.emplace(std::make_tuple(&source.image, token, constraint), std::move(graph));
    return bytes;
}

#include "vm/typed/array_search_bind.inc"
#include "vm/typed/array_fill_bind.inc"
#include "vm/typed/buffered_stream_bind.inc"
#include "vm/typed/value_array_bind.inc"
#include "vm/typed/list_interface_bind.inc"
#include "vm/typed/pair_collection_bind.inc"
#include "vm/typed/linked_tuple_read_bind.inc"
#include "vm/typed/linked_delegate_iteration_bind.inc"
#include "vm/typed/linked_weak_ref_bind.inc"
#include "vm/typed/linked_time_format_bind.inc"
#include "vm/typed/dictionary_cursor_bind.inc"
#include "vm/typed/linked_semaphore_slim_bind.inc"
#include "vm/typed/dictionary_lookup_bind.inc"
#include "vm/typed/dictionary_mutation_bind.inc"
#include "vm/typed/linked_priority_queue_bind.inc"
#include "vm/typed/set_interface_bind.inc"
#include "vm/typed/linked_hash_set_bind.inc"
#include "vm/typed/linked_linked_list_bind.inc"

const typed::LinkedListItem* ManagedCalls::list_item(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto found = index_->item_sites.find({&source, member});
    return found == index_->item_sites.end() ? nullptr : found->second;
}

const typed::LinkedBuilderAppend* ManagedCalls::builder_append(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto found = index_->append_sites.find({&source, member});
    return found == index_->append_sites.end() ? nullptr : found->second.get();
}

// The verified receiver, not the Object.ToString MemberRef alone, selects
// this override. Resolve both ends through the caller's exact facade.
const typed::LinkedBuilderAppend* ManagedCalls::bind_builder_override(const typed::Module& source, uint32_t token) {
    if (const auto* bound = builder_append(source.image, token)) return bound;
    MemberIdentity ref;
    if (token >> 24 != 10 || metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        (ref.assembly != runtime_identity && ref.assembly != core_identity) || ref.type != "System.Object" ||
        ref.name != "ToString" || ref.signature != Tags{32, 0, 14})
        throw ParseError{5, 0, "invalid Object.ToString slot"};
    const auto name = std::string_view(ref.assembly).substr(0, ref.assembly.find(','));
    if (std::none_of(images_.begin(), images_.end(), [&](const Image* m) {
        return m->assembly_name == name;
    })) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);
    const auto base = index_->catalog.resolve(ref.assembly, ref.type);
    const auto owner = index_->catalog.resolve(ref.assembly, "System.Text.StringBuilder");
    const auto& core = *index_->modules.at(base.module);
    if (core.identity != core_identity || base.module != owner.module || &core.image == &source.image ||
        core.tables.get(2, owner.type_rid, 3) != (base.type_rid << 2))
        throw ParseError{5, 0, "wrong StringBuilder override owner"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index_->catalog);
    if (slot.hierarchy.size() != 1 || slot.referenced_module != base.module || slot.declaring_module != base.module ||
        slot.declaring_type != (0x02000000u | base.type_rid) || slot.target_mvid != core.image.mvid)
        throw ParseError{5, 0, "wrong Object.ToString declaration"};
    const auto& definition = core.image.methods.at((slot.method_token & 0xffffffu) - 1);
    if (definition.token != slot.method_token || definition.flags != 0x1c6u || definition.impl_flags ||
        definition.name != ref.name || definition.type != ref.type || !definition.il_size)
        throw ParseError{5, definition.signature_offset, "invalid Object.ToString definition"};
    const Method* body = nullptr;
    for (auto i = core.first(owner.type_rid); i < core.first(owner.type_rid + 1); ++i) {
        const auto& method = core.image.methods.at(i - 1);
        if (method.name != ref.name || method.signature_size != ref.signature.size()) continue;
        metadata::ByteReader(core.image.bytes).require(method.signature_offset, method.signature_size,
                                                       "StringBuilder override signature");
        if (!std::equal(ref.signature.begin(), ref.signature.end(),
                        core.image.bytes.data() + method.signature_offset)) continue;
        if (body) throw ParseError{5, method.signature_offset, "ambiguous StringBuilder override"};
        body = &method;
    }
    if (!body) throw ParseError{5, 0, "missing StringBuilder override"};
    const auto& scope = index_->checked(core.image, *body);
    auto plan = std::make_unique<typed::LinkedBuilderAppend>(scope, *body);
    return index_->append_sites.emplace(std::make_pair(&source.image, token), std::move(plan)).first->second.get();
}

// The value-type MemberRefs use a nested TypeRef. Resolve its enclosing
// chain and the declared return type through the same assembly catalog.
const typed::LinkedBuilderAppend* ManagedCalls::bind_builder_cursor(
        const typed::Module& source, uint32_t token, const typed::Call& call) {
    const bool create = call.id == static_cast<uint32_t>(typed::ChunkOp::Create);
    if (token >> 24 != 10 || call.method != token || call.builtin != typed::Builtin::Builder ||
        call.id < static_cast<uint32_t>(typed::ChunkOp::Create) ||
        call.id > static_cast<uint32_t>(typed::ChunkOp::Current) ||
        call.owner != typed::Type{create ? typed::Kind::Builder : typed::Kind::ChunkEnumerator} ||
        !call.signature.instance || !call.signature.parameters.empty())
        throw ParseError{5, 0, "invalid builder cursor call"};
    const auto rid = token & 0xffffffu;
    const auto parent = source.tables.get(10, rid, 0);
    if ((parent & 7u) != 1) throw ParseError{5, 0, "missing cursor TypeRef"};
    const auto path = metadata::read_reference_path(source.tables, 0x01000000u | (parent >> 3));
    if (!path.assembly_ref || path.type != (create ? "System.Text.StringBuilder" :
                                                     "System.Text.StringBuilder+ChunkEnumerator"))
        throw ParseError{5, 0, "wrong cursor declaring type"};
    const auto assembly = metadata::read_assembly_ref(source.pe, source.tables, path.assembly_ref);
    if (assembly != runtime_identity && assembly != core_identity)
        throw ParseError{5, 0, "wrong cursor declaring assembly"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.catalog.has_simple_name("System.Private.CoreLib") ||
        !index.catalog.has_simple_name(std::string_view(assembly).substr(0, assembly.find(',')))) return nullptr;
    if (const auto* bound = builder_append(source.image, token)) return bound;
    const auto& from = *index.by_image.at(&source.image);
    const auto type = index.catalog.resolve(assembly, path.type);
    const auto& core = *index.modules.at(type.module);
    if (core.identity != core_identity || &core.image == &source.image)
        throw ParseError{5, 0, "wrong builder cursor implementation"};
    const auto bound = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    if (bound.hierarchy.size() != 1 || bound.referenced_module != type.module ||
        bound.declaring_module != type.module || bound.declaring_type != (0x02000000u | type.type_rid) ||
        bound.target_mvid != core.image.mvid)
        throw ParseError{5, 0, "invalid builder cursor method"};
    const auto& body = core.image.methods.at((bound.method_token & 0xffffffu) - 1);
    const auto name = source.tables.string(source.tables.get(10, rid, 1));
    if (body.token != bound.method_token || body.name != name)
        throw ParseError{5, body.signature_offset, "wrong builder cursor binding"};
    auto graph = std::make_unique<typed::LinkedBuilderAppend>(index.checked(core.image, body), body);
    if (graph->call_signature().result != call.signature.result)
        throw ParseError{5, body.signature_offset, "wrong builder cursor result"};
    return index.append_sites.emplace(std::make_pair(&source.image, token), std::move(graph)).first->second.get();
}

const typed::LinkedBuilderAppend* ManagedCalls::bind_char_view(
        const typed::Module& source, uint32_t token, const typed::Call& call) {
    using E = metadata::ElementType;
    if (token >> 24 != 10 || token != call.method || !call.signature.instance ||
        !typed::LinkedBuilderAppend::reads_view(call))
        throw ParseError{5, 0, "invalid character view call"};
    const auto rid = token & 0xffffffu;
    const auto parent = source.tables.get(10, rid, 0);
    if ((parent & 7u) != 4) throw ParseError{5, 0, "expected constructed character view"};
    const auto spec = metadata::read_type_spec(source.pe, source.tables, 0x1b000000u | (parent >> 3));
    const auto& owner = spec.type;
    if (owner.kind != E::GenericInst || owner.children.size() != 2 || owner.children[0].kind != E::ValueType ||
        owner.children[0].type_token >> 24 != 1 || owner.children[1].kind != E::Char)
        throw ParseError{5, 0, "wrong character view instantiation"};
    const auto path = metadata::read_reference_path(source.tables, owner.children[0].type_token);
    if (!path.assembly_ref || path.type != "System.ReadOnlyMemory`1")
        throw ParseError{5, 0, "wrong character view type"};
    const auto assembly = metadata::read_assembly_ref(source.pe, source.tables, path.assembly_ref);
    if (assembly != runtime_identity && assembly != core_identity)
        throw ParseError{5, 0, "wrong character view assembly"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.catalog.has_simple_name("System.Private.CoreLib") ||
        !index.catalog.has_simple_name(std::string_view(assembly).substr(0, assembly.find(',')))) return nullptr;
    if (const auto* bound = builder_append(source.image, token)) return bound;
    const auto& from = *index.by_image.at(&source.image);
    const auto type = index.catalog.resolve(assembly, path.type);
    const auto& core = *index.modules.at(type.module);
    if (core.identity != core_identity || &core.image == &source.image)
        throw ParseError{5, 0, "wrong character view implementation"};
    const auto bound = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    if (bound.hierarchy.size() != 1 || bound.referenced_module != type.module ||
        bound.declaring_module != type.module || bound.declaring_type != (0x02000000u | type.type_rid) ||
        bound.target_mvid != core.image.mvid)
        throw ParseError{5, 0, "invalid character view method"};
    const auto& body = core.image.methods.at((bound.method_token & 0xffffffu) - 1);
    if (body.token != bound.method_token || body.name != source.tables.string(source.tables.get(10, rid, 1)))
        throw ParseError{5, body.signature_offset, "wrong character view binding"};
    auto graph = std::make_unique<typed::LinkedBuilderAppend>(index.checked(core.image, body), body);
    const auto& signature = graph->call_signature();
    if (signature.result != call.signature.result || signature.parameters != call.signature.parameters)
        throw ParseError{5, body.signature_offset, "wrong character view signature"};
    return index.append_sites.emplace(std::make_pair(&source.image, token), std::move(graph)).first->second.get();
}

const typed::LinkedBuilderAppend* ManagedCalls::bind_builder_append(const typed::Module& source, uint32_t token) {
    MemberIdentity ref;
    if (metadata::read_member_identity(source.pe, source.tables, token, ref) ||
        !typed::LinkedBuilderAppend::accepts(source, token, ref)) return nullptr;
    // The registry can also cache an override for Object.ToString. It
    // cannot authorize a builder-only call at another receiver's site.
    if (const auto* bound = builder_append(source.image, token)) return bound;
    const auto name = std::string_view(ref.assembly).substr(0, ref.assembly.find(','));
    if (std::none_of(images_.begin(), images_.end(), [&](const Image* m) {
        return m->assembly_name == name;
    })) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);
    const auto selected = index_->resolve(source.image, token, ref);
    if (selected.inherited || !selected.arguments.empty() || selected.image == &from.image)
        throw ParseError{4, 0, "invalid StringBuilder.Append definition"};
    const auto& scope = index_->checked(*selected.image, *selected.method);
    auto plan = std::make_unique<typed::LinkedBuilderAppend>(scope, *selected.method);
    return index_->append_sites.emplace(std::make_pair(&source.image, token), std::move(plan)).first->second.get();
}

const typed::LinkedListAdd* ManagedCalls::list_add(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto found = index_->capacity_sites.find({&source, member});
    return found == index_->capacity_sites.end() ? nullptr : found->second;
}

const typed::LinkedSortedList* ManagedCalls::sorted_list(const Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto found = index_->sorted_list_sites.find({&source, token});
    return found == index_->sorted_list_sites.end() ? nullptr : found->second.get();
}

const typed::LinkedSortedList* ManagedCalls::sorted_list_view(const Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto found = index_->sorted_list_view_sites.find({&source, token});
    return found == index_->sorted_list_view_sites.end() ? nullptr : found->second.get();
}

const typed::LinkedSortedList* ManagedCalls::bind_sorted_list(const typed::Module& source, uint32_t token) {
    const auto& t = source.tables;
    const auto rid = token & 0xffffffu;
    if (token >> 24 != 10 || !rid || rid > t.count(10)) return nullptr;
    const auto parent = t.get(10, rid, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return nullptr;
    typed::Shape spec(source, t.blob(t.get(27, parent >> 3, 0)));
    uint32_t ref = 0;
    if (!spec.take({0x15, 0x12}) || !spec.type_ref(ref) || !typed::sorted_list_ref(source, ref)) return nullptr;
    typed::SortedListVariant variant = typed::SortedListVariant::IntInt;
    if (spec.end({2, 8, 8})) variant = typed::SortedListVariant::IntInt;
    else if (spec.end({2, 8, 14})) variant = typed::SortedListVariant::IntString;
    else if (spec.end({2, 14, 8})) variant = typed::SortedListVariant::StringInt;
    else return nullptr;

    if (const auto* cached = sorted_list(source.image, token)) return cached;

    constexpr std::string_view col_id =
        "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    size_t col_count = 0, core_count = 0, rt_count = 0;
    for (const Image* img : images_) {
        if (img->assembly_name == "System.Collections") ++col_count;
        if (img->assembly_name == "System.Private.CoreLib") ++core_count;
        if (img->assembly_name == "System.Runtime") ++rt_count;
    }
    // Preserve bare-load standalone SortedList<int, int> (Collections27Cases) when System.Collections is not loaded.
    if (variant == typed::SortedListVariant::IntInt && !col_count) return nullptr;
    // Fail closed if any required dependency is missing or duplicated.
    if (col_count != 1 || core_count != 1 || rt_count != 1)
        throw ParseError{5, 0, "SortedList requires exact System.Runtime, System.Collections, and CoreLib"};

    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);
    const auto request = metadata::read_linked_generic_ref(from.pe, from.tables, token);
    const auto assembly = metadata::read_assembly_ref(from.pe, from.tables, request.assembly_ref);
    if (assembly != col_id || request.type != "System.Collections.Generic.SortedList`2")
        throw ParseError{4, 0, "invalid SortedList assembly reference"};

    const Module* col_mod = nullptr;
    const Module* core_mod = nullptr;
    bool has_rt_exact = false;
    for (const auto& mod : index_->modules) {
        if (mod->identity == col_id) {
            if (col_mod) throw ParseError{4, 0, "duplicate System.Collections identity"};
            col_mod = mod.get();
        } else if (mod->identity == core_identity) {
            if (core_mod) throw ParseError{4, 0, "duplicate CoreLib identity"};
            core_mod = mod.get();
        } else if (mod->identity == runtime_identity) {
            has_rt_exact = true;
        }
    }
    if (!col_mod || !core_mod || !has_rt_exact || col_mod->module_init || core_mod->module_init)
        throw ParseError{4, 0, "invalid SortedList dependency identities"};

    const auto target = index_->catalog.resolve(assembly, request.type);
    if (index_->modules.at(target.module).get() != col_mod)
        throw ParseError{4, 0, "SortedList resolved outside System.Collections"};
    const auto closed = metadata::close_instance_hierarchy(from.pe, from.tables, token,
        col_mod->pe, col_mod->tables, {}, {}, index_->catalog);
    const uint8_t ktag = variant == typed::SortedListVariant::StringInt ? 14u : 8u;
    const uint8_t vtag = variant == typed::SortedListVariant::IntString ? 14u : 8u;
    if (closed.origin.token != token || closed.origin.mvid != from.image.mvid ||
        closed.target_mvid != col_mod->image.mvid || closed.target_assembly != col_mod->image.assembly_identity ||
        closed.hierarchy.size() != 1 || closed.declaring_module != target.module ||
        closed.declaring_type != (0x02000000u | target.type_rid) ||
        closed.declaring_arguments.size() != 2 || !closed.arguments.empty() ||
        !closed.declaring_arguments[0].children.empty() || !closed.declaring_arguments[1].children.empty() ||
        static_cast<uint8_t>(closed.declaring_arguments[0].kind) != ktag ||
        static_cast<uint8_t>(closed.declaring_arguments[1].kind) != vtag)
        throw ParseError{4, 0, "invalid closed SortedList identity"};

    auto plan = std::make_unique<typed::LinkedSortedList>(
        col_mod->view(), core_mod->view(), variant, closed.method_token);
    return index_->sorted_list_sites.emplace(std::make_pair(&source.image, token), std::move(plan)).first->second.get();
}

const typed::LinkedSortedList* ManagedCalls::bind_sorted_list_view(const typed::Module& source, uint32_t token) {
    const auto& t = source.tables;
    const auto rid = token & 0xffffffu;
    if (token >> 24 != 10 || !rid || rid > t.count(10)) return nullptr;
    const auto parent = t.get(10, rid, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return nullptr;
    typed::Shape spec(source, t.blob(t.get(27, parent >> 3, 0)));
    uint32_t ref = 0;
    if (!spec.take({0x15, 0x12}) || !spec.type_ref(ref) || (ref >> 24) != 1) return nullptr;
    const auto tr = ref & 0xffffffu;
    const bool is_ilist = typed::runtime_type(source, tr, "IList`1", "System.Collections.Generic");
    const bool is_icoll = typed::runtime_type(source, tr, "ICollection`1", "System.Collections.Generic");
    if (!is_ilist && !is_icoll) return nullptr;
    uint8_t elem = 0;
    if (spec.end({1, 8})) elem = 8;
    else if (spec.end({1, 14})) elem = 14;
    else return nullptr;

    const auto name = t.string(t.get(10, rid, 1));
    const auto sig_blob = t.blob(t.get(10, rid, 2));
    uint32_t arity = 0;
    bool match = false;
    if (is_icoll) {
        if (name == "get_Count" && typed::Shape(source, sig_blob).end({0x20, 0, 8})) { match = true; arity = 0; }
        else if (name == "get_IsReadOnly" && typed::Shape(source, sig_blob).end({0x20, 0, 2})) { match = true; arity = 0; }
        else if (name == "Add" && typed::Shape(source, sig_blob).end({0x20, 1, 1, 0x13, 0})) { match = true; arity = 1; }
        else if (name == "Clear" && typed::Shape(source, sig_blob).end({0x20, 0, 1})) { match = true; arity = 0; }
        else if (name == "Contains" && typed::Shape(source, sig_blob).end({0x20, 1, 2, 0x13, 0})) { match = true; arity = 1; }
        else if (name == "CopyTo" && typed::Shape(source, sig_blob).end({0x20, 2, 1, 0x1d, 0x13, 0, 8})) { match = true; arity = 2; }
        else if (name == "Remove" && typed::Shape(source, sig_blob).end({0x20, 1, 2, 0x13, 0})) { match = true; arity = 1; }
    } else {
        if (name == "get_Item" && typed::Shape(source, sig_blob).end({0x20, 1, 0x13, 0, 8})) { match = true; arity = 1; }
        else if (name == "set_Item" && typed::Shape(source, sig_blob).end({0x20, 2, 1, 8, 0x13, 0})) { match = true; arity = 2; }
        else if (name == "IndexOf" && typed::Shape(source, sig_blob).end({0x20, 1, 8, 0x13, 0})) { match = true; arity = 1; }
        else if (name == "Insert" && typed::Shape(source, sig_blob).end({0x20, 2, 1, 8, 0x13, 0})) { match = true; arity = 2; }
        else if (name == "RemoveAt" && typed::Shape(source, sig_blob).end({0x20, 1, 1, 8})) { match = true; arity = 1; }
    }
    if (!match) return nullptr;
    if (const auto* cached = sorted_list_view(source.image, token)) return cached;

    constexpr std::string_view col_id =
        "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    size_t col_count = 0, core_count = 0, rt_count = 0;
    for (const Image* img : images_) {
        if (img->assembly_name == "System.Collections") ++col_count;
        if (img->assembly_name == "System.Private.CoreLib") ++core_count;
        if (img->assembly_name == "System.Runtime") ++rt_count;
    }
    if (!col_count) return nullptr;
    if (col_count != 1 || core_count != 1 || rt_count != 1) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    const Module* col_mod = nullptr;
    const Module* core_mod = nullptr;
    bool has_rt_exact = false;
    for (const auto& mod : index_->modules) {
        if (mod->identity == col_id) col_mod = mod.get();
        else if (mod->identity == core_identity) core_mod = mod.get();
        else if (mod->identity == runtime_identity) has_rt_exact = true;
    }
    if (!col_mod || !core_mod || !has_rt_exact || col_mod->module_init || core_mod->module_init) return nullptr;

    auto plan = std::make_unique<typed::LinkedSortedList>(
        col_mod->view(), core_mod->view(), elem, name, arity);
    return index_->sorted_list_view_sites.emplace(std::make_pair(&source.image, token), std::move(plan)).first->second.get();
}

const typed::LinkedListAdd* ManagedCalls::bind_list_collection_add(const typed::Module& source, uint32_t token) {
    const auto& t = source.tables;
    const auto rid = token & 0xffffffu;
    if (token >> 24 != 10 || !rid || rid > t.count(10)) return nullptr;
    const auto parent = t.get(10, rid, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return nullptr;
    const auto name = t.string(t.get(10, rid, 1));
    const bool add = name == "Add";
    if (!add && name != "get_Count") return nullptr;
    typed::Shape owner(source, t.blob(t.get(27, parent >> 3, 0)));
    uint32_t reference = 0;
    if (!owner.take({0x15, 0x12}) || !owner.type_ref(reference) || !owner.end({1, 8}) ||
        !typed::list_interface::collection_ref(source, reference)) return nullptr;
    const auto blob = t.blob(t.get(10, rid, 2));
    if (!(add ? typed::Shape(source, blob).end({0x20, 1, 1, 0x13, 0})
              : typed::Shape(source, blob).end({0x20, 0, 8}))) return nullptr;
    if (const auto* cached = list_add(source.image, token)) return cached;
    for (const auto dependency : {"System.Runtime", "System.Private.CoreLib"}) {
        if (std::none_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == dependency;
        })) return nullptr;
    }
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);
    const auto request = metadata::read_linked_generic_ref(from.pe, from.tables, token);
    if (metadata::read_assembly_ref(from.pe, from.tables, request.assembly_ref) != runtime_identity)
        throw ParseError{4, 0, "wrong list collection facade"};
    const auto iface = index_->catalog.resolve(runtime_identity, request.type);
    const auto list = index_->catalog.resolve(core_identity, "System.Collections.Generic.List`1");
    if (list.module != iface.module) throw ParseError{4, 0, "wrong list collection implementation module"};
    const auto& core = *index_->modules.at(list.module);
    const auto method_token = list_interface_slot(source, token, core, iface.type_rid, list.type_rid, false);
    const auto derived = index_->catalog.resolve(core_identity, "System.Collections.Generic.IList`1");
    if (derived.module != list.module) throw ParseError{4, 0, "invalid list interface inheritance"};
    collection_contract_spec(core, derived.type_rid, list.type_rid);
    collection_contract_spec(core, iface.type_rid, derived.type_rid);
    const auto& method = core.image.methods.at((method_token & 0xffffffu) - 1);
    if (method.name != name || core.module_init || method.token != method_token)
        throw ParseError{5, 0, "unsupported list collection declaration"};
    using Entry = typed::LinkedListAdd::Entry;
    const auto entry = add ? Entry::Add : Entry::ReadCount;
    auto& plan = index_->capacity_entries[{&method, uint8_t{8}}];
    if (!plan) {
        const typed::LinkedTarget selected{&core.image, &method, {{8}, {}}};
        plan = std::make_unique<typed::LinkedListAdd>(core.view(), selected, entry);
    }
    const auto inserted = index_->capacity_sites.emplace(std::make_pair(&source.image, token), plan.get());
    if (inserted.first->second != plan.get()) throw ParseError{4, 0, "ambiguous list collection target"};
    return plan.get();
}

const typed::LinkedStack* ManagedCalls::stack_call(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto found = index_->stack_sites.find({&source, member});
    return found == index_->stack_sites.end() ? nullptr : found->second.get();
}

const typed::LinkedStack* ManagedCalls::bind_stack(const typed::Module& source, uint32_t member) {
    const auto element = typed::stack_element_tag(source, member);
    if (!element) return nullptr;
    const auto& tables = source.tables;
    const auto row = member & 0xffffffu;
    const auto name = tables.string(tables.get(10, row, 1));
    if (!typed::LinkedStack::candidate_name(name)) return nullptr;

    const auto loaded = [&](std::string_view assembly) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == assembly;
        });
    };
    const bool has_collections = loaded("System.Collections");
    // Preserve bare-load Stack<int> compatibility (e.g. compat_priority) when
    // System.Collections.dll is not registered. Whenever System.Collections.dll
    // is registered, or for Stack<long/string/object>, require authentic IL.
    if (element == 8 && !has_collections) return nullptr;
    if (!has_collections || !loaded("System.Private.CoreLib") || !loaded("System.Runtime"))
        throw ParseError{4, 0, "missing framework assembly for Stack<T>"};

    if (!index_) index_ = std::make_unique<Index>(images_);
    if (const auto* cached = stack_call(source.image, member)) return cached;

    const auto& from = *index_->by_image.at(&source.image);
    const auto request = metadata::read_linked_generic_ref(from.pe, from.tables, member);
    const auto assembly = metadata::read_assembly_ref(from.pe, from.tables, request.assembly_ref);
    constexpr std::string_view collections_id =
        "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (assembly != collections_id || request.type != "System.Collections.Generic.Stack`1")
        throw ParseError{4, 0, "invalid Stack<T> assembly scope"};

    const auto target = index_->catalog.resolve(assembly, request.type);
    const auto& col = *index_->modules.at(target.module);
    if (col.identity != collections_id || col.module_init || &col.image == &source.image)
        throw ParseError{4, 0, "invalid System.Collections image"};

    const Module* core_mod = nullptr;
    bool has_runtime = false;
    for (const auto& mod : index_->modules) {
        if (mod->identity == core_identity) {
            if (core_mod || mod->module_init) throw ParseError{4, 0, "invalid CoreLib image for Stack<T>"};
            core_mod = mod.get();
        } else if (mod->identity == runtime_identity) {
            if (has_runtime) throw ParseError{4, 0, "duplicate System.Runtime image for Stack<T>"};
            has_runtime = true;
        }
    }
    if (!core_mod || !has_runtime) throw ParseError{4, 0, "invalid framework identity for Stack<T>"};

    const auto closed = metadata::close_instance_hierarchy(from.pe, from.tables, member,
        col.pe, col.tables, {}, {}, index_->catalog);
    const auto owner = 0x02000000u | target.type_rid;
    if (closed.origin.token != member || closed.origin.mvid != from.image.mvid ||
        closed.target_mvid != col.image.mvid || closed.target_assembly != col.image.assembly_identity ||
        closed.hierarchy.size() != 1 || closed.declaring_module != target.module ||
        closed.declaring_type != owner || closed.declaring_arguments.size() != 1 ||
        !closed.declaring_arguments[0].children.empty() ||
        static_cast<uint8_t>(closed.declaring_arguments[0].kind) != element ||
        !closed.arguments.empty())
        throw ParseError{4, 0, "invalid closed Stack<T> identity"};

    const auto& method = col.image.methods.at((closed.method_token & 0xffffffu) - 1);
    if (method.token != closed.method_token || method.name != name || col.view().owners.at(method.token) != owner)
        throw ParseError{4, 0, "invalid Stack<T> method target"};

    // Reject Stack<T>(IEnumerable<T>) from LinkedStack so Stack<int>(IEnumerable<int>)
    // can still fall through to native source-ctor if needed, while unsupported
    // non-int overloads fail cleanly in bind_linear.
    if (name == ".ctor" && method.parameter_count == 1) {
        const auto sig = col.signatures().read(method.token);
        if (sig.signature.children.size() != 2 || sig.signature.children[1].kind != metadata::ElementType::I4)
            return nullptr;
    }

    auto plan = std::make_unique<typed::LinkedStack>(col.view(), core_mod->view(), method, element);
    return index_->stack_sites.emplace(std::make_pair(&source.image, member), std::move(plan)).first->second.get();
}

const typed::LinkedQueue* ManagedCalls::queue(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto found = index_->queue_sites.find({&source, member});
    return found == index_->queue_sites.end() ? nullptr : found->second.get();
}

const typed::LinkedQueue* ManagedCalls::bind_queue(const typed::Module& source, uint32_t token) {
    const auto element = typed::queue_element(source, token);
    if (!element) return nullptr;
    if (const auto* cached = queue(source.image, token)) return cached;

    const auto& tables = source.tables;
    const auto row = token & 0xffffffu;
    const auto name = tables.string(tables.get(10, row, 1));
    const auto blob = tables.blob(tables.get(10, row, 2));
    const auto sig = [&](std::initializer_list<uint8_t> expected) {
        return typed::Shape(source, blob).end(expected);
    };

    using E = typed::LinkedQueue::Entry;
    E entry = E::Count;
    if (name == ".ctor") {
        if (sig({0x20, 0, 1})) entry = E::CtorEmpty;
        else if (sig({0x20, 1, 1, 8})) entry = E::CtorCap;
    } else if (name == "get_Count" && sig({0x20, 0, 8})) entry = E::GetCount;
    else if (name == "get_Capacity" && sig({0x20, 0, 8})) entry = E::GetCapacity;
    else if (name == "Enqueue" && sig({0x20, 1, 1, 0x13, 0})) entry = E::Enqueue;
    else if (name == "Dequeue" && sig({0x20, 0, 0x13, 0})) entry = E::Dequeue;
    else if (name == "TryDequeue" && sig({0x20, 1, 2, 0x10, 0x13, 0})) entry = E::TryDequeue;
    else if (name == "Peek" && sig({0x20, 0, 0x13, 0})) entry = E::Peek;
    else if (name == "TryPeek" && sig({0x20, 1, 2, 0x10, 0x13, 0})) entry = E::TryPeek;
    else if (name == "Clear" && sig({0x20, 0, 1})) entry = E::Clear;
    else if (name == "Contains" && sig({0x20, 1, 2, 0x13, 0})) entry = E::Contains;
    else if (name == "EnsureCapacity" && sig({0x20, 1, 8, 8})) entry = E::EnsureCapacity;
    else if (name == "TrimExcess") {
        if (sig({0x20, 0, 1})) entry = E::Trim;
        else if (sig({0x20, 1, 1, 8})) entry = E::TrimCap;
    } else if (name == "ToArray" && sig({0x20, 0, 0x1d, 0x13, 0})) entry = E::ToArray;
    else if (name == "CopyTo" && sig({0x20, 2, 1, 0x1d, 0x13, 0, 8})) entry = E::CopyTo;
    if (entry == E::Count) return nullptr;

    const auto count_loaded = [&](std::string_view assembly) {
        return static_cast<size_t>(std::count_if(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == assembly;
        }));
    };
    const auto n_collections = count_loaded("System.Collections");
    const auto n_runtime = count_loaded("System.Runtime");
    const auto n_core = count_loaded("System.Private.CoreLib");
    // Preserve bare-load standalone Queue<int> tests (and LINQ-only Sum tests
    // that do not load System.Collections). Once System.Collections is loaded,
    // or for Queue<string>/Queue<object>, fail closed on any missing/duplicate dep.
    if (element == 8 && !n_collections) return nullptr;
    if (n_collections != 1 || n_runtime != 1 || n_core != 1)
        throw ParseError{5, 0, "missing or duplicate framework dependency for Queue<T>"};

    if (!index_) index_ = std::make_unique<Index>(images_);
    constexpr std::string_view collections_identity =
        "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (std::none_of(index_->modules.begin(), index_->modules.end(), [&](const auto& m) {
            return m->identity == runtime_identity;
        }) ||
        std::none_of(index_->modules.begin(), index_->modules.end(), [&](const auto& m) {
            return m->identity == collections_identity;
        })) {
        throw ParseError{5, 0, "invalid Queue<T> facade identity"};
    }
    const auto& from = *index_->by_image.at(&source.image);
    const auto request = metadata::read_linked_generic_ref(from.pe, from.tables, token);
    const auto assembly = metadata::read_assembly_ref(from.pe, from.tables, request.assembly_ref);
    if (assembly != collections_identity)
        throw ParseError{5, 0, "invalid Queue<T> declaring assembly"};
    const auto target = index_->catalog.resolve(assembly, request.type);
    const auto& core = *index_->modules.at(target.module);
    if (core.identity != core_identity)
        throw ParseError{5, 0, "invalid Queue<T> CoreLib identity"};
    const auto closed = metadata::close_instance_hierarchy(from.pe, from.tables, token,
        core.pe, core.tables, {}, {}, index_->catalog);
    if (closed.origin.token != token || closed.origin.mvid != from.image.mvid ||
        closed.target_mvid != core.image.mvid || closed.target_assembly != core.image.assembly_identity ||
        closed.hierarchy.size() != 1 || closed.declaring_module != target.module ||
        closed.declaring_type != (0x02000000u | target.type_rid) ||
        closed.declaring_arguments.size() != 1 ||
        static_cast<uint8_t>(closed.declaring_arguments.front().kind) != element ||
        !closed.declaring_arguments.front().children.empty() || !closed.arguments.empty()) {
        throw ParseError{5, 0, "invalid closed Queue<T> identity"};
    }
    const auto& method = core.image.methods.at((closed.method_token & 0xffffffu) - 1);
    const typed::LinkedTarget selected{&core.image, &method, {{element}, {}}};
    auto plan = std::make_unique<typed::LinkedQueue>(core.view(), selected, entry);
    return index_->queue_sites.emplace(std::make_pair(&source.image, token), std::move(plan)).first->second.get();
}

std::shared_ptr<const typed::LinkedGraph> ManagedCalls::bind_instance(
        const typed::Module& source, uint32_t token, const typed::Function& caller,
        const typed::LinkedListAdd** add, const typed::LinkedListItem** item_plan) {
    if (item_plan) *item_plan = nullptr;
    if (add) *add = nullptr;
    const auto& tables = source.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > tables.count(10)) return {};
    const auto name = tables.string(tables.get(10, row, 1));
    const auto closed_elem = typed::closed_list_element(source, token);
    if (!closed_elem && name == ".ctor") {
        uint32_t type_ref = 0;
        const auto shape = typed::linked_integer_tuple_request(source, token, &type_ref);
        if (!shape) return {};
        const auto path = metadata::read_linked_generic_ref(source.pe, tables, token);
        const auto scope = metadata::read_assembly_ref(source.pe, tables, path.assembly_ref);
        if ((scope != runtime_identity && scope != core_identity) || path.type != "System.ValueTuple`2")
            throw ParseError{4, 0, "invalid tuple constructor scope"};
        const auto loaded = [&](std::string_view assembly) {
            return std::any_of(images_.begin(), images_.end(), [&](const Image* image) {
                return image->assembly_name == assembly;
            });
        };
        if (!loaded("System.Private.CoreLib") || (scope == runtime_identity && !loaded("System.Runtime")))
            return {};
        if (!index_) index_ = std::make_unique<Index>(images_);
        const auto& from = *index_->by_image.at(&source.image);
        const auto target = index_->catalog.resolve(from.index, path.assembly_ref, path.type);
        const auto& core = *index_->modules.at(target.module);
        if (core.identity != core_identity || core.module_init || &core.image == &source.image)
            throw ParseError{4, 0, "invalid tuple constructor image"};
        const auto closed = metadata::close_instance_hierarchy(from.pe, from.tables, token,
            core.pe, core.tables, {}, {}, index_->catalog);
        const auto owner = 0x02000000u | target.type_rid;
        if (closed.origin.token != token || closed.origin.mvid != from.image.mvid ||
            closed.target_mvid != core.image.mvid || closed.target_assembly != core.image.assembly_identity ||
            closed.hierarchy.size() != 1 || closed.declaring_module != target.module ||
            closed.declaring_type != owner || closed.declaring_arguments.size() != 2 || !closed.arguments.empty())
            throw ParseError{4, 0, "invalid closed tuple constructor identity"};
        // Nested arguments retain the caller's TypeRef for frame identity.
        // The TypeSpec projection requires that token on every inner head.
        auto arguments = project_arguments(closed, *index_,
            [&](const metadata::TypeNode& node, size_t, size_t) -> typed::LinkedEnum {
                uint32_t definition = 0;
                if (node.type_token != type_ref ||
                    index_->runtime_definition(from.view(), node.type_token, definition) != &core.view() ||
                    definition != owner)
                    throw ParseError{4, node.file_offset, "invalid nested tuple owner"};
                return {&source.image, node.type_token};
            },
            [](const metadata::TypeNode& node, size_t) -> typed::LinkedEnum {
                throw ParseError{5, node.file_offset, "unsupported tuple field shape"};
            });
        if (typed::linked_integer_tuple_tag(arguments.declaring) != shape)
            throw ParseError{4, 0, "invalid closed tuple fields"};
        const auto& method = core.image.methods.at((closed.method_token & 0xffffffu) - 1);
        if (method.token != closed.method_token || core.view().owners.at(method.token) != owner)
            throw ParseError{4, 0, "invalid tuple constructor method"};
        const typed::LinkedTarget selected{&core.image, &method, std::move(arguments)};
        return std::shared_ptr<const typed::LinkedGraph>(
            new typed::LinkedGraph(this, source.image, token, *index_, selected, true, &caller));
    }
    const uint8_t element = closed_elem ? closed_elem : uint8_t{8};
    const bool floating = closed_elem == 12 || closed_elem == 13;
    const bool reader = name == "get_Count" || name == "get_Capacity";
    const bool closed_add_name = reader || name == ".ctor" || name == "Add" ||
                                 name == "set_Capacity" || name == "EnsureCapacity" || name == "TrimExcess";
    const bool closed_item_name = name == "get_Item" || name == "set_Item" ||
                                  (floating && (name == "IndexOf" || name == "LastIndexOf" || name == "Contains"));
    if (closed_elem && !((add && closed_add_name) || (item_plan && closed_item_name))) return {};
    const bool with_range = add && (name == "EnsureCapacity" || name == "set_Capacity");
    const bool capacity_call = with_range || (add && (name == "Add" || name == "TrimExcess" ||
                                                      (closed_elem && (reader || name == ".ctor"))));
    const bool ranged_match = name == "FindIndex" || name == "FindLastIndex";
    const bool predicate = ranged_match || name == "RemoveAll" || name == "TrueForAll" ||
                           name == "Exists" || name == "Find" || name == "FindLast";
    const bool item = item_plan && (closed_elem ? closed_item_name :
                                    (name == "get_Item" || name == "set_Item" || name == "Insert" ||
                                     name == "InsertRange" || name == "AddRange" ||
                                     name == "RemoveAt" || name == "RemoveRange" || name == "Clear" ||
                                     name == "Contains" || name == "IndexOf" || name == "Remove" ||
                                     name == "LastIndexOf" || name == "Reverse" || predicate));
    if (!capacity_call && !item && name != "get_Count" && name != "get_Capacity") return {};
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > tables.count(27)) return {};
    typed::Shape type(source, tables.blob(tables.get(27, parent >> 3, 0)));
    uint32_t owner = 0;
    if (!type.take({0x15, 0x12}) || !type.type_ref(owner)) return {};
    const bool contract = !typed::list_type_ref(source, owner, false);
    if (contract) {
        if (!type.end({1, 8})) return {};
        if (!item_plan || (!item && name != "get_Count")) return {};
        if (!typed::list_interface::view(typed::list_interface::contract(source, owner))) return {};
    }
    Nodes declaring, context;
    if (!type.end({1, element})) {
        // The two namespaces refer to different enclosing declarations.
        // Resolve the receiver against the one selected by the original TypeSpec.
        const bool owner_slot = type.end({1, 0x13, 0});
        const auto& args = owner_slot ? caller.declaring_arguments : caller.method_arguments;
        if ((!owner_slot && !type.end({1, 0x1e, 0})) || args.size() != 1 ||
            args.front() != typed::Type{typed::Kind::I32}) return {};
        (owner_slot ? declaring : context).push_back(typed::generic_argument_node(source, args.front()));
    }
    if ((item || with_range || contract || closed_elem) && std::none_of(images_.begin(), images_.end(), [](const Image* image) {
            return image->assembly_name == "System.Runtime";
        })) return {};
    if ((capacity_call || item || contract) && std::none_of(images_.begin(), images_.end(), [](const Image* image) {
            return image->assembly_name == "System.Private.CoreLib";
        })) return {};
    if (!contract && std::none_of(images_.begin(), images_.end(), [](const Image* image) {
            return image->assembly_name == "System.Collections";
        })) return {};
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);
    const auto request = metadata::read_linked_generic_ref(from.pe, from.tables, token);
    const auto assembly = metadata::read_assembly_ref(from.pe, from.tables, request.assembly_ref);
    const auto target = index_->catalog.resolve(assembly, request.type);
    const auto& core = *index_->modules.at(target.module);
    if (core.identity != core_identity) throw ParseError{4, 0, "invalid linked instance image"};
    uint32_t method_token;
    if (contract) {
        const auto list = index_->catalog.resolve(core_identity, "System.Collections.Generic.List`1");
        if (assembly != runtime_identity || list.module != target.module)
            throw ParseError{4, 0, "invalid list interface scope"};
        method_token = list_interface_slot(source, token, core, target.type_rid, list.type_rid);
    } else {
        const auto closed = metadata::close_instance_hierarchy(from.pe, from.tables, token,
            core.pe, core.tables, declaring, context, index_->catalog);
        if (closed.origin.token != token || closed.origin.mvid != from.image.mvid ||
            closed.target_mvid != core.image.mvid || closed.target_assembly != core.image.assembly_identity ||
            closed.hierarchy.size() != 1 || closed.declaring_module != target.module ||
            closed.declaring_type != (0x02000000u | target.type_rid) ||
            closed.declaring_arguments.size() != 1 || !closed.declaring_arguments.front().children.empty() ||
            static_cast<uint8_t>(closed.declaring_arguments.front().kind) != element || !closed.arguments.empty())
            throw ParseError{4, 0, "invalid linked instance identity"};
        method_token = closed.method_token;
    }
    const auto& method = core.image.methods.at((method_token & 0xffffffu) - 1);
    if (item || with_range || closed_elem) {
        if (std::none_of(index_->modules.begin(), index_->modules.end(), [](const auto& module) {
                return module->identity ==
                    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
            })) throw ParseError{4, 0, "invalid list member facade"};
    }
    if (item) {
        const auto blob = tables.blob(tables.get(10, row, 2));
        typed::Shape range(source, blob);
        const auto match = [&] {
            if (!method.parameter_count || method.parameter_count > (ranged_match ? 3u : 1u)) return false;
            const auto count = static_cast<uint8_t>(method.parameter_count);
            if (!range.take({0x20, count})) return false;
            if (name == "Exists" || name == "TrueForAll") {
                if (!range.take({2})) return false;
            } else if (name == "Find" || name == "FindLast") {
                if (!range.take({0x13, 0})) return false;
            } else if (!range.take({8})) return false;
            return (count < 2 || range.take({8})) && (count < 3 || range.take({8})) &&
                   range.take({0x15, 0x12}) && range.runtime("Predicate`1") && range.end({1, 0x13, 0});
        };
        const bool accepted = predicate ? match() : name == "get_Item" ? typed::Shape(source, blob).end({0x20, 1, 0x13, 0, 8}) :
                              name == "AddRange" ? range.take({0x20, 1, 1, 0x15, 0x12}) &&
                                  range.runtime("IEnumerable`1", "System.Collections.Generic") && range.end({1, 0x13, 0}) :
                              name == "InsertRange" ? range.take({0x20, 2, 1, 8, 0x15, 0x12}) &&
                                  range.runtime("IEnumerable`1", "System.Collections.Generic") && range.end({1, 0x13, 0}) :
                              name == "set_Item" || name == "Insert" ?
                                  typed::Shape(source, blob).end({0x20, 2, 1, 8, 0x13, 0}) :
                              name == "Contains" || name == "Remove" ?
                                  typed::Shape(source, blob).end({0x20, 1, 2, 0x13, 0}) :
                              name == "IndexOf" || name == "LastIndexOf" ?
                                  typed::Shape(source, blob).end({0x20, 1, 8, 0x13, 0}) ||
                                  typed::Shape(source, blob).end({0x20, 2, 8, 0x13, 0, 8}) ||
                                  typed::Shape(source, blob).end({0x20, 3, 8, 0x13, 0, 8, 8}) :
                              name == "RemoveAt" ? typed::Shape(source, blob).end({0x20, 1, 1, 8}) :
                              name == "Reverse" ? typed::Shape(source, blob).end({0x20, 0, 1}) ||
                                  typed::Shape(source, blob).end({0x20, 2, 1, 8, 8}) :
                              name == "RemoveRange" ? typed::Shape(source, blob).end({0x20, 2, 1, 8, 8}) :
                              typed::Shape(source, blob).end({0x20, 0, 1});
        if (!accepted || method.name != name || core.module_init || method.token != method_token)
            throw ParseError{5, 0, "unsupported list item declaration"};
        auto& list_entry = predicate ? index_->predicate_entries[{&source.image, token}]
                                     : index_->item_entries[{&method, element}];
        if (!list_entry) {
            const typed::LinkedTarget selected{&core.image, &method, {{element}, {}}};
            if (predicate) {
                auto callback = typed::int_delegate_spec(source, "Predicate`1");
                if (callback.kind == typed::Kind::Void) callback = {typed::Kind::Null};
                list_entry = std::make_unique<typed::LinkedListItem>(core.view(), selected, callback);
            } else list_entry = std::make_unique<typed::LinkedListItem>(core.view(), selected);
        }
        const auto inserted = index_->item_sites.emplace(std::make_pair(&source.image, token), list_entry.get());
        if (inserted.first->second != list_entry.get()) throw ParseError{4, 0, "ambiguous list item target"};
        *item_plan = list_entry.get();
        return {};
    }
    if (capacity_call) {
        using Entry = typed::LinkedListAdd::Entry;
        const auto entry = name == ".ctor" ? Entry::Construct : name == "get_Count" ? Entry::ReadCount :
                           name == "get_Capacity" ? Entry::ReadCapacity :
                           name == "Add" ? Entry::Add : name == "TrimExcess" ? Entry::Trim :
                           name == "EnsureCapacity" ? Entry::Ensure : Entry::Set;
        const auto blob = tables.blob(tables.get(10, row, 2));
        const bool accepted = entry == Entry::Construct ?
                                  typed::Shape(source, blob).end({0x20, 0, 1}) ||
                                  typed::Shape(source, blob).end({0x20, 1, 1, 8}) :
                              reader ? typed::Shape(source, blob).end({0x20, 0, 8}) :
                              entry == Entry::Add ? typed::Shape(source, blob).end({0x20, 1, 1, 0x13, 0}) :
                              entry == Entry::Trim ? typed::Shape(source, blob).end({0x20, 0, 1}) :
                              entry == Entry::Ensure ? typed::Shape(source, blob).end({0x20, 1, 8, 8}) :
                                                      typed::Shape(source, blob).end({0x20, 1, 1, 8});
        if (!accepted || method.name != name || core.module_init || method.token != method_token)
            throw ParseError{5, 0, "unsupported list capacity declaration"};
        auto& plan = index_->capacity_entries[{&method, element}];
        if (!plan) {
            const typed::LinkedTarget selected{&core.image, &method, {{element}, {}}};
            plan = std::make_unique<typed::LinkedListAdd>(core.view(), selected, entry);
        }
        const auto inserted = index_->capacity_sites.emplace(std::make_pair(&source.image, token), plan.get());
        if (inserted.first->second != plan.get()) throw ParseError{4, 0, "ambiguous list capacity target"};
        *add = plan.get();
        return {};
    }
    if (method.token != method_token || !typed::linked_list_reader(core.view(), method))
        throw ParseError{5, 0, "unsupported linked instance reader"};
    const typed::LinkedTarget selected{&core.image, &method, {{8}, {}}};
    return std::shared_ptr<const typed::LinkedGraph>(
        new typed::LinkedGraph(this, source.image, token, *index_, selected, true, &caller));
}

#include "vm/typed/conversion_bind.inc"

std::shared_ptr<const typed::LinkedGraph> ManagedCalls::bind_typed(const Image& source,
    const metadata::PeView& pe, const metadata::Tables& tables, uint32_t token, const typed::Function* caller) {
    MemberIdentity ref;
    if (&pe.bytes() != &source.bytes || !tables.belongs_to(pe))
        throw ParseError{3, 0, "foreign MemberRef source"};
    if (constructed(tables, token)) {
        // Keep platform MethodSpecs in their existing binder until their
        // execution contracts have been verified. Probe no files or paths.
        metadata::ReferencePath path;
        try {
            path = metadata::read_linked_generic_ref(pe, tables, token);
        } catch (const ParseError& e) {
            if (e.status == 5) return {};
            throw;
        }
        if (!path.assembly_ref) return {};
        const auto identity = metadata::read_assembly_ref(pe, tables, path.assembly_ref);
        const auto name = std::string_view(identity).substr(0, identity.find(','));
        if (token >> 24 == 43 && caller && name == "System.Memory" && path.type == "System.MemoryExtensions" &&
            std::any_of(images_.begin(), images_.end(), [](const Image* m) { return m->assembly_name == "System.Memory"; })) {
            if (!index_) index_ = std::make_unique<Index>(images_);
            const auto& from = *index_->by_image.at(&source);
            typed::SpanOrderRequest request;
            if (typed::span_order_request(from.view(), *caller, token, request)) {
                constexpr std::string_view runtime =
                    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
                const auto extension = index_->catalog.resolve(identity, path.type);
                const auto span = index_->catalog.resolve(runtime, "System.Span`1");
                const auto read = index_->catalog.resolve(runtime, "System.ReadOnlySpan`1");
                const auto& core = *index_->modules.at(extension.module);
                if (core.identity != core_identity || span.module != core.index || read.module != core.index ||
                    core.index == from.index || !caller->method)
                    throw ParseError{4, 0, "invalid span extension dependency"};
                auto graph = std::make_shared<typed::LinkedSpanOrder>(
                    core.view(), 0x02000000u | extension.type_rid, request);
                return std::shared_ptr<const typed::LinkedGraph>(
                    new typed::LinkedGraph(this, source, token, *caller, std::move(graph)));
            }
        }
        if (token >> 24 == 43 && caller && (name == "System.Runtime" || name == "System.Private.CoreLib") &&
            std::any_of(images_.begin(), images_.end(), [](const Image* m) {
                return m->assembly_name == "System.Runtime" || m->assembly_name == "System.Private.CoreLib";
            })) {
            const auto request = conversion_request(source, pe, tables, token, *caller);
            if (request) {
                if (!index_) index_ = std::make_unique<Index>(images_);
                const auto& from = *index_->by_image.at(&source);
                const auto argument = conversion_argument(from.view(), *caller, request->argument);
                typed::LinkedSignature slots;
                if (request->half_parameter) {
                    using E = metadata::ElementType;
                    if (!conversion_scalar(argument.kind) || argument.kind == E::R4 || argument.kind == E::R8)
                        return {};
                } else if (request->member.type == "System.Half") {
                    slots = conversion_slots(from.view(), *caller, *request);
                    if (!slots.result) return {};
                }
                const auto selected = index_->catalog.resolve(identity, path.type);
                const auto& core = *index_->modules.at(selected.module);
                if (core.identity != core_identity || core.index == from.index)
                    throw ParseError{4, 0, "invalid scalar conversion dependency"};
                const auto& method = conversion_definition(core, selected.type_rid, request->member);
                const auto& scope = index_->checked(core.image, method);
                const auto bind = [&](const Method& op) {
                    const typed::LinkedTarget leaf{&core.image, &op, {}};
                    return std::shared_ptr<const typed::LinkedGraph>(
                        new typed::LinkedGraph(this, core.image, op.token, *index_, leaf, false));
                };
                if (request->half_parameter || half_argument(tables, argument)) {
                    std::shared_ptr<const typed::LinkedHalfConversion> plan;
                    if (request->half_parameter) {
                        check_half_result(from, *caller, token, core, method, static_cast<uint8_t>(argument.kind),
                                          index_->catalog);
                        const auto type = metadata::read_reference_path(tables, request->half_parameter);
                        if (type.type != path.type || !type.assembly_ref || (tables.get(35, type.assembly_ref, 4) & 1u))
                            throw ParseError{4, 0, "wrong Half parameter scope"};
                        const auto actual = index_->catalog.resolve(from.index, type.assembly_ref, type.type);
                        if (actual.module != core.index || actual.type_rid != selected.type_rid)
                            throw ParseError{4, 0, "unresolved Half parameter"};
                        plan = std::make_shared<typed::LinkedHalfConversion>(scope, argument.kind, method, bind);
                    } else {
                        plan = direct_half_conversion(from, *caller, token, core, method, argument,
                                                      request->member, index_->catalog);
                    }
                    slots = plan->slots();
                    const auto generic = request->half_parameter ? slots.result : slots.parameters.front();
                    const typed::LinkedTarget target{&core.image, &method, {{}, {generic}}};
                    auto alias = std::shared_ptr<const typed::LinkedScalarConversion>(plan, &plan->plan_);
                    return std::shared_ptr<const typed::LinkedGraph>(
                        new typed::LinkedGraph(this, source, token, scope, target, slots, *caller, 0,
                                               std::move(alias)));
                }
                if (!slots.result) slots = conversion_slots(from.view(), *caller, *request);
                if (!slots.result) return {};
                const typed::LinkedTarget target{&core.image, &method, {{}, slots.parameters}};
                std::shared_ptr<const typed::LinkedScalarConversion> conversion;
                if (request->result_token) {
                    if (request->member.type != path.type)
                        throw ParseError{4, 0, "wrong conversion owner"};
                    if (path.type == "System.Decimal") {
                        typed::DecimalShape shape;
                        shape.tokens.push_back(request->result_token);
                        if (!index_->decimals(pe, tables, shape))
                            throw ParseError{4, 0, "wrong Decimal conversion owner"};
                    } else {
                        if (path.type == "System.Half")
                            check_half_result(from, *caller, token, core, method, slots.parameters.front(),
                                              index_->catalog);
                        // A value type in a MemberRef signature is a separate
                        // reference. Resolve it in the original caller's scope.
                        const auto type = metadata::read_reference_path(tables, request->result_token);
                        if (!type.assembly_ref || type.type != path.type ||
                            (tables.get(35, type.assembly_ref, 4) & 1u))
                            throw ParseError{4, 0, "wrong value conversion result"};
                        const auto result = index_->catalog.resolve(from.index, type.assembly_ref, type.type);
                        if (result.module != selected.module || result.type_rid != selected.type_rid)
                            throw ParseError{4, 0, "wrong resolved conversion result"};
                    }
                    metadata::TypeNode destination;
                    destination.kind = metadata::ElementType::ValueType;
                    destination.type_token = 0x02000000u | selected.type_rid;
                    const auto mode = method.name == "CreateChecked" ? typed::IntegerConversionMode::Checked :
                        method.name == "CreateTruncating" ? typed::IntegerConversionMode::Truncating :
                                                           typed::IntegerConversionMode::Saturating;
                    conversion = std::make_shared<typed::LinkedScalarConversion>(scope,
                        static_cast<metadata::ElementType>(slots.parameters.front()), destination, mode, bind);
                }
                return std::shared_ptr<const typed::LinkedGraph>(
                    new typed::LinkedGraph(this, source, token, scope, target, slots, *caller, 0,
                                           std::move(conversion)));
            }
        }
        if (std::none_of(images_.begin(), images_.end(), [&](const Image* m) { return m->assembly_name == name; }))
            return {};
        if (token >> 24 == 43 && caller && path.type == "System.ArgumentOutOfRangeException" &&
            (name == "System.Runtime" || name == "System.Private.CoreLib")) {
            const auto member_ref = tables.get(43, token & 0xffffffu, 0);
            if (!(member_ref & 1u) || !(member_ref >> 1) || member_ref >> 1 > tables.count(10))
                throw ParseError{3, 0, "invalid range guard MemberRef"};
            const auto method_name = tables.string(tables.get(10, member_ref >> 1, 1));
            if (!typed::linked_range_helper(method_name).empty()) {
                if (identity != runtime_identity && identity != core_identity)
                    throw ParseError{5, 0, "wrong range guard assembly"};
                if (!index_) index_ = std::make_unique<Index>(images_);
                const auto& from = *index_->by_image.at(&source);
                const auto spec = caller->method && caller->declaring_arguments.empty() &&
                        caller->method_arguments.empty()
                    ? typed::linked_method_spec(from.view(), *caller->method, token, {}, index_->catalog)
                    : typed::linked_method_spec(from.view(), *caller, token, index_->catalog);
                const auto& core = *index_->modules.at(spec.declaring_module);
                const auto tags = closed_tags(spec.arguments);
                if (core.identity != core_identity || core.module_init || core.index == from.index ||
                    (index_->private_scope && !index_->registered_framework.count(&core.image)) ||
                    spec.target_mvid != core.image.mvid || spec.target_assembly != core.image.assembly_identity ||
                    spec.hierarchy.size() != 1 || spec.hierarchy.front().module != core.index ||
                    spec.referenced_module != core.index || spec.referenced_type != spec.declaring_type ||
                    !spec.declaring_arguments.empty() || spec.method_token >> 24 != 6 ||
                    tags.size() != 1 || !typed::linked_range_integer(tags.front()))
                    throw ParseError{5, 0, "invalid range guard specialization"};
                const auto& method = core.image.methods.at((spec.method_token & 0xffffffu) - 1);
                if (method.token != spec.method_token || method.type != path.type || method.name != method_name ||
                    core.view().owners.at(method.token) != spec.declaring_type || method.flags != 0x96 ||
                    !typed::linked_static_body(method))
                    throw ParseError{5, 0, "invalid range guard definition"};
                const typed::LinkedTarget selected{&core.image, &method, {{}, tags}};
                auto graph = std::shared_ptr<typed::LinkedGraph>(
                    new typed::LinkedGraph(this, source, token, *index_, selected, true, caller));
                const auto& root = graph->root();
                if (!root.equality_guard()) return graph;
                const auto tag = tags.front();
                bool getter = false, equals = false;
                for (const auto& ins : root.function.code) {
                    const auto edge = root.edges.find(ins.il);
                    if (edge == root.edges.end() || edge->second.kind != typed::LinkedKind::RangeComparer) continue;
                    const auto& binding = edge->second;
                    if (!typed::valid_linked_internal_call(root, ins, binding) || binding.element != tag ||
                        (ins.op == 0x28 ? getter || equals : !getter || equals))
                        throw ParseError{5, 0, "invalid range comparer reference"};
                    auto* program = range_comparer(core.image, ins.operand, tag);
                    if (!program) {
                        typed::TimeComparerRequest request{};
                        request.receiver = typed::TimeComparerRequest::integer_equality(tag);
                        request.name = ins.op == 0x28 ? "get_Default" : "Equals";
                        const auto target = typed::time_comparer_target(core.view(), request, binding.data.at(0), 0);
                        auto value = std::make_unique<typed::LinkedTimeDefault>(core.view(), request, target);
                        program = value.get();
                        index_->range_comparers.emplace(Index::RangeSite{&core.image, {ins.operand, tag}},
                                                        std::move(value));
                    }
                    if (&program->image() != &core.image || program->scalar_operation() != (ins.op == 0x6f) ||
                        !typed::indirect::equal(program->call(ins.operand).signature, binding.signature))
                        throw ParseError{5, 0, "inconsistent range comparer binding"};
                    if (program->bytes() > 1024 * 1024 - graph->bytes_)
                        throw ParseError{7, 0, "range comparer graph budget"};
                    graph->bytes_ += program->bytes();
                    (ins.op == 0x28 ? getter : equals) = true;
                }
                if (!getter || !equals) throw ParseError{5, 0, "missing range comparer operation"};
                return graph;
            }
        }
        if (identity.find(", PublicKeyToken=null, ") == std::string::npos) {
            if ((path.type != "System.ReadOnlySpan`1" && path.type != "System.Span`1") || token >> 24 != 10)
                return {};
            const auto member = tables.string(tables.get(10, token & 0xffffffu, 1));
            if (member != "get_Item" && member != "get_Length" && member != "get_IsEmpty" &&
                member != "Slice" && member != ".ctor") return {};
            if (!index_) index_ = std::make_unique<Index>(images_);
            const typed::LinkedSpanBorrow* borrow = nullptr;
            const auto selected = index_->span_getter(source, token, borrow);
            if (!selected.method) return {};
            return std::shared_ptr<const typed::LinkedGraph>(
                new typed::LinkedGraph(this, source, token, *index_, selected, true, caller, borrow));
        }
        if (!index_) index_ = std::make_unique<Index>(images_);
        const auto& module = *index_->by_image.at(&source);
        const auto nodes = [&](const std::vector<typed::Type>& arguments) {
            Nodes result;
            for (const auto type : arguments) result.push_back(typed::generic_argument_node(module.view(), type));
            return result;
        };
        const auto selected = index_->close(module, token,
            caller ? nodes(caller->declaring_arguments) : Nodes{}, caller ? nodes(caller->method_arguments) : Nodes{});
        return std::shared_ptr<const typed::LinkedGraph>(
            new typed::LinkedGraph(this, source, token, *index_, selected, true, caller));
    }
    const auto status = metadata::read_member_identity(pe, tables, token, ref);
    if (status == 3) throw ParseError{3, 0, "invalid typed MemberRef"};
    if (status) return {};
    typed::LinkedSignature producer;
    const bool yields_half = typed::linked_half_result(ref.type, ref.name, ref.signature, producer) != 0;
    const bool rune_format = typed::linked_rune_format_member(ref);
    const bool wide_int = typed::linked_wide_int_candidate(ref, &tables);
    const bool rune_comparable = typed::linked_rune_comparable_member(ref);
    const bool guid_member = typed::linked_guid_candidate(ref);
    const bool bit_conv = typed::linked_bit_converter_candidate(ref);
    const bool ordinary = rune_format || rune_comparable || yields_half || guid_member || bit_conv || wide_int || typed::linked_candidate(ref);
    const bool inspect_leaf = !ordinary && typed::linked_leaf_request(ref);
    if (!ordinary && !inspect_leaf && ref.assembly.find(", PublicKeyToken=null, ") == std::string::npos) return {};
    // Ordinary user wrappers may carry other value types. Leave those to
    // their original binder unless a Decimal slot requires identity checks.
    typed::DecimalShape shape;
    if (decimal_candidate(ref, shape) && ref.type != "System.Math" && ref.type != "System.Decimal" &&
        !std::all_of(shape.tokens.begin(), shape.tokens.end(),
                     [&](uint32_t token) { return named_decimal(tables, token); })) return {};
    const auto name = std::string_view(ref.assembly).substr(0, ref.assembly.find(','));
    // Once either half of a forwarding chain is present, let the catalog
    // diagnose a missing or mismatched implementation before execution.
    const bool xml = typed::linked_xml_convert(ref);
    const bool thread = typed::linked_thread_reader_member(ref) || typed::linked_current_thread_member(ref) ||
                        typed::linked_thread_schedule_member(ref) ||
        (ref.type == "System.AppDomain" && ref.name == "GetCurrentThreadId" && ref.assembly == runtime_identity);
    if (std::none_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == name || (xml && (image->assembly_name == "System.Private.Xml" ||
                                                            image->assembly_name == "System.Xml.ReaderWriter")) ||
                ((thread || guid_member || bit_conv) && image->assembly_name == "System.Private.CoreLib");
        })) return {};
    if (!index_) index_ = std::make_unique<Index>(images_);
    if (!ordinary && !inspect_leaf) {
        // The caller's class token is meaningful only in its own image.
        // The selected MethodDef is checked independently in the graph.
        typed::LinkedSignature requested;
        const auto& from = *index_->by_image.at(&source);
        if (from.identity == core_identity ||
            !typed::linked_exception_signature(from.view(), ref.signature, requested)) return {};
    }
    if (rune_format || rune_comparable) {
        const auto& from = index_->by_image.at(&source)->view();
        const auto selected = rune_format
            ? typed::linked_rune_format_target(*index_, from, token, ref)
            : typed::linked_rune_comparable_target(*index_, from, token, ref);
        if (!selected.method) return {};
        return std::shared_ptr<const typed::LinkedGraph>(
            new typed::LinkedGraph(this, source, token, *index_, selected, false));
    }
    if (typed::linked_convertible_member(ref)) {
        const auto& from = index_->by_image.at(&source)->view();
        return std::shared_ptr<const typed::LinkedGraph>(
            new typed::LinkedGraph(this, from, token, *index_, ref));
    }
    const auto selected = index_->resolve(source, token, ref);
    if (inspect_leaf && !typed::linked_leaf_target(*index_, selected)) return {};
    if (typed::linked_string_order(ref)) {
        if (!caller || !caller->method || token >> 24 != 10 || selected.inherited || !selected.arguments.empty())
            throw ParseError{5, 0, "invalid String comparison target"};
        const auto& core = index_->checked(*selected.image, *selected.method);
        auto graph = std::make_shared<typed::LinkedSpanOrder>(core, *selected.method);
        return std::shared_ptr<const typed::LinkedGraph>(
            new typed::LinkedGraph(this, source, token, *caller, std::move(graph)));
    }
    if (guid_member) {
        typed::GuidRequest request;
        const auto& from = index_->by_image.at(&source)->view();
        if (!caller || !caller->method || token >> 24 != 10 || selected.inherited || !selected.arguments.empty() ||
            !typed::linked_guid_request(from, token, request))
            throw ParseError{5, 0, "invalid System.Guid target"};
        const auto& core = index_->checked(*selected.image, *selected.method);
        auto graph = std::make_shared<typed::LinkedGuid>(core, *selected.method, request);
        return std::shared_ptr<const typed::LinkedGraph>(
            new typed::LinkedGraph(this, source, token, *caller, std::move(graph)));
    }
    if (bit_conv) {
        if (!caller || !caller->method || token >> 24 != 10 || selected.inherited || !selected.arguments.empty())
            throw ParseError{5, 0, "invalid BitConverter target"};
        typed::BitConverterRequest req;
        const auto& from = index_->by_image.at(&source)->view();
        if (!typed::linked_bit_converter_request(from, token, req))
            throw ParseError{5, 0, "invalid BitConverter request"};
        const auto& core = index_->checked(*selected.image, *selected.method);
        auto graph = std::make_shared<typed::LinkedBitConverter>(core, *selected.method, req);
        return std::shared_ptr<const typed::LinkedGraph>(
            new typed::LinkedGraph(this, source, token, *caller, std::move(graph)));
    }
    if (yields_half) {
        if (!caller || !caller->method || token >> 24 != 10)
            throw ParseError{5, 0, "invalid Half operator caller"};
        const auto& core = index_->checked(*selected.image, *selected.method);
        const auto bind = [&](const Method& op) {
            const typed::LinkedTarget leaf{&core.image, &op, {}};
            return std::shared_ptr<const typed::LinkedGraph>(
                new typed::LinkedGraph(this, core.image, op.token, *index_, leaf, false));
        };
        auto plan = std::make_shared<typed::LinkedScalarConversion>(core, selected, producer, bind);
        return std::shared_ptr<const typed::LinkedGraph>(
            new typed::LinkedGraph(this, source, token, core, selected, producer, *caller, 0, std::move(plan)));
    }
    typed::Type qualifier{};
    if (selected.inherited) qualifier = typed::linked_calendar_member(ref).receiver;
    return std::shared_ptr<const typed::LinkedGraph>(
        new typed::LinkedGraph(this, source, token, *index_, selected, false, nullptr, nullptr, qualifier));
}

WideBridge ManagedCalls::compile_wide_bridge(const Image& image, const Method& entry,
                                             ir::Optimization optimization) {
    // An explicit two-image scope is separate from the ordinary loader
    // policy. There is no implicit lookup, forwarding or intrinsic fallback.
    if (images_.size() != 2 || !images_[0] || !images_[1])
        throw ir::Error{5, entry.token, 0, "invalid wide bridge inputs", &image};
    return compile_wide_bridge(image, entry, *(images_[0] == &image ? images_[1] : images_[0]), optimization);
}

WideBridge ManagedCalls::compile_wide_bridge(const Image& image, const Method& entry, const Image& dependency,
                                             ir::Optimization optimization) {
    return compile_wide_group(image, entry, {&dependency}, optimization);
}

WideBridge ManagedCalls::compile_wide_group(const Image& image, const Method& entry,
                                            const std::vector<const Image*>& dependencies,
                                            ir::Optimization optimization) {
    return compile_wide_graph(image, entry, dependencies, optimization, ir::IntegerScope::DirectWide);
}

WideBridge ManagedCalls::compile_wide_chain(const Image& image, const Method& entry,
                                            const std::vector<const Image*>& dependencies,
                                            ir::Optimization optimization) {
    return compile_wide_graph(image, entry, dependencies, optimization, ir::IntegerScope::ChainedWide);
}

WideBridge ManagedCalls::compile_integer_graph(const Image& image, const Method& entry,
                                               const std::vector<const Image*>& dependencies,
                                               ir::Optimization optimization) {
    if (dependencies.size() < 2)
        throw ir::Error{5, entry.token, 0, "expected multiple integer dependencies", &image};
    return compile_wide_graph(image, entry, dependencies, optimization, ir::IntegerScope::MixedInteger);
}

WideBridge ManagedCalls::compile_float_graph(const Image& image, const Method& entry,
                                             const std::vector<const Image*>& dependencies,
                                             ir::Optimization optimization) {
    if (dependencies.size() < 2)
        throw ir::Error{5, entry.token, 0, "expected multiple float dependencies", &image};
    return compile_wide_graph(image, entry, dependencies, optimization, ir::IntegerScope::FloatGraph);
}

WideBridge ManagedCalls::compile_static_graph(const Image& image, const Method& entry,
                                              const std::vector<const Image*>& dependencies,
                                              ir::Optimization optimization) {
    if (dependencies.size() < 2)
        throw ir::Error{5, entry.token, 0, "expected multiple static dependencies", &image};
    return compile_wide_graph(image, entry, dependencies, optimization, ir::IntegerScope::StaticGraph);
}

WideBridge ManagedCalls::compile_byref_graph(const Image& image, const Method& entry,
                                             const std::vector<const Image*>& dependencies,
                                             ir::Optimization optimization) {
    if (dependencies.size() < 2)
        throw ir::Error{5, entry.token, 0, "expected multiple byref dependencies", &image};
    return compile_wide_graph(image, entry, dependencies, optimization, ir::IntegerScope::ByRefGraph);
}

WideBridge ManagedCalls::compile_wide_graph(const Image& image, const Method& entry,
                                            const std::vector<const Image*>& dependencies,
                                            ir::Optimization optimization, ir::IntegerScope scope) {
    const bool chain = scope != ir::IntegerScope::DirectWide;
    if (dependencies.empty() || !entry.supported || (entry.flags & 0x17u) != 0x16u ||
        (index_ && index_->private_scope))
        throw ir::Error{5, entry.token, 0, "invalid wide bridge inputs", &image};
    // Every explicit dependency must provide at least one reachable frame.
    ir::Linker linker;
    linker.max_functions = 128;
    if (dependencies.size() >= linker.max_functions)
        throw ir::Error{7, entry.token, 0, "wide bridge dependency limit", &image};
    const auto check_load = [&](const Image* requested) {
        if (!requested || !contains_image(*requested))
            throw ir::Error{5, entry.token, 0, "unregistered wide bridge image", &image};
        for (const auto* loaded : images_) {
            if (!loaded || (loaded != requested && loaded->assembly_identity == requested->assembly_identity))
                throw ir::Error{5, entry.token, 0, "ambiguous wide bridge images", &image};
        }
        if (std::count(images_.begin(), images_.end(), requested) != 1)
            throw ir::Error{5, entry.token, 0, "repeated wide bridge image", &image};
    };
    check_load(&image);
    // The catalog is restricted to named loads. Direct-wide mode
    // never resolves an AssemblyRef from a dependency.
    metadata::AssemblyCatalog catalog;
    auto source = std::make_shared<Module>(image);
    source->index = catalog.add_view(source, &image);
    std::map<const Image*, std::shared_ptr<Module>> targets;
    std::map<std::string_view, const Module*> identities;
    for (const auto* dependency : dependencies) {
        check_load(dependency);
        auto target = std::make_shared<Module>(*dependency);
        if (target->identity.find(", PublicKeyToken=null, Flags=0") == std::string::npos ||
            target->identity == source->identity || !identities.emplace(target->identity, target.get()).second)
            throw ir::Error{5, entry.token, 0, "expected distinct application dependencies", &image};
        target->index = catalog.add_view(target, dependency);
        targets.emplace(dependency, std::move(target));
    }
    struct Session {
        const metadata::AssemblyCatalog& catalog;
        const Module& caller;
        const std::map<std::string_view, const Module*>& identities;
        const std::map<const Image*, std::shared_ptr<Module>>& targets;
        bool chain;
        bool byref;
    } session{catalog, *source, identities, targets, chain, scope == ir::IntegerScope::ByRefGraph};
    linker.user = &session;
    linker.resolve = [](void* user, const Image& caller, uint32_t token, const MemberIdentity& ref,
                        const Image*& owner, const Method*& method) -> int32_t {
        const auto& context = *static_cast<const Session*>(user);
        const Module* from = &context.caller;
        if (&caller != &from->image) {
            const auto module = context.targets.find(&caller);
            if (!context.chain || module == context.targets.end()) return 5;
            from = module->second.get();
        }
        const auto found = context.identities.find(ref.assembly);
        const bool sig_size_ok = context.byref
            ? (ref.signature.size() >= 3 && !ref.signature[0] && ref.signature[1] <= 32 &&
               ref.signature.size() <= 3u + 2u * ref.signature[1])
            : (ref.signature.size() >= 3 && !ref.signature[0] && ref.signature[1] <= 32 &&
               ref.signature.size() == 3u + ref.signature[1]);
        if (found == context.identities.end() || from == found->second || !sig_size_ok) return 5;
        try {
            const auto& module = *found->second;
            const auto& reader = module.signatures();
            const auto binding = metadata::resolve_method_hierarchy(from->signatures(), token,
                                                                    reader, context.catalog);
            const auto rid = binding.declaring_type & 0xffffffu;
            const auto row = binding.method_token & 0xffffffu;
            if (binding.referenced_module != module.index || binding.declaring_module != module.index ||
                binding.referenced_type != binding.declaring_type || binding.hierarchy.size() != 1 ||
                !binding.declaring_arguments.empty() || binding.target_mvid != module.image.mvid ||
                binding.declaring_type >> 24 != 2 || rid <= 1 || rid > module.tables.count(2) ||
                !module.access.public_class(rid) || reader.type_arity(binding.declaring_type) ||
                row < module.first(rid) || row >= module.first(rid + 1)) return 5;
            const auto& selected = module.image.methods.at(row - 1);
            if (selected.token != binding.method_token || (selected.flags & 0x17u) != 0x16u ||
                selected.type != ref.type || selected.name != ref.name ||
                selected.signature_size != ref.signature.size() ||
                selected.signature_offset > module.image.bytes.size() ||
                selected.signature_size > module.image.bytes.size() - selected.signature_offset ||
                !std::equal(ref.signature.begin(), ref.signature.end(),
                            module.image.bytes.data() + selected.signature_offset)) return 5;
            owner = &module.image;
            method = &selected;
            return 0;
        } catch (const ParseError& error) {
            return error.status == 4 ? 5 : error.status;
        }
    };
    if (scope == ir::IntegerScope::StaticGraph || scope == ir::IntegerScope::ByRefGraph) {
        const bool byref_graph = scope == ir::IntegerScope::ByRefGraph;
        const auto supported_elem = [](uint8_t elem) noexcept {
            using metadata::ElementType;
            switch (static_cast<ElementType>(elem)) {
            case ElementType::Boolean: case ElementType::Char:
            case ElementType::I1: case ElementType::U1:
            case ElementType::I2: case ElementType::U2:
            case ElementType::I4: case ElementType::U4:
            case ElementType::I8: case ElementType::U8:
            case ElementType::R4: case ElementType::R8:
            case ElementType::NativeInt: case ElementType::NativeUInt:
                return true;
            default:
                return false;
            }
        };
        const auto paired_elem = [](uint8_t elem) noexcept {
            using metadata::ElementType;
            switch (static_cast<ElementType>(elem)) {
            case ElementType::I8: case ElementType::U8:
            case ElementType::R8: case ElementType::NativeInt: case ElementType::NativeUInt:
                return true;
            default:
                return false;
            }
        };
        const auto valid_cctor = [](const Image& img, const Method& m) noexcept {
            return m.name == ".cctor" && (m.flags == 0x1891u || m.flags == 0x1811u) && !m.impl_flags &&
                   m.parameter_count == 0 && m.il_size && m.il_size <= 4096 && m.signature_size == 3 &&
                   m.signature_offset <= img.bytes.size() && img.bytes.size() - m.signature_offset >= 3 &&
                   !img.bytes[m.signature_offset] && !img.bytes[m.signature_offset + 1] &&
                   img.bytes[m.signature_offset + 2] == 1;
        };
        struct StaticFieldInfo {
            uint32_t token = 0;
            uint32_t word_offset = 0;
            uint32_t flags = 0;
            uint8_t element_type = 0;
            std::string_view name;
        };
        struct StaticTypeInfo {
            bool checked = false;
            bool valid = false;
            bool before_field_init = false;
            uint32_t word_count = 0;
            const Method* cctor = nullptr;
            std::map<uint32_t, StaticFieldInfo> fields;
        };
        struct StaticModule {
            const Module* mod = nullptr;
            std::vector<uint32_t> method_starts;
            std::vector<uint32_t> field_starts;
            std::set<uint32_t> attributed_fields;
            std::set<uint32_t> readonly_params;
            std::set<uint32_t> bad_params;
            std::set<uint32_t> generic_types;
            std::map<uint32_t, StaticTypeInfo> types;

            explicit StaticModule(const Module& m) : mod(&m) {
                const uint32_t count = m.tables.count(2);
                method_starts.reserve(count + 1);
                field_starts.reserve(count + 1);
                for (uint32_t rid = 1; rid <= count; ++rid) {
                    method_starts.push_back(m.tables.get(2, rid, 5));
                    field_starts.push_back(m.tables.get(2, rid, 4));
                }
                method_starts.push_back(m.tables.count(6) + 1);
                field_starts.push_back(m.tables.count(4) + 1);
                for (uint32_t rid = 1; rid <= m.tables.count(12); ++rid) {
                    const auto parent = m.tables.get(12, rid, 0);
                    const uint32_t tag = parent & 31u;
                    const uint32_t target_rid = parent >> 5;
                    if (tag == 1u) {
                        attributed_fields.insert(target_rid);
                    } else if (tag == 4u) {
                        const auto ca_type = m.tables.get(12, rid, 1);
                        const uint32_t ctag = ca_type & 7u;
                        const uint32_t crid = ca_type >> 3;
                        bool known_ro = false;
                        bool allowed_other = false;
                        if (ctag == 3u && crid >= 1 && crid <= m.tables.count(10)) {
                            const auto mr_class = m.tables.get(10, crid, 0);
                            const uint32_t mtag = mr_class & 7u;
                            const uint32_t mrid = mr_class >> 3;
                            if (mtag == 1u && mrid >= 1 && mrid <= m.tables.count(1)) {
                                const auto tr_scope = m.tables.get(1, mrid, 0);
                                const auto tr_name = m.tables.string(m.tables.get(1, mrid, 1));
                                const auto tr_ns = m.tables.string(m.tables.get(1, mrid, 2));
                                if ((tr_scope & 3u) == 2u) {
                                    const auto asm_id = metadata::read_assembly_ref(m.pe, m.tables, tr_scope >> 2);
                                    if (asm_id == runtime_identity || asm_id == core_identity) {
                                        if (tr_ns == "System.Runtime.CompilerServices" &&
                                            tr_name == "IsReadOnlyAttribute") {
                                            known_ro = true;
                                        } else if (tr_ns == "System.Runtime.InteropServices" &&
                                                   (tr_name == "InAttribute" || tr_name == "OutAttribute")) {
                                            allowed_other = true;
                                        }
                                    }
                                }
                            } else if (mtag == 0u && mrid >= 1 && mrid <= m.tables.count(2)) {
                                const auto td_name = m.tables.string(m.tables.get(2, mrid, 1));
                                const auto td_ns = m.tables.string(m.tables.get(2, mrid, 2));
                                if (td_ns == "System.Runtime.CompilerServices" &&
                                    td_name == "IsReadOnlyAttribute") {
                                    known_ro = true;
                                }
                            }
                        } else if (ctag == 2u && crid >= 1 && crid <= m.image.methods.size()) {
                            const uint32_t td_rid = owner_of_method(m.image.methods.at(crid - 1));
                            if (td_rid >= 1 && td_rid <= m.tables.count(2)) {
                                const auto td_name = m.tables.string(m.tables.get(2, td_rid, 1));
                                const auto td_ns = m.tables.string(m.tables.get(2, td_rid, 2));
                                if (td_ns == "System.Runtime.CompilerServices" &&
                                    td_name == "IsReadOnlyAttribute") {
                                    known_ro = true;
                                }
                            }
                        }
                        if (known_ro) readonly_params.insert(target_rid);
                        else if (!allowed_other) bad_params.insert(target_rid);
                    }
                }
                for (uint32_t rid = 1; rid <= m.tables.count(42); ++rid) {
                    const auto parent = m.tables.get(42, rid, 2);
                    if (!(parent & 1u)) generic_types.insert(parent >> 1);
                }
            }

            uint32_t owner_of_method(const Method& m) const noexcept {
                const uint32_t row = m.token & 0xffffffu;
                const auto it = std::upper_bound(method_starts.begin(), method_starts.end(), row);
                return it == method_starts.begin() ? 0u : static_cast<uint32_t>(it - method_starts.begin());
            }

            uint32_t owner_of_field(uint32_t field_rid) const noexcept {
                const auto it = std::upper_bound(field_starts.begin(), field_starts.end(), field_rid);
                return it == field_starts.begin() ? 0u : static_cast<uint32_t>(it - field_starts.begin());
            }

            bool has_cctor(uint32_t type_rid) const noexcept {
                if (!type_rid || type_rid >= method_starts.size()) return false;
                for (uint32_t row = method_starts[type_rid - 1]; row < method_starts[type_rid]; ++row) {
                    if (mod->image.methods.at(row - 1).name == ".cctor") return true;
                }
                return false;
            }
        };
        auto inspect_type = [&](StaticModule& sm, uint32_t type_rid) -> const StaticTypeInfo* {
            if (!type_rid || type_rid > sm.mod->tables.count(2)) return nullptr;
            auto& info = sm.types[type_rid];
            if (info.checked) return info.valid ? &info : nullptr;
            info.checked = true;
            if (type_rid > 1 && sm.generic_types.count(type_rid)) return nullptr;
            const auto& tables = sm.mod->tables;
            const auto& img = sm.mod->image;
            for (uint32_t row = sm.method_starts[type_rid - 1]; row < sm.method_starts[type_rid]; ++row) {
                const auto& m = img.methods.at(row - 1);
                if (m.name == ".cctor") {
                    if (info.cctor || !valid_cctor(img, m)) return nullptr;
                    info.cctor = &m;
                }
            }
            const uint32_t first = sm.field_starts[type_rid - 1];
            const uint32_t end = sm.field_starts[type_rid];
            if (!first || end < first || end - first > 65536) return nullptr;
            for (uint32_t rid = first; rid < end; ++rid) {
                const auto flags = tables.get(4, rid, 0);
                if (flags & 0x0040u) continue;  // Literal const has no runtime storage.
                if (!(flags & 0x0010u) || (flags & ~0x0037u) != 0 || sm.attributed_fields.count(rid)) {
                    return nullptr;
                }
                const auto sig = tables.blob(tables.get(4, rid, 2));
                if (sig.size != 2 || img.bytes[sig.offset] != 6 || !supported_elem(img.bytes[sig.offset + 1])) {
                    return nullptr;
                }
                const uint8_t elem = img.bytes[sig.offset + 1];
                const auto fname = tables.string(tables.get(4, rid, 1));
                info.fields.emplace(rid, StaticFieldInfo{0x04000000u | rid, info.word_count, flags, elem, fname});
                info.word_count += paired_elem(elem) ? 2u : 1u;
            }
            if (type_rid == 1 && info.word_count != 0) return nullptr;
            info.before_field_init = type_rid != 1 && (tables.get(2, type_rid, 0) & 0x00100000u) != 0;
            info.valid = true;
            return &info;
        };

        std::map<const Image*, StaticModule> static_modules;
        static_modules.emplace(&image, StaticModule(*source));
        for (const auto& [img, mod] : targets) {
            static_modules.emplace(img, StaticModule(*mod));
        }

        struct StaticSession {
            const Session& calls;
            std::map<const Image*, StaticModule>& modules;
            decltype(inspect_type)& inspect;
            decltype(supported_elem)& supported;
        } static_session{session, static_modules, inspect_type, supported_elem};

        ir::StaticLinker static_linker;
        static_linker.user = &static_session;
        static_linker.resolve_owner = [](void* user, const Image& img, const Method& method,
                                         ir::ResolvedStaticOwner& out) -> int32_t {
            auto& ctx = *static_cast<StaticSession*>(user);
            const auto it = ctx.modules.find(&img);
            if (it == ctx.modules.end()) return 5;
            auto& sm = it->second;
            const uint32_t type_rid = sm.owner_of_method(method);
            if (!type_rid || type_rid > sm.mod->tables.count(2)) return 5;
            out = {};
            out.type_token = 0x02000000u | type_rid;
            try {
                if (sm.has_cctor(1)) {
                    const auto* mod_info = ctx.inspect(sm, 1);
                    if (!mod_info || !mod_info->cctor) return 5;
                    out.module_cctor = mod_info->cctor;
                }
                if (type_rid == 1) {
                    out.type_cctor = out.module_cctor;
                    out.before_field_init = false;
                    out.type_word_count = 0;
                } else if (sm.has_cctor(type_rid)) {
                    const auto* info = ctx.inspect(sm, type_rid);
                    if (!info || !info->cctor) return 5;
                    out.type_cctor = info->cctor;
                    out.before_field_init = info->before_field_init;
                    out.type_word_count = info->word_count;
                }
                return 0;
            } catch (const ParseError& error) {
                return error.status == 4 ? 5 : error.status;
            }
        };
        static_linker.resolve_field = [](void* user, const Image& caller_img, const Method& caller_method,
                                         uint32_t token, bool write, ir::ResolvedStaticField& out) -> int32_t {
            auto& ctx = *static_cast<StaticSession*>(user);
            const auto from_it = ctx.modules.find(&caller_img);
            if (from_it == ctx.modules.end()) return 5;
            auto& from = from_it->second;
            const uint32_t caller_type = from.owner_of_method(caller_method);
            if (!caller_type) return 5;
            const uint32_t table = token >> 24;
            const uint32_t rid = token & 0xffffffu;
            if (!rid) return 3;
            try {
                if (table == 4) {
                    if (rid > from.mod->tables.count(4)) return 3;
                    const uint32_t type_rid = from.owner_of_field(rid);
                    if (type_rid <= 1 || type_rid > from.mod->tables.count(2) ||
                        from.generic_types.count(type_rid)) return 5;
                    const auto* info = ctx.inspect(from, type_rid);
                    if (!info) return 5;
                    const auto fit = info->fields.find(rid);
                    if (fit == info->fields.end()) return 5;
                    const auto& fi = fit->second;
                    const uint32_t access = fi.flags & 7u;
                    if (type_rid == caller_type) {
                        if (access == 7u) return 5;
                    } else {
                        const uint32_t tflags = from.mod->tables.get(2, type_rid, 0);
                        if ((access != 3u && access != 5u && access != 6u) ||
                            ((tflags & 7u) != 0 && !from.mod->access.visible(type_rid)))
                            return 5;
                    }
                    const bool init_only = (fi.flags & 0x0020u) != 0;
                    if (write && init_only &&
                        !(caller_method.name == ".cctor" && caller_type == type_rid)) {
                        return 5;
                    }
                    const Method* mod_cctor = nullptr;
                    if (from.has_cctor(1)) {
                        const auto* mod_info = ctx.inspect(from, 1);
                        if (!mod_info || !mod_info->cctor) return 5;
                        mod_cctor = mod_info->cctor;
                    }
                    out = {&from.mod->image, 0x02000000u | type_rid, fi.token, fi.word_offset,
                           info->word_count, fi.element_type, init_only, info->before_field_init,
                           info->cctor, mod_cctor};
                    return 0;
                }
                if (table == 10) {
                    metadata::MemberIdentity ref;
                    if (const auto st = metadata::read_linked_member_identity(from.mod->pe, from.mod->tables,
                                                                              token, ref)) {
                        return st;
                    }
                    if (ref.signature.size() != 2 || ref.signature[0] != 6 ||
                        !ctx.supported(ref.signature[1])) return 5;
                    const auto target_it = ctx.calls.identities.find(ref.assembly);
                    if (target_it == ctx.calls.identities.end() || target_it->second == from.mod) return 5;
                    const auto& target_mod = *target_it->second;
                    auto& target_sm = ctx.modules.at(&target_mod.image);
                    const auto resolved = ctx.calls.catalog.resolve(ref.assembly, ref.type);
                    if (resolved.module != target_mod.index || resolved.type_rid <= 1 ||
                        resolved.type_rid > target_mod.tables.count(2) ||
                        !target_mod.access.public_class(resolved.type_rid) ||
                        target_mod.signatures().type_arity(0x02000000u | resolved.type_rid))
                        return 5;
                    const auto* info = ctx.inspect(target_sm, resolved.type_rid);
                    if (!info) return 5;
                    const StaticFieldInfo* matched = nullptr;
                    for (const auto& [frid, fi] : info->fields) {
                        if (fi.name != ref.name || fi.element_type != ref.signature[1]) continue;
                        if (matched) return 4;
                        matched = &fi;
                    }
                    if (!matched || (matched->flags & 7u) != 6u) return 5;
                    const bool init_only = (matched->flags & 0x0020u) != 0;
                    if (write && init_only) return 5;
                    const Method* mod_cctor = nullptr;
                    if (target_sm.has_cctor(1)) {
                        const auto* mod_info = ctx.inspect(target_sm, 1);
                        if (!mod_info || !mod_info->cctor) return 5;
                        mod_cctor = mod_info->cctor;
                    }
                    out = {&target_mod.image, 0x02000000u | resolved.type_rid, matched->token,
                           matched->word_offset, info->word_count, matched->element_type, init_only,
                           info->before_field_init, info->cctor, mod_cctor};
                    return 0;
                }
                return 5;
            } catch (const ParseError& error) {
                return error.status == 4 ? 5 : error.status;
            }
        };

        ir::StaticLayout layout;
        ir::ByRefLayout byref_layout;
        ir::Program graph;
        if (byref_graph) {
            ir::ByRefLinker byref_linker;
            byref_linker.user = &static_session;
            byref_linker.resolve_params = [](void* user, const Image& img, const Method& method,
                                             std::vector<ir::ByRefSlot>& slots) -> int32_t {
                auto& ctx = *static_cast<StaticSession*>(user);
                const auto it = ctx.modules.find(&img);
                if (it == ctx.modules.end()) return 5;
                const auto& sm = it->second;
                const auto& tables = sm.mod->tables;
                const uint32_t mrow = method.token & 0xffffffu;
                if (method.token >> 24 != 6 || !mrow || mrow > tables.count(6)) return 3;
                if (slots.size() != 1u + method.parameter_count) return 5;
                try {
                    const uint32_t pfirst = tables.get(6, mrow, 5);
                    const uint32_t pend = mrow < tables.count(6) ? tables.get(6, mrow + 1, 5) : tables.count(8) + 1;
                    if (!pfirst || pend < pfirst || pend > tables.count(8) + 1) return 3;
                    for (uint32_t pid = pfirst; pid < pend; ++pid) {
                        const uint32_t pflags = tables.get(8, pid, 0);
                        const uint32_t pseq = tables.get(8, pid, 1);
                        if ((pflags & ~0x0003u) != 0 || sm.bad_params.count(pid)) return 5;
                        const bool is_ro = sm.readonly_params.count(pid) != 0;
                        const bool is_in = (pflags & 0x0001u) != 0;
                        const bool is_out = (pflags & 0x0002u) != 0;
                        if (pseq == 0) {
                            if (is_ro || is_out || is_in) return 5;
                            continue;
                        }
                        if (pseq > method.parameter_count) return 3;
                        auto& slot = slots[pseq];
                        if (is_ro) {
                            if (!slot.byref || is_out) return 5;
                            slot.read_only = true;
                        } else if (is_out) {
                            if (!slot.byref || is_in) return 5;
                            slot.out_param = true;
                        }
                    }
                    return 0;
                } catch (const ParseError& error) {
                    return error.status == 4 ? 5 : error.status;
                }
            };
            graph = ir::compile_byref_graph(image, entry, dependencies, linker, static_linker,
                                            byref_linker, layout, byref_layout, optimization);
        } else {
            graph = ir::compile_static_graph(image, entry, dependencies, linker, static_linker,
                                             layout, optimization);
        }
        std::set<const Image*> reached;
        for (const auto& fn : graph.functions) {
            const auto& module = fn.image == &image ? *source : *targets.at(fn.image);
            const auto& method = *fn.method;
            const bool body_ok = fn.initializer_body
                ? valid_cctor(*fn.image, method)
                : (typed::linked_static_body(method) && method.il_size <= 4096);
            if (!body_ok || bcl::net10::requires_vm_layout(module.identity, method))
                throw ir::Error{5, method.token, 0, "invalid static graph body", fn.image};
            for (const auto& ins : fn.code) {
                if (ins.op == ir::Op::Intrinsic)
                    throw ir::Error{5, method.token, ins.il_offset, "invalid static graph operation", fn.image};
                if (!byref_graph && (ins.op == ir::Op::LoadLocalAddr || ins.op == ir::Op::LoadStaticAddr ||
                                     ins.op == ir::Op::LoadIndirect || ins.op == ir::Op::StoreIndirect))
                    throw ir::Error{5, method.token, ins.il_offset, "invalid static graph operation", fn.image};
                if (ins.op == ir::Op::LoadStatic || ins.op == ir::Op::StoreStatic ||
                    ins.op == ir::Op::LoadStaticAddr) {
                    const auto* owner = layout.types.at(layout.fields.at(ins.target).type_index).image;
                    if (owner != fn.image) {
                        if (!targets.count(owner) || ins.immediate >> 24 != 10)
                            throw ir::Error{5, method.token, ins.il_offset, "inaccessible static field", fn.image};
                        reached.insert(owner);
                    }
                    continue;
                }
                if (ins.op != ir::Op::Call) continue;
                const auto& to = graph.functions.at(ins.target);
                const bool local = to.image == fn.image;
                if (local) {
                    const bool bootstrap_call = fn.initializer_body && method.type == "<Module>" && to.bootstrap;
                    if ((to.image != &image && !targets.count(to.image)) ||
                        (!bootstrap_call && !typed::linked_module_access(*to.method, to.method->type == method.type)))
                        throw ir::Error{5, method.token, ins.il_offset, "inaccessible static graph call", fn.image};
                } else {
                    if (!targets.count(to.image) || ins.immediate >> 24 != 10)
                        throw ir::Error{5, method.token, ins.il_offset, "inaccessible static graph call", fn.image};
                    reached.insert(to.image);
                }
            }
        }
        if (reached.size() != targets.size())
            throw ir::Error{5, entry.token, 0, "unused wide bridge dependency", &image};
        if (byref_graph) {
            return WideBridge(std::move(graph), std::move(layout), std::move(byref_layout));
        }
        return WideBridge(std::move(graph), std::move(layout));
    }

    auto graph = ir::compile_wide_graph(image, entry, dependencies, linker, optimization, scope);
    std::set<const Image*> reached;
    bool indirect = false;
    for (const auto& fn : graph.functions) {
        const auto& module = fn.image == &image ? *source : *targets.at(fn.image);
        const auto& method = *fn.method;
        if (!typed::linked_static_body(method) || method.il_size > 4096 || module.needs_init(method) ||
            bcl::net10::requires_vm_layout(module.identity, method))
            throw ir::Error{5, method.token, 0, "wide bridge requires stateless IL", fn.image};
        // Both backends use the checked scalar call boundary. No typed
        // catch or initializer can run.
        for (const auto& ins : fn.code) {
            if (ins.op == ir::Op::Intrinsic || ins.op == ir::Op::StoreStatic || ins.op == ir::Op::LoadStatic)
                throw ir::Error{5, method.token, ins.il_offset, "invalid wide bridge operation", fn.image};
            if (ins.op != ir::Op::Call) continue;
            const auto& to = graph.functions.at(ins.target);
            const bool local = to.image == fn.image;
            if (!targets.count(to.image) ||
                (local && !typed::linked_module_access(*to.method, to.method->type == method.type)) ||
                (!local && (ins.immediate >> 24 != 10 || (!chain && fn.image != &image))))
                throw ir::Error{5, method.token, ins.il_offset, "inaccessible wide bridge call", fn.image};
            if (!local) {
                reached.insert(to.image);
                if (fn.image != &image) indirect = true;
            }
        }
    }
    if (scope == ir::IntegerScope::ChainedWide && !indirect)
        throw ir::Error{5, entry.token, 0, "missing indirect wide bridge call", &image};
    if (reached.size() != targets.size())
        throw ir::Error{5, entry.token, 0, "unused wide bridge dependency", &image};
    return WideBridge(std::move(graph));
}

#include "vm/typed/string_reader_bind.inc"

ir::Program ManagedCalls::compile(const Image& image, const Method& entry) {
    if (images_.empty()) return ir::compile(image, entry);
    struct Session {
        ManagedCalls& calls;
        const Image& root;
    } session{*this, image};
    ir::Linker linker;
    linker.optional_resolver = true;
    linker.user = &session;
    linker.resolve = [](void* user, const Image& caller, uint32_t token, const MemberIdentity& ref,
                        const Image*& target, const Method*& method) -> int32_t {
        auto& state = *static_cast<Session*>(user);
        try {
            // Validate the foreign graph before admitting its first edge.
            // Lower its methods into the caller's shared IR index and budget.
            if (&caller != &state.root) {
                return Index::strict(state.calls.index_.get(), caller, token, ref, target, method);
            }
            const auto graph = state.calls.select(caller, token, ref);
            if (!graph.functions.empty()) {
                target = graph.functions.front().image;
                method = graph.functions.front().method;
            } else if (typed::linked_candidate(ref)) {
                // Select a typed plan before running even when an old scalar
                // intrinsic with this name is present during migration.
                const auto name = std::string_view(ref.assembly).substr(0, ref.assembly.find(','));
                for (const auto* candidate : state.calls.images_)
                    if (candidate->assembly_name == name) return 5;
            }
            return 0;
        } catch (const ParseError& e) {
            return e.status == 4 ? 5 : e.status;
        }
    };
    return ir::compile_linked(image, entry, linker);
}

#include "vm/typed/string_writer_bind.inc"

#include "vm/typed/linked_hash_code.inc"

#include "vm/typed/linked_timespan_text_bind.inc"

}  // namespace novaclr::vm

#include "vm/typed/linked_uri_bind.inc"

#include "vm/typed/linked_stopwatch.inc"

#include "vm/typed/linked_environment.inc"
#include "vm/typed/linked_interlocked.inc"

#define NOVACLR_LINQ_EXTRA_BIND
#include "vm/typed/linked_linq_extra.inc"
#undef NOVACLR_LINQ_EXTRA_BIND

#define NOVACLR_LINQ_SETOPS_BIND
#include "vm/typed/linked_linq_setops.inc"
#undef NOVACLR_LINQ_SETOPS_BIND

#include "vm/typed/linked_runtime_info.inc"
