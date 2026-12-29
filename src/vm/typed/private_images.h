#ifndef NOVACLR_VM_TYPED_PRIVATE_IMAGES_H
#define NOVACLR_VM_TYPED_PRIVATE_IMAGES_H

#include "metadata/method_identity.h"
#include "metadata/type_spec.h"
#include "vm/typed/array_identity.h"
#include "vm/typed/array_statics.h"
#include "vm/typed/assembly_context.h"
#include "vm/typed/delegate_bind.h"
#include "vm/typed/delegates.h"
#include "vm/typed/image_lookup.h"
#include "vm/typed/linked_array_empty.h"
#include "vm/typed/linked_signature.h"
#include "vm/typed/member_lookup.h"
#include "vm/typed/linked_type_query.h"
#include "vm/typed/module_index.h"
#include "vm/typed/private_references.h"

#include <algorithm>
#include <set>

namespace novaclr::vm::typed {

// A stream-owned image can have the same name, MVID, bytes and row numbers
// as an independent load. Only the loader's non-reused handle distinguishes
// those generations. No private TypeDef or MethodDef is a caller-side token.
class PrivateImages final {
public:
    struct Definition {
        uint32_t assembly;
        uint32_t token;
        // Array types have a nil TypeDef and a live, image-local element.
        // Rank zero is a vector. Rank one describes the distinct [*] form.
        uint32_t element = 0;
        uint32_t rank = 0;
        uint32_t depth = 0;
        uint32_t generic = 0;  // Canonical private definition of a closed type.
        uint32_t nodes = 1;    // Bound expansion of repeated substituted arguments.
        uint32_t declaring = 0;  // Closed declaring type for a projected MethodDef.
    };

    static bool type(uint32_t id) { return (id >> 24) == 0xf3; }
    static bool method(uint32_t id) { return (id >> 24) == 0xf4; }

    const Definition& definition(uint32_t id) const {
        const auto found = handles_.find(id);
        if (found == handles_.end()) throw StorageError{3, "retired private definition"};
        return found->second;
    }

    // A local TypeDef token is only unique within this live image. Release
    // its RuntimeTypeCache fields with the slot on context collection.
    LinkedTypeQuery::Result linked_property(const AssemblyContexts& contexts, const LinkedTypeQuery& query,
                                            uint32_t id, const interp::Options& options,
                                            LinkedTypeQuery::Trace* trace) {
        const auto& def = definition(id);
        auto& slot = images_.at(def.assembly);
        if (!slot.metadata.image || contexts.private_image(def.assembly) != slot.metadata.image)
            throw StorageError{3, "retired private type owner"};
        // CoreLib runs in the declaring image's plan. TypeDefs stay local to
        // this plan, while closed arguments retain their actual loader handles.
        using Entry = LinkedTypeQuery::Entry;
        if (def.token >> 24 == 42) {
            const auto& t = slot.module->tables;
            const auto row = def.token & 0xffffffu;
            const auto method = 0x06000000u | (t.get(42, row, 2) >> 1);
            const auto ordinal = t.get(42, row, 0);
            const auto found = slot.type_runtime.parameter_lists.find(method);
            if (found == slot.type_runtime.parameter_lists.end() || ordinal >= found->second.size())
                throw StorageError{3, "unbound private method parameter"};
            return query.execute(slot.metadata, slot.type_runtime, found->second[ordinal], options, trace);
        }
        if (query.entry() == Entry::Arguments && !def.element && !def.generic &&
            slot.metadata.classes.at(def.token).generic)
            throw StorageError{5, "open private parameter projection"};
        auto& projections = slot.type_runtime.projections;
        auto current = id;
        while (!projections.count(current)) {
            const auto& array = definition(current);
            if (!array.element) break;
            const auto& element = definition(array.element);
            const auto inner = element.element || element.generic ? array.element : element.token;
            projections.emplace(current, ManagedCalls::ReflectedGeneric{
                current, 0, false, false, {}, 0, 0, 0, inner, array.rank});
            current = array.element;
        }
        auto result = query.execute(slot.metadata, slot.type_runtime, def.element || def.generic ? id : def.token,
                                    options, trace);
        if (query.entry() == Entry::Definition && !result.execution.status && result.value) {
            if (def.element || result.value != def.token) throw StorageError{3, "invalid private generic definition"};
            result.value = def.generic ? def.generic : id;
        }
        return result;
    }

    // Execute MethodInfo.GetGenericArguments against its owning plan. The
    // outward identities include the closed declaring type and loader slot.
    LinkedTypeQuery::Result linked_method_arguments(const AssemblyContexts& contexts, const LinkedTypeQuery& query,
                                                    uint32_t id, const interp::Options& options,
                                                    LinkedTypeQuery::Trace* trace) {
        const auto member = definition(id);
        auto& slot = images_.at(member.assembly);
        if (!method(id) || member.token >> 24 != 6 || !slot.metadata.image ||
            contexts.private_image(member.assembly) != slot.metadata.image)
            throw StorageError{3, "invalid private method parameter source"};
        auto result = query.execute(slot.metadata, slot.type_runtime, member.token, options, trace);
        if (result.execution.status || result.arguments.empty()) return result;
        const auto owner = member.declaring ? member.declaring :
            intern(member.assembly, slot.module->owners.at(member.token), next_type_);
        if (!slot.signatures) index_parameters(slot);
        for (uint32_t i = 0; i < result.arguments.size(); ++i) {
            const auto handle = result.arguments[i];
            if (handle >> 24 != 0xf9 || !(handle & 0xffffffu)) throw StorageError{3, "invalid method variable"};
            const auto& variable = slot.type_runtime.parameters.at((handle & 0xffffffu) - 1);
            if (variable.owner != member.token || variable.position != i ||
                variable.token != slot.method_variables.at(member.token).at(i))
                throw StorageError{3, "mismatched method variable"};
            result.arguments[i] = method_variable(slot, owner, member.token, i);
        }
        return result;
    }

    // Reuse the image-local reflection implementation. A private manifest
    // module is represented outside its slot by the defining assembly ID.
    static bool handles_query(const AssemblyContexts& contexts, const Call& call, uint32_t receiver) {
        using image_query::Op;
        if (!call.signature.instance) return false;
        switch (static_cast<Op>(call.id)) {
        case Op::FindInAssembly:
            return receiver != embedded_assembly;
        case Op::ManifestModule: case Op::FindModule:
        case Op::ModuleAssembly: case Op::ModuleScopeName: case Op::ModuleId: case Op::ModuleToken:
        case Op::FindInModule: case Op::ResolveType:
            return contexts.private_image(receiver) != nullptr;
        case Op::Nested: case Op::QualifiedName: case Op::MakeArray: case Op::ArrayRank:
            return type(receiver);
        default:
            return false;
        }
    }

    Number query(AssemblyContexts& contexts, const Call& call, uint32_t receiver,
                 uint32_t first, uint32_t second, uint32_t third, StringPool& strings, GuidValues& guids) {
        const auto owner = type(receiver) ? definition(receiver) :
            Definition{receiver, call.owner.kind == Kind::RuntimeModule ? image_query::local_module : embedded_assembly};
        auto& slot = open(contexts, owner.assembly);
        using image_query::Op;
        const auto op = static_cast<Op>(call.id);
        if (op == Op::MakeArray) return {Kind::RuntimeType, make_array(receiver, 0)};
        if (op == Op::ArrayRank) {
            if (!owner.element) throw StorageError{6, "System.ArgumentException"};
            return {Kind::I32, owner.rank ? owner.rank : 1u};
        }
        if (owner.element || (owner.generic && op == Op::QualifiedName)) {
            if (op == Op::Nested) {
                if (!first) throw StorageError{6, "System.ArgumentNullException"};
                return {Kind::RuntimeType, 0};
            }
            if (op != Op::QualifiedName) throw StorageError{5, "unsupported private array query"};
            const auto type_name = name(receiver, properties::Id::FullName, strings);
            return {Kind::String, image_query::Lookup::qualify(strings,
                assembly_display_name(*slot.metadata.image, strings), type_name)};
        }
        if (op == Op::ResolveType && (first >> 24) == 1) {
            return resolve_reference(contexts, owner.assembly, first, strings);
        }
        if (op == Op::ResolveType && (first >> 24) == 27)
            return {Kind::RuntimeType, resolve_spec(contexts, owner.assembly, first, strings, 0)};
        std::vector<uint32_t> dimensions;
        const auto result = slot.lookup.invoke(call, owner.token, first, second, third,
                                               slot.metadata, strings, guids, nullptr, &dimensions);
        if (!result.bits) return result;
        if (result.kind == Kind::RuntimeModule || result.kind == Kind::AssemblyContext)
            return {result.kind, owner.assembly};
        if (result.kind == Kind::RuntimeType) {
            auto id = intern(owner.assembly, static_cast<uint32_t>(result.bits), next_type_);
            if (slot.private_references && (op == Op::FindInAssembly || op == Op::FindInModule)) {
                // Name resolution loads the base and interface dependencies
                // before returning the type. Module's two-argument overload
                // takes ignoreCase, not throwOnError.
                const bool fail = second && (op != Op::FindInModule || call.signature.parameters.size() != 2);
                try {
                    InterfaceWalk walk;
                    walk.loading = true;
                    interfaces(contexts, id, strings, walk);
                } catch (const StorageError& error) {
                    if (fail || error.status != 6 || (std::string_view(error.reason) != "System.IO.FileNotFoundException" &&
                        std::string_view(error.reason) != "System.TypeLoadException")) throw;
                    return {Kind::RuntimeType, 0};
                }
            }
            for (const auto rank : dimensions) id = make_array(id, rank);
            return {Kind::RuntimeType, id};
        }
        return result;
    }

    uint32_t enclosing(uint32_t id) {
        const auto item = definition(id);
        if (item.token >> 24 == 42) return item.declaring;
        if (item.element) return 0;
        const auto token = images_.at(item.assembly).metadata.classes.at(item.token).enclosing;
        return token ? intern(item.assembly, token, next_type_) : 0;
    }

    RuntimeTypeDefinition type_definition(uint32_t id) const {
        if (!type(id)) throw StorageError{3, "private definition is not a type"};
        const auto& item = definition(id);
        if (item.element || item.generic) throw StorageError{5, "private type requires a constructed owner"};
        const auto& slot = images_.at(item.assembly);
        return {item.assembly, item.token, slot.module->tables, slot.metadata.classes};
    }

    uint32_t name(uint32_t id, properties::Id which, StringPool& strings) {
        auto item = definition(id);
        auto& slot = images_.at(item.assembly);
        std::vector<uint32_t> ranks;
        while (item.element) {
            ranks.push_back(item.rank);
            id = item.element;
            item = definition(id);
        }
        const auto base = slot.lookup.local_name(slot.metadata, strings, item.token, which);
        const bool constructed = item.generic && which == properties::Id::FullName;
        if ((!constructed && ranks.empty()) || which == properties::Id::Namespace) return base;
        auto text = strings.text(base);
        if (constructed) {
            text += u'[';
            const auto& args = slot.type_runtime.projections.at(id).arguments;
            for (size_t i = 0; i < args.size(); ++i) {
                if (i) text += u',';
                text += u'[';
                append_qualified(text, args[i], strings);
                text += u']';
            }
            text += u']';
        }
        for (auto it = ranks.rbegin(); it != ranks.rend(); ++it) append_rank(text, *it);
        return strings.create(std::move(text));
    }

    Number type_property(uint32_t id, properties::Id property) const {
        using properties::Id;
        auto item = definition(id);
        if (property == Id::ElementType) return {Kind::RuntimeType, item.element};
        const auto& plan = images_.at(item.assembly).metadata;
        if (property == Id::IsVisible) return {Kind::I32, visible(id)};
        if (item.generic) {
            if (property == Id::IsTypeDefinition || property == Id::IsGenericTypeDefinition ||
                property == Id::ContainsGenericParameters) return {Kind::I32, 0};
            if (property == Id::IsConstructedGenericType) return {Kind::I32, 1};
        }
        if (item.element) {
            if (property == Id::BaseType) return {Kind::RuntimeType, static_cast<uint32_t>(Kind::SystemArray)};
            const auto flag = properties::type_flag(property, {}, false, false, true, item.rank != 0);
            if (flag >= 0) return {Kind::I32, static_cast<uint32_t>(flag)};
        } else if ((property >= Id::IsPublic && property <= Id::HasElementType) ||
                   property == Id::IsTypeDefinition || property == Id::IsInterface ||
                   property == Id::IsGenericType || property == Id::IsGenericTypeDefinition ||
                   property == Id::ContainsGenericParameters || property == Id::IsConstructedGenericType) {
            const auto flag = properties::local_flag(property, plan.classes.at(item.token), false);
            if (flag >= 0) return {Kind::I32, static_cast<uint32_t>(flag)};
        }
        throw StorageError{5, "unsupported private type property"};
    }

    static bool handles_types(const AssemblyContexts& contexts, const Call& call, uint32_t receiver) {
        using member_query::Op;
        const auto op = static_cast<Op>(call.id);
        if (op == Op::Types || op == Op::ExportedTypes)
            return call.signature.instance && contexts.private_image(receiver) != nullptr;
        if (!call.signature.instance && (call.signature.parameters.empty() ||
                                         call.signature.parameters.front() != member_query::type)) return false;
        if (!type(receiver)) return false;
        return op == Op::Interface || op == Op::Interfaces ||
            (op == Op::Many && call.signature.result == member_query::array(member_query::type));
    }

    Number query_types(AssemblyContexts& contexts, const Call& call, uint32_t receiver,
                       const uint64_t* inputs, StringPool& strings, FieldRefs& fields, member_query::Lookup& caller) {
        using member_query::Op;
        const auto op = static_cast<Op>(call.id);
        const auto owner = type(receiver) ? definition(receiver) : Definition{receiver, 0};
        auto& slot = open(contexts, owner.assembly);
        if (op == Op::Interface || op == Op::Interfaces) {
            if (op == Op::Interface && !inputs[0]) throw StorageError{6, "System.ArgumentNullException"};
            if (owner.element) throw StorageError{5, "private array interface projection"};
            InterfaceWalk walk;
            interfaces(contexts, receiver, strings, walk);
            if (op == Op::Interfaces) return caller.type_arguments(walk.ids, fields);
            const auto& key = strings.text(static_cast<uint32_t>(inputs[0]));
            uint32_t match = 0;
            for (const auto id : walk.ids) {
                const auto item = definition(id);
                auto& source = images_.at(item.assembly);
                if (!source.lookup.matches_name(source.metadata, strings, item.token, key, inputs[1] != 0)) continue;
                if (match) throw StorageError{6, "System.Reflection.AmbiguousMatchException"};
                match = id;
            }
            return {Kind::RuntimeType, match};
        }
        // Publish only in the caller's vector store. Non-empty results are
        // independent snapshots and the empty vector is shared with Type[].
        if (owner.element) return caller.type_arguments({}, fields);
        const auto count = call.signature.parameters.size() - !call.signature.instance;
        const auto flags = count ? static_cast<uint32_t>(inputs[0]) : 16u;
        auto ids = slot.members.declared_types(slot.metadata, owner.token, flags, op == Op::ExportedTypes);
        for (auto& id : ids) id = intern(owner.assembly, id, next_type_);
        return caller.type_arguments(ids, fields);
    }

    // RuntimeTypeCache exposes descriptors, not the binder's choice. Resolve
    // parameter nodes only when the managed candidate filter requests them,
    // in the declaring image, with its own loader and assembly references.
    void prepare_search(LinkedTypeQuery::Search& request, AssemblyContexts& contexts, StringPool& strings) {
        const auto item = definition(request.owner);
        if (item.element) throw StorageError{5, "unsupported private array search owner"};
        auto& slot = images_.at(item.assembly);
        if (!slot.metadata.image || contexts.private_image(item.assembly) != slot.metadata.image)
            throw StorageError{3, "retired private search owner"};
        const auto& cls = slot.metadata.classes.at(item.token);
        if (cls.generic != (item.generic != 0) || cls.value_type || cls.delegate ||
            (!cls.extends_object && !cls.is_interface))
            throw StorageError{5, "unsupported private member hierarchy"};
        if (request.name) request.key = strings.text(request.name);
        request.interface_owner = cls.is_interface;
        request.members = [&slot, &strings, item](bool ctor, bool ignore, std::u16string_view key) {
            const auto& module = *slot.module;
            const auto& rows = module.tables;
            const auto rid = item.token & 0xffffffu;
            const auto begin = rows.get(2, rid, 5);
            const auto end = rid == rows.count(2) ? rows.count(6) + 1 : rows.get(2, rid + 1, 5);
            std::vector<LinkedTypeQuery::Candidate> found;
            for (auto index = begin; index < end; ++index) {
                const auto& method = module.image.methods.at(index - 1);
                if (ctor) {
                    if (method.name != ".ctor" && method.name != ".cctor") continue;
                } else {
                    if (method.name == ".ctor" || method.name == ".cctor") continue;
                    const auto text = domain_metadata_string(strings, method.name);
                    if (compare_char_text(key, strings.text(text), ignore)) continue;
                }
                if ((method.calling_convention & 0x0fu) || (ctor && (method.calling_convention & 0x10u)))
                    throw StorageError{5, "unsupported private method signature"};
                if (!slot.signatures) index_parameters(slot);
                const auto arity = slot.signatures->method_scope(method.token).method_arity;
                if (!!arity != !!(method.calling_convention & 0x10u) ||
                    (arity && slot.signatures->read(method.token).generic_arity != arity))
                    throw StorageError{3, "invalid private generic method signature"};
                const auto visibility = (method.flags & 7u) == 6 ? 16u : 32u;
                const auto scope = (method.flags & 0x10u) ? 8u : 4u;
                if (found.size() >= 64) throw StorageError{7, "private candidate limit"};
                found.push_back({method.token, visibility | scope, method.parameter_count, arity});
            }
            return found;
        };
        request.parameters = [this, item, &slot, &contexts, &strings, owner = request.owner](uint32_t token) {
            if (slot.module->owners.at(token) != item.token) throw StorageError{3, "invalid private method owner"};
            if (!slot.signatures) index_parameters(slot);
            const auto method = slot.signatures->read(token);
            const auto& nodes = method.signature.children;
            const std::vector<uint32_t> none;
            const auto& variables = item.generic ? slot.type_runtime.projections.at(owner).arguments : none;
            std::vector<uint32_t> parameters;
            for (size_t i = 1; i < nodes.size(); ++i)
                parameters.push_back(project(contexts, item.assembly, nodes[i], variables, strings, token, owner));
            return parameters;
        };
        request.can_cast = [this, &contexts, &strings](uint32_t source, uint32_t target) {
            return assignable(contexts, source, target, strings, 0);
        };
        request.return_type = [this, item, &slot, &contexts, &strings, owner = request.owner](uint32_t token) {
            if (slot.module->owners.at(token) != item.token) throw StorageError{3, "invalid signature owner"};
            if (!slot.signatures) index_parameters(slot);
            const auto method = slot.signatures->read(token);
            const auto& result = method.signature.children.at(0);
            if (result.kind == metadata::ElementType::Void) return 0u;
            const std::vector<uint32_t> none;
            const auto& variables = item.generic ? slot.type_runtime.projections.at(owner).arguments : none;
            return project(contexts, item.assembly, result, variables, strings, token, owner);
        };
        request.method_name = [item, &slot](uint32_t token) -> std::string_view {
            if (slot.module->owners.at(token) != item.token) throw StorageError{3, "invalid private name owner"};
            return slot.module->image.methods.at((token & 0xffffffu) - 1).name;
        };
        request.method_instantiation = [item, &slot, &strings](uint32_t token) {
            if (slot.module->owners.at(token) != item.token || !slot.method_variables.count(token))
                throw StorageError{3, "invalid private method instantiation"};
            const auto& t = slot.module->tables;
            std::u16string text = u"[";
            for (const auto param : slot.method_variables.at(token)) {
                if (text.size() > 1) text += u',';
                const auto name = domain_metadata_string(strings, t.string(t.get(42, param & 0xffffffu, 3)));
                text += strings.text(name);
                if (text.size() > 2048) throw StorageError{7, "private method display limit"};
            }
            text += u']';
            return text;
        };
        request.enclosing = [this](uint32_t id) { return enclosing(id); };
        request.component = [this](uint32_t id) { return definition(id).element; };
        request.type_name = [this, &strings](uint32_t id, bool full) {
            std::u16string text;
            append_display_name(text, id, full, strings, 0);
            return text;
        };
        request.element = [this](uint32_t id) {
            if (!type(id)) throw StorageError{5, "unsupported binder type handle"};
            const auto& shape = definition(id);
            if (shape.token >> 24 == 42) return 0x1eu;
            if (shape.element) return shape.rank ? 0x14u : 0x1du;
            return images_.at(shape.assembly).metadata.classes.at(shape.token).value_type ? 0x11u : 0x12u;
        };
        request.publish = [this, item, &slot, owner = request.owner](uint32_t token) {
            if (slot.module->owners.at(token) != item.token) throw StorageError{3, "invalid search result owner"};
            Definition member{item.assembly, token};
            if (item.generic) member.declaring = owner;
            return intern(member, next_method_);
        };
    }

    Number find_method(uint32_t id, const Call& call, const uint64_t* inputs,
                       StringPool& strings, FieldRefs& fields) {
        if (call.id != static_cast<uint32_t>(member_query::Op::One) ||
            !call.signature.instance || call.signature.result != member_query::method)
            throw StorageError{5, "unsupported private member query"};
        const auto item = definition(id);
        if (item.element || item.generic) throw StorageError{5, "unsupported private constructed member"};
        auto& slot = images_.at(item.assembly);
        const auto result = slot.members.invoke(call, item.token, inputs, slot.metadata, slot.module->pe,
                                                slot.module->tables, strings, fields);
        const auto token = static_cast<uint32_t>(result.bits);
        if (!token) return result;
        if (slot.module->owners.at(token) != item.token)
            throw StorageError{5, "inherited private method projection"};
        return {Kind::MethodInfo, intern(item.assembly, token, next_method_)};
    }

    const Module& parameter_module(const AssemblyContexts& contexts, uint32_t id) const {
        if (!method(id)) throw StorageError{3, "invalid private parameter source"};
        const auto& item = definition(id);
        const auto& slot = images_.at(item.assembly);
        if (!slot.module || contexts.private_image(item.assembly) != slot.metadata.image ||
            &slot.module->image != slot.metadata.image || !slot.module->owners.count(item.token))
            throw StorageError{3, "retired private parameter source"};
        return *slot.module;
    }

    Number method_property(uint32_t id, properties::Id property, StringPool& strings) {
        const auto item = definition(id);
        auto& slot = images_.at(item.assembly);
        // Local module IDs and loader state may never escape their image.
        if (property == properties::Id::MemberModule || property == properties::Id::IsCollectible)
            throw StorageError{5, "unsupported private method property"};
        if (item.declaring && (property == properties::Id::DeclaringType || property == properties::Id::ReflectedType))
            return {Kind::RuntimeType, item.declaring};
        const auto result = slot.members.common(slot.module->tables, strings, item.token, property);
        if (result.kind != Kind::RuntimeType) return result;
        return {Kind::RuntimeType, intern(item.assembly, static_cast<uint32_t>(result.bits), next_type_)};
    }

    template<class Initialize>
    uint32_t bind(uint32_t id, const std::u16string* name, bool fold, const Module& caller,
                  uint32_t delegate, const Signature& signature, Delegates& delegates, Initialize initialize) {
        const auto item = definition(id);
        if (item.element) throw StorageError{5, "unsupported private array delegate owner"};
        auto& slot = images_.at(item.assembly);
        const auto& module = *slot.module;
        const auto declaring = name ? item.token : module.owners.at(item.token);
        const auto& owner = slot.metadata.classes.at(declaring);
        if (owner.generic || owner.is_interface || owner.value_type || owner.delegate)
            throw StorageError{5, "unsupported private delegate owner"};
        const auto count = signature.parameters.size();
        if (count > 16 || signature.result != Type{Kind::I32} ||
            !std::all_of(signature.parameters.begin(), signature.parameters.end(),
                         [](Type type) { return type == Type{Kind::I32}; }) ||
            !integer_delegate(caller, delegate, static_cast<uint8_t>(count)))
            throw StorageError{5, "unsupported private delegate signature"};
        std::string key;
        if (name && !delegate_name_key(*name, key))
            throw StorageError{5, "unsupported delegate method name"};
        const auto& rows = module.tables;
        const auto rid = declaring & 0xffffffu;
        const auto start = name ? rows.get(2, rid, 5) : item.token & 0xffffffu;
        const auto end = !name ? start + 1 : rid == rows.count(2) ? rows.count(6) + 1 : rows.get(2, rid + 1, 5);
        for (auto index = start; index < end; ++index) {
            const auto& candidate = module.image.methods.at(index - 1);
            if ((candidate.flags & 0x17u) != 0x16u || (candidate.flags & 0x0400u) || !candidate.il_size ||
                candidate.calling_convention || candidate.parameter_count != count) continue;
            if (name) {
                std::string candidate_key;
                if (!delegate_name_key(candidate.name, candidate_key) || candidate_key != key ||
                    (!fold && !std::equal(name->begin(), name->end(), candidate.name.begin(), candidate.name.end())))
                    continue;
            }
            // Boolean and narrow integers have I4 stack representations.
            // This boundary requires the exact CLI types on both sides.
            Shape shape(module, rows.blob(rows.get(6, index, 4)));
            if (integer_method(shape, false, static_cast<uint8_t>(count))) {
                const auto bound = intern(item.assembly, candidate.token, next_method_);
                // A mismatch never triggers <Module>. A failing initializer
                // must not publish a delegate or consume a delegate slot.
                if (slot.metadata.classes.at(0x02000001u).initializer) {
                    const auto phase = slot.state.initializers.find(0x02000001u);
                    if (phase == slot.state.initializers.end() || phase->second == StaticState::Phase::Failed)
                        initialize(bound);
                }
                return delegates.publish_singleton(delegate, {0, bound}, true);
            }
        }
        return 0;
    }

    Signature invocation_signature(uint32_t id) const {
        const auto item = definition(id);
        const auto& slot = images_.at(item.assembly);
        const auto& module = *slot.module;
        const auto& owner = slot.metadata.classes.at(module.owners.at(item.token));
        const auto rid = item.token & 0xffffffu;
        const auto& candidate = module.image.methods.at(rid - 1);
        const auto count = candidate.parameter_count;
        Shape shape(module, module.tables.blob(module.tables.get(6, rid, 4)));
        if (owner.generic || owner.is_interface || owner.value_type || owner.delegate ||
            candidate.token != item.token || (candidate.flags & 0x17u) != 0x16u ||
            (candidate.flags & 0x0400u) || !candidate.il_size || candidate.calling_convention ||
            count > 16)
            throw StorageError{5, "unsupported private reflected signature"};
        // Only context-owned vectors are allowed through this dispatch. The
        // return boundary checks provenance after executing the managed body.
        if (!count) {
            for (const auto& form : LinkedArrayEmpty::forms)
                if (shape.end({0, 0, 0x1d, form.tag()})) return {{form.vector}, {}, false};
        }
        if (!integer_method(shape, false, static_cast<uint8_t>(count)))
            throw StorageError{5, "unsupported private reflected signature"};
        return {{Kind::I32}, std::vector<Type>(count, Type{Kind::I32}), false};
    }

    StaticState& state(uint32_t assembly) { return images_.at(assembly).state; }
    // A transitive dependency can initialize before any reflection handle
    // has been requested for it. The slot follows the same collection rules.
    StaticState* peer_state(const AssemblyContexts& contexts, uint32_t assembly, const Image& image) {
        const auto peer = contexts.private_peer(assembly, image);
        return peer ? &images_[peer].state : nullptr;
    }
    std::shared_ptr<PrivateReferences> references(uint32_t assembly) const {
        return images_.at(assembly).references;
    }

    // Reuse the array statics of a live peer from this exact loader.
    // Slots are keyed by non-reused assembly handles and swept together
    // on collection. No borrowed Image* outlives that context's registry.
    void attach_arrays(StaticState& state, const AssemblyContexts& contexts,
                       const std::vector<const Image*>& scope, const std::shared_ptr<ArrayStatics>& framework) {
        if (state.arrays) return;
        for (const auto& item : images_) {
            const auto& arrays = item.second.state.arrays;
            if (!arrays) continue;
            const auto* peer = contexts.private_image(item.first);
            if (peer && std::find(scope.begin(), scope.end(), peer) != scope.end()) {
                state.arrays = arrays;
                return;
            }
        }
        state.arrays = std::make_shared<ArrayStatics>(framework);
    }

    bool empty() const { return handles_.empty(); }

    void sweep(const AssemblyContexts& contexts) {
        for (auto it = images_.begin(); it != images_.end();) {
            if (contexts.private_image(it->first)) {
                ++it;
                continue;
            }
            for (const auto& pair : it->second.ids) handles_.erase(pair.second);
            for (const auto& pair : it->second.closed_types) handles_.erase(pair.second);
            it = images_.erase(it);
        }
    }

private:
    struct Slot {
        std::unique_ptr<Module> module;
        Plan metadata;
        LinkedTypeQuery::Runtime type_runtime;
        image_query::Lookup lookup;
        member_query::Lookup members;
        std::unique_ptr<metadata::AssemblyCatalog> definitions;
        std::optional<std::map<uint32_t, std::vector<uint32_t>>> interface_rows;
        std::map<uint32_t, uint32_t> related_types;
        std::shared_ptr<PrivateReferences> references;
        bool private_references = false;
        // (0, token) for definitions, (element, rank) for arrays and
        // (closed owner, MethodDef) for members. No rank can be a MethodDef.
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> ids;
        // A TypeSpec is relative to its source and substitution environment.
        // Intern by the resolved head and ordered arguments in the head's slot.
        std::map<std::vector<uint32_t>, uint32_t> closed_types;
        std::unique_ptr<metadata::MethodSignatureReader> signatures;
        std::map<uint32_t, std::vector<uint32_t>> method_variables;
        std::set<uint32_t> constrained;
        StaticState state;
    };

    struct InterfaceWalk {
        std::set<uint32_t> path, done;
        std::vector<uint32_t> ids;
        uint32_t remaining = 65536;
        bool loading = false;
    };

    // Dispatch uses a sorted local closure which intentionally omits TypeRef
    // edges. Reflection needs InterfaceImpl order and the requesting module
    // for every edge. Store raw tokens, never a caller-relative RID.
    static void index_interfaces(Slot& slot) {
        const auto& rows = slot.module->tables;
        if (rows.count(9) > 262144) throw StorageError{7, "private interface row limit"};
        std::map<uint32_t, std::vector<uint32_t>> index;
        for (uint32_t row = 1; row <= rows.count(9); ++row) {
            const auto coded = rows.get(9, row, 1);
            const auto tag = coded & 3u;
            if (tag == 3 || !(coded >> 2)) throw StorageError{3, "invalid private interface token"};
            constexpr uint32_t tags[] = {0x02000000u, 0x01000000u, 0x1b000000u};
            index[0x02000000u | rows.get(9, row, 0)].push_back(tags[tag] | (coded >> 2));
        }
        slot.interface_rows.emplace(std::move(index));
    }

    bool visible(uint32_t id) const {
        if (!type(id)) return true;  // Only built-in scalars and their arrays.
        const auto& item = definition(id);
        if (item.element) return visible(item.element);
        const auto& slot = images_.at(item.assembly);
        if (!properties::visible(slot.metadata, item.token)) return false;
        if (item.generic)
            for (const auto arg : slot.type_runtime.projections.at(id).arguments)
                if (!visible(arg)) return false;
        return true;
    }

    static void append_rank(std::u16string& text, uint32_t rank) {
        text += u'[';
        if (rank == 1) text += u'*';
        if (rank > 1) text.append(rank - 1, u',');
        text += u']';
    }

    // RuntimeTypeHandle_ConstructName receives an unqualified name (0) or
    // namespace and declaring types (1). The latter never adds assembly names.
    void append_display_name(std::u16string& text, uint32_t id, bool full, StringPool& strings, uint32_t depth) {
        if (depth >= 16) throw StorageError{7, "private display name depth"};
        if (!type(id)) {
            const auto* array = array_identity(id);
            const auto* part = array;
            if (!part)
                for (const auto& scalar : array_identities)
                    if (static_cast<uint32_t>(scalar.element_kind) == id) part = &scalar;
            if (!part) throw StorageError{5, "unsupported private display type"};
            auto name = part->name.substr(0, part->name.size() - 2);
            if (!full) name.remove_prefix(name.rfind('.') + 1);
            text.append(name.begin(), name.end());
            if (array) append_rank(text, variable_rank(id));
        } else {
            const auto item = definition(id);
            if (item.token >> 24 == 42) {
                const auto& t = images_.at(item.assembly).module->tables;
                const auto name = domain_metadata_string(strings, t.string(t.get(42, item.token & 0xffffffu, 3)));
                text += strings.text(name);
            } else if (item.element) {
                append_display_name(text, item.element, full, strings, depth + 1);
                append_rank(text, item.rank);
            } else {
                auto& slot = images_.at(item.assembly);
                const auto which = full ? properties::Id::FullName : properties::Id::Name;
                const auto base = slot.lookup.local_name(slot.metadata, strings, item.token, which);
                text += strings.text(base);
                if (item.generic && full) {
                    text += u'[';
                    const auto& args = slot.type_runtime.projections.at(id).arguments;
                    for (size_t i = 0; i < args.size(); ++i) {
                        if (i) text += u',';
                        append_display_name(text, args[i], true, strings, depth + 1);
                    }
                    text += u']';
                }
            }
        }
        if (text.size() > 2048) throw StorageError{7, "private display name length"};
    }

    void append_qualified(std::u16string& text, uint32_t id, StringPool& strings) {
        if (type(id)) {
            const auto& slot = images_.at(definition(id).assembly);
            const auto full = name(id, properties::Id::FullName, strings);
            text += strings.text(full);
            text += u", ";
            text += strings.text(assembly_display_name(*slot.metadata.image, strings));
        } else {
            const auto* array = array_identity(id);
            const auto* part = array;
            if (!part) {
                for (const auto& candidate : array_identities)
                    if (static_cast<uint32_t>(candidate.element_kind) == id) part = &candidate;
            }
            if (!part) throw StorageError{5, "unsupported private generic scalar"};
            const auto scalar = part->name.substr(0, part->name.size() - 2);
            text.append(scalar.begin(), scalar.end());
            if (array) append_rank(text, variable_rank(id));
            text += u", ";
            const auto core = linked_core_identity.substr(0, linked_core_identity.find(", Flags="));
            text.append(core.begin(), core.end());
        }
        if (text.size() > 1048576) throw StorageError{7, "private generic name limit"};
    }

    // Do not silently accept a type requiring constraint validation across
    // modules. The signature reader also verifies GenericParam ordinals.
    static void index_parameters(Slot& slot) {
        const auto& rows = slot.module->tables;
        auto reader = std::make_unique<metadata::MethodSignatureReader>(slot.module->pe, rows);
        std::map<uint32_t, std::vector<uint32_t>> variables;
        for (uint32_t row = 1; row <= rows.count(42); ++row) {
            const auto owner = rows.get(42, row, 2);
            if (owner & 1u) {
                auto& list = variables[0x06000000u | (owner >> 1)];
                if (rows.get(42, row, 0) != list.size()) throw StorageError{3, "invalid method parameter order"};
                list.push_back(0x2a000000u | row);
            }
            if (rows.get(42, row, 1) & ~3u) slot.constrained.insert(owner);
        }
        for (uint32_t row = 1; row <= rows.count(44); ++row)
            slot.constrained.insert(rows.get(42, rows.get(44, row, 0), 2));
        slot.method_variables = std::move(variables);
        slot.signatures = std::move(reader);
    }

    uint32_t method_variable(const Slot& slot, uint32_t owner, uint32_t method, uint32_t index) {
        const auto type = definition(owner);
        if (slot.module->owners.at(method) != type.token || !slot.method_variables.count(method) ||
            index >= slot.method_variables.at(method).size())
            throw StorageError{3, "invalid method parameter owner"};
        Definition variable{type.assembly, slot.method_variables.at(method)[index]};
        variable.declaring = owner;
        return intern(variable, next_type_);
    }

    uint32_t construct(uint32_t head, std::vector<uint32_t> args) {
        auto item = definition(head);
        auto& slot = images_.at(item.assembly);
        if (!slot.signatures) index_parameters(slot);
        if (!slot.metadata.classes.at(item.token).generic || slot.signatures->type_arity(item.token) != args.size())
            throw StorageError{6, "System.TypeLoadException"};
        if (slot.constrained.count((item.token & 0xffffffu) << 1))
            throw StorageError{5, "constrained private generic definition"};
        std::vector<uint32_t> key{head};
        key.insert(key.end(), args.begin(), args.end());
        const auto found = slot.closed_types.find(key);
        if (found != slot.closed_types.end()) return found->second;
        item.generic = head;
        for (const auto arg : args) {
            if (type(arg)) {
                const auto& child = definition(arg);
                item.depth = std::max(item.depth, child.depth);
                item.nodes += child.nodes;
            } else ++item.nodes;
        }
        if (++item.depth > 64 || item.nodes > 1024)
            throw StorageError{7, "private generic expansion limit"};
        const auto id = publish(item, next_type_);
        slot.type_runtime.projections.emplace(id, ManagedCalls::ReflectedGeneric{
            id, item.token, false, false, std::move(args), item.token});
        slot.closed_types.emplace(std::move(key), id);
        return id;
    }

    bool assignable(AssemblyContexts& contexts, uint32_t source, uint32_t target, StringPool& strings,
                    uint32_t depth) {
        if (depth >= 64) throw StorageError{7, "private parameter hierarchy limit"};
        if (source == target || target == static_cast<uint32_t>(Kind::Object)) return true;
        if (!type(source) || !type(target)) return false;
        const auto from = definition(source), to = definition(target);
        if (from.token >> 24 == 42 || to.token >> 24 == 42) return false;
        if (from.element || to.element) {
            if (!from.element || !to.element || from.rank != to.rank) return false;
            const auto element = definition(from.element);
            if (element.token >> 24 == 42 ||
                (!element.element && images_.at(element.assembly).metadata.classes.at(element.token).value_type))
                return false;
            return assignable(contexts, from.element, to.element, strings, depth + 1);
        }
        if (images_.at(to.assembly).metadata.classes.at(to.token).is_interface) {
            InterfaceWalk walk;
            interfaces(contexts, source, strings, walk);
            return std::find(walk.ids.begin(), walk.ids.end(), target) != walk.ids.end();
        }
        const auto& cls = images_.at(from.assembly).metadata.classes.at(from.token);
        if (!cls.base || cls.extends_object || cls.value_type) return false;
        const auto base = related_type(contexts, from.assembly, cls.base, strings, false, source);
        return assignable(contexts, base, target, strings, depth + 1);
    }

    uint32_t project(AssemblyContexts& contexts, uint32_t assembly, const metadata::TypeNode& node,
                     const std::vector<uint32_t>& variables, StringPool& strings,
                     uint32_t method = 0, uint32_t declaring = 0) {
        using E = metadata::ElementType;
        if (node.kind == E::MethodVar && method && declaring)
            return method_variable(images_.at(assembly), declaring, method, node.variable);
        if (node.kind == E::Var) {
            if (node.variable >= variables.size()) throw StorageError{5, "open private type argument"};
            return variables[node.variable];
        }
        if (node.kind == E::SzArray || node.kind == E::Array) {
            const auto element = project(contexts, assembly, node.children.at(0), variables, strings, method, declaring);
            const auto rank = node.kind == E::SzArray ? 0u : node.rank;
            if (rank > 32) throw StorageError{6, "System.TypeLoadException"};
            if (type(element)) return make_array(element, rank);
            for (const auto& part : array_identities)
                if (element == static_cast<uint32_t>(part.element_kind))
                    return rank ? matrix_id(part.element, rank) : array_vector_id(part);
            throw StorageError{5, "unsupported private generic scalar array"};
        }
        if (node.kind == E::Class || node.kind == E::ValueType || node.kind == E::GenericInst) {
            const bool closed = node.kind == E::GenericInst;
            const auto& name = closed ? node.children.at(0) : node;
            const auto head = related_type(contexts, assembly, name.type_token, strings, false);
            const auto& item = definition(head);
            auto& slot = images_.at(item.assembly);
            const auto& cls = slot.metadata.classes.at(item.token);
            if (cls.generic != closed || cls.value_type != (name.kind == E::ValueType))
                throw StorageError{5, "unsupported private type argument kind"};
            if (slot.lookup.byref_like(slot.metadata, item.token)) throw StorageError{6, "System.TypeLoadException"};
            if (!closed) return head;
            if (node.children.size() > 65) throw StorageError{7, "private generic argument limit"};
            std::vector<uint32_t> args;
            for (size_t i = 1; i < node.children.size(); ++i)
                args.push_back(project(contexts, assembly, node.children[i], variables, strings));
            return construct(head, std::move(args));
        }
        for (const auto& part : array_identities)
            if (part.element == static_cast<uint8_t>(node.kind)) return static_cast<uint32_t>(part.element_kind);
        throw StorageError{5, "unsupported private TypeSpec argument"};
    }

    // Assembly.GetType binds private dependencies even when nobody requests
    // the constructed RuntimeType. Follow the declaration of the head, and
    // resolve every named argument in the original signature's module.
    uint32_t load_spec(AssemblyContexts& contexts, uint32_t assembly, const metadata::TypeNode& node,
                       StringPool& strings) {
        using E = metadata::ElementType;
        if (node.kind == E::Class || node.kind == E::ValueType)
            return related_type(contexts, assembly, node.type_token, strings, true);
        uint32_t head = 0;
        for (size_t i = 0; i < node.children.size(); ++i) {
            const auto id = load_spec(contexts, assembly, node.children[i], strings);
            if (!i && node.kind == E::GenericInst) head = id;
        }
        return head;
    }

    uint32_t resolve_spec(AssemblyContexts& contexts, uint32_t assembly, uint32_t token,
                          StringPool& strings, uint32_t owner, bool loading = false) {
        auto& slot = images_.at(assembly);
        const auto& module = *slot.module;
        const auto rid = token & 0xffffffu;
        if (!rid || rid > module.tables.count(27)) throw StorageError{6, "System.ArgumentOutOfRangeException"};
        const std::vector<uint32_t> none;
        const auto& vars = owner && definition(owner).generic
            ? slot.type_runtime.projections.at(owner).arguments : none;
        auto arity = static_cast<uint32_t>(vars.size());
        if (owner && !arity && slot.metadata.classes.at(definition(owner).token).generic) {
            if (!slot.signatures) index_parameters(slot);
            arity = slot.signatures->type_arity(definition(owner).token);
        }
        const auto spec = metadata::read_type_spec(module.pe, module.tables, token, {arity, 0});
        if (loading) return load_spec(contexts, assembly, spec.type, strings);
        return project(contexts, assembly, spec.type, vars, strings);
    }

    uint32_t related_type(AssemblyContexts& contexts, uint32_t assembly, uint32_t token, StringPool& strings,
                          bool loading, uint32_t owner = 0) {
        if ((token >> 24) == 2) {
            if (token == image_query::local_module || !images_.at(assembly).metadata.classes.count(token))
                throw StorageError{3, "invalid private relationship TypeDef"};
            return intern(assembly, token, next_type_);
        }
        if ((token >> 24) == 27) {
            const auto id = resolve_spec(contexts, assembly, token, strings, owner, loading);
            if (loading && !id) return 0;
            if (!type(id) || definition(id).element) throw StorageError{6, "System.TypeLoadException"};
            return id;
        }
        if ((token >> 24) != 1) throw StorageError{5, "unsupported private interface hierarchy"};
        // Both modules belong to the same loader generation. Cache positive
        // bindings only, so a missing stream can be supplied before retry.
        auto& resolved = images_.at(assembly).related_types;
        const auto found = resolved.find(token);
        if (found != resolved.end()) return found->second;
        if (resolved.size() >= 65536) throw StorageError{7, "private relationship limit"};
        const auto id = static_cast<uint32_t>(resolve_reference(contexts, assembly, token, strings, loading).bits);
        if (id) resolved.emplace(token, id);
        return id;
    }

    void interfaces(AssemblyContexts& contexts, uint32_t id, StringPool& strings, InterfaceWalk& walk,
                    bool contract = false) {
        if (walk.path.size() >= 64 || !walk.remaining) throw StorageError{7, "private interface traversal limit"};
        --walk.remaining;
        const auto item = definition(id);
        auto& slot = images_.at(item.assembly);
        const auto& cls = slot.metadata.classes.at(item.token);
        if ((!walk.path.empty() && cls.is_interface != contract) || walk.path.count(id))
            throw StorageError{6, "System.TypeLoadException"};
        if (walk.done.count(id)) return;
        walk.path.insert(id);
        if (contract && !walk.loading) walk.ids.push_back(id);
        if (cls.base && !cls.extends_object && !cls.value_type) {
            if (const auto parent = related_type(contexts, item.assembly, cls.base, strings, walk.loading, id))
                interfaces(contexts, parent, strings, walk);
        }
        if (!slot.interface_rows) index_interfaces(slot);
        const auto row = slot.interface_rows->find(item.token);
        if (row != slot.interface_rows->end()) {
            for (const auto token : row->second) {
                if (const auto child = related_type(contexts, item.assembly, token, strings, walk.loading, id))
                    interfaces(contexts, child, strings, walk, true);
            }
        }
        walk.path.erase(id);
        walk.done.insert(id);
    }

    Slot& open(const AssemblyContexts& contexts, uint32_t assembly) {
        const auto* source = contexts.private_image(assembly);
        if (!source) throw StorageError{5, "metadata query for foreign image"};
        auto& slot = images_[assembly];
        if (!slot.module) {
            auto module = std::make_unique<Module>(*source);
            for (uint32_t row = 1; row <= module->tables.count(35); ++row) {
                if (!module->tables.blob(module->tables.get(35, row, 5)).size) {
                    slot.private_references = true;
                    break;
                }
            }
            // Slots in one owner share failed requests. The last slot
            // releases them on unload, even if identical bytes are reloaded.
            const auto scope = contexts.private_scope(assembly);
            for (const auto& item : images_) {
                if (!item.second.references) continue;
                const auto* peer = contexts.private_image(item.first);
                if (peer && std::find(scope.begin(), scope.end(), peer) != scope.end()) {
                    slot.references = item.second.references;
                    break;
                }
            }
            if (!slot.references) slot.references = std::make_shared<PrivateReferences>();
            slot.metadata.image = source;
            slot.metadata.classes = std::move(module->classes);
            slot.module = std::move(module);
        }
        return slot;
    }

    Number resolve_reference(AssemblyContexts& contexts, uint32_t assembly, uint32_t token, StringPool& strings,
                             bool loading = false) {
        auto& requester = images_.at(assembly);
        const auto& source = *requester.module;
        const auto rid = token & 0xffffffu;
        if (!rid || rid > source.tables.count(1))
            throw StorageError{6, "System.ArgumentOutOfRangeException"};
        const auto path = metadata::read_reference_path(source.tables, token);
        const auto reference = path.assembly_ref;
        uint32_t target = assembly;
        if (reference) {
            if (loading && source.tables.blob(source.tables.get(35, reference, 5)).size)
                return {Kind::RuntimeType, 0};
            try {
                target = contexts.private_reference(assembly, source.pe, source.tables, reference, strings);
            } catch (const StorageError& error) {
                if (error.status == 6 && std::string_view(error.reason) == "System.IO.FileNotFoundException")
                    requester.references->miss(metadata::read_assembly_ref(source.pe, source.tables, reference));
                throw;
            }
        }
        auto& slot = open(contexts, target);
        if (reference && !requester.references->accepts(source.tables, reference, slot.module->tables,
                metadata::read_assembly_ref(source.pe, source.tables, reference)))
            throw StorageError{6, "System.IO.FileNotFoundException"};
        // The loader has selected an exact generation. Resolve only definitions
        // in that generation. Do not let a catalog rebind the AssemblyRef or
        // accidentally follow a forwarder in the caller's catalog.
        if (!slot.definitions) {
            auto catalog = std::make_unique<metadata::AssemblyCatalog>();
            catalog->add(slot.module->pe, slot.module->tables, slot.metadata.image);
            slot.definitions = std::move(catalog);
        }
        uint32_t definition = 0;
        try {
            definition = 0x02000000u | slot.definitions->resolve_scope(0, 0, path.type).type_rid;
        } catch (const metadata::ParseError& error) {
            if (error.status != 4) throw;
            if (slot.module->tables.count(39)) throw StorageError{5, "private type needs a forwarder"};
            throw StorageError{6, "System.TypeLoadException"};
        }
        if (definition == image_query::local_module || !slot.metadata.classes.count(definition))
            throw StorageError{5, "unsupported private type definition"};
        return {Kind::RuntimeType, intern(target, definition, next_type_)};
    }

    static bool integer_method(Shape& shape, bool instance, uint8_t count) {
        if (!shape.take({static_cast<uint8_t>(instance ? 0x20 : 0), count, 8})) return false;
        for (uint8_t i = 0; i < count; ++i) if (!shape.take({8})) return false;
        return shape.end();
    }

    static bool integer_delegate(const Module& module, uint32_t type, uint8_t count) {
        const auto& rows = module.tables;
        const auto rid = type & 0xffffffu;
        if ((type >> 24) == 0x1b) {
            Shape shape(module, rows.blob(rows.get(27, rid, 0)));
            const auto arity = static_cast<uint8_t>(count + 1);
            if (!shape.take({0x15, 0x12}) || !shape.runtime("Func`" + std::to_string(arity)) ||
                !shape.take({arity})) return false;
            for (uint8_t i = 0; i < arity; ++i) if (!shape.take({8})) return false;
            return shape.end();
        }
        if ((type >> 24) != 2 || !module.classes.at(type).delegate) return false;
        const auto end = rid == rows.count(2) ? rows.count(6) + 1 : rows.get(2, rid + 1, 5);
        for (auto index = rows.get(2, rid, 5); index < end; ++index) {
            if (module.image.methods.at(index - 1).name != "Invoke") continue;
            Shape shape(module, rows.blob(rows.get(6, index, 4)));
            return integer_method(shape, true, count);
        }
        return false;
    }

    uint32_t make_array(uint32_t element, uint32_t rank) {
        const auto& item = definition(element);
        if (rank > 32) throw StorageError{6, "System.TypeLoadException"};
        if (item.depth >= 64) throw StorageError{7, "type array nesting limit"};
        if (!item.element) {
            auto& slot = images_.at(item.assembly);
            if (slot.lookup.byref_like(slot.metadata, item.token)) throw StorageError{6, "System.TypeLoadException"};
            if (!item.generic && slot.metadata.classes.at(item.token).generic)
                throw StorageError{5, "open private array element"};
        }
        return intern({item.assembly, 0x02000000u, element, rank, item.depth + 1, 0, item.nodes + 1}, next_type_);
    }

    uint32_t intern(uint32_t assembly, uint32_t token, uint32_t& next) {
        return intern({assembly, token}, next);
    }

    uint32_t intern(Definition item, uint32_t& next) {
        auto& ids = images_.at(item.assembly).ids;
        const auto key = item.element ? std::make_pair(item.element, item.rank)
                                      : std::make_pair(item.declaring, item.token);
        const auto found = ids.find(key);
        if (found != ids.end()) return found->second;
        const auto id = publish(item, next);
        ids.emplace(key, id);
        return id;
    }

    uint32_t publish(Definition item, uint32_t& next) {
        if (handles_.size() >= 65536 || !(next & 0xffffffu))
            throw StorageError{7, "private definition limit"};
        const auto id = next++;
        handles_.emplace(id, item);
        return id;
    }

    std::map<uint32_t, Slot> images_;
    std::map<uint32_t, Definition> handles_;
    uint32_t next_type_ = 0xf3000001u;
    uint32_t next_method_ = 0xf4000001u;
};

}  // namespace novaclr::vm::typed

#endif
