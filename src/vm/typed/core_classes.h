#ifndef NOVACLR_VM_TYPED_CORE_CLASSES_H
#define NOVACLR_VM_TYPED_CORE_CLASSES_H

#include "vm/managed_calls.h"
#include "vm/typed/exception_extra.h"
#include "vm/typed/image_lookup.h"
#include "vm/typed/io_record.h"
#include "vm/typed/linked_type_query.h"

namespace novaclr::vm::typed {

// A VM projection can own a CoreLib object without having a local TypeRef to
// its concrete class. Resolve it in the registry, then use the defining PE for
// every name, relationship and token. Never index the caller with a foreign RID.
class CoreClasses final {
    using Id = properties::Id;
    using StreamClass = io_record::StreamClass;

public:
    static bool projected(uint32_t id) { return (id >> 24) == 0xf5; }

    uint32_t sentinel(const Plan& caller, bool missing) {
        if (!caller.dependencies) throw StorageError{5, "singleton class requires registered CoreLib"};
        try {
            auto& registry = *caller.dependencies;
            ensure_scope(registry);
            uint32_t token;
            const auto& module = registry.core_definition(missing ? "System.Reflection.Missing" : "System.DBNull",
                                                           token);
            if (scope_->metadata.image != &module.image || module.classes.at(token).base != scope_->object)
                throw StorageError{4, "invalid CoreLib singleton class"};
            include(module, token, 0);
            return project(token);
        } catch (const metadata::ParseError& error) {
            throw StorageError{error.status, error.reason};
        }
    }

    uint32_t stream(const Plan& caller, StreamClass kind) {
        if (!caller.dependencies) throw StorageError{5, "stream class requires registered CoreLib"};
        auto& registry = *caller.dependencies;
        try {
            ensure_scope(registry);
            const auto found = scope_->streams.find(kind);
            if (found != scope_->streams.end()) return found->second;
            uint32_t token;
            const auto& module = registry.core_definition(class_name(kind), token);
            if (scope_->metadata.image != &module.image)
                throw StorageError{4, "CoreLib projection changed module"};
            include(module, token, 0);
            if (kind != StreamClass::Stream) {
                const auto base = kind == StreamClass::Resource ? StreamClass::Unmanaged : StreamClass::Stream;
                if (project(module.classes.at(token).base) != stream(caller, base))
                    throw StorageError{5, "incompatible CoreLib stream hierarchy"};
            }
            const auto id = project(token);
            scope_->streams.emplace(kind, id);
            return id;
        } catch (const metadata::ParseError& error) {
            throw StorageError{error.status, error.reason};
        }
    }

    uint32_t runtime_class(const Plan& caller, std::string_view name) {
        if (!caller.dependencies) throw StorageError{5, "CoreLib type projection requires registered CoreLib"};
        try {
            auto& registry = *caller.dependencies;
            ensure_scope(registry);
            const auto found = scope_->named.find(name);
            if (found != scope_->named.end()) return found->second;
            uint32_t token = 0;
            const auto& module = registry.core_definition(name, token);
            if (scope_->metadata.image != &module.image)
                throw StorageError{4, "CoreLib projection changed module"};
            include(module, token, 0);
            const auto id = project(token);
            scope_->named.emplace(std::string(name), id);
            return id;
        } catch (const metadata::ParseError& error) {
            throw StorageError{error.status, error.reason};
        }
    }

    uint32_t checked(uint32_t id) const {
        const auto token = 0x02000000u | (id & 0xffffffu);
        if (!projected(id) || !scope_ || !scope_->metadata.classes.count(token))
            throw StorageError{3, "invalid CoreLib type handle"};
        return token;
    }

    LinkedTypeQuery::Result type_namespace(const LinkedTypeQuery& query, uint32_t id,
                                           const interp::Options& options, LinkedTypeQuery::Trace* trace) {
        const auto token = checked(id);
        if (scope_->metadata.image != &query.image()) throw StorageError{4, "inconsistent namespace CoreLib"};
        return query.execute(scope_->metadata, scope_->namespace_runtime, token, options, trace);
    }

    RuntimeTypeDefinition type_definition(uint32_t id, const Image& entry, AssemblyContexts& contexts) {
        const auto token = checked(id);
        const auto& image = *scope_->metadata.image;
        return {contexts.register_image(image, entry), token, scope_->lookup.rows(image), scope_->metadata.classes};
    }

    Number image_query(const Call& call, uint32_t id, const Image& entry, AssemblyContexts& contexts,
                       StringPool& strings, GuidValues& guids) {
        const auto token = checked(id);
        if (call.id == static_cast<uint32_t>(image_query::Op::QualifiedName))
            return scope_->lookup.invoke(call, token, 0, 0, 0, scope_->metadata, strings, guids);
        return {Kind::AssemblyContext, contexts.register_image(*scope_->metadata.image, entry)};
    }

    Number property(uint32_t id, Id op, StringPool& strings) {
        const auto token = checked(id);
        const auto& type = scope_->metadata.classes.at(token);
        switch (op) {
        case Id::Name: case Id::FullName: case Id::Namespace:
            return {Kind::String, scope_->lookup.local_name(scope_->metadata, strings, token, op)};
        case Id::IsVisible: return {Kind::I32, properties::visible(scope_->metadata, token)};
        case Id::TypeAttributes: return {Kind::I32, type.attributes};
        case Id::IsByRefLike: return {Kind::I32, scope_->lookup.byref_like(scope_->metadata, token)};
        case Id::MetadataToken: return {Kind::I32, token};
        case Id::BaseType: return {Kind::RuntimeType, project(type.base)};
        case Id::DeclaringType: case Id::ReflectedType:
            return type.enclosing ? Number{Kind::RuntimeType, project(type.enclosing)} : Number{Kind::Null, 0};
        case Id::IsCollectible: return {Kind::I32, 0};
        default:
            const auto flag = properties::local_flag(op, type, false);
            if (flag < 0) throw StorageError{5, "unprojected CoreLib class property"};
            return {Kind::I32, static_cast<uint32_t>(flag)};
        }
    }

    int relation(const Plan& caller, Id op, uint32_t left, uint32_t right) const {
        if (!projected(left) && !projected(right)) return properties::relation(caller, op, left, right);
        // Primitive handles are common to both views. A caller TypeDef must
        // never alias the CoreLib row with the same token.
        const auto first = properties::identity(caller, left), second = properties::identity(caller, right);
        if ((projected(first) && (projected(second) || projected_kind_id(second))) ||
            (projected(second) && projected_kind_id(first))) {
            const auto a = projected(first) ? checked(first) : first;
            const auto b = projected(second) ? checked(second) : second;
            return properties::relation(scope_->metadata, op, a, b);
        }
        if (op == Id::Equals || op == Id::Equivalent) return 0;
        auto target = first, source = second;
        if (op == Id::AssignableTo || op == Id::Subclass) std::swap(source, target);
        if (!source || !target) return 0;
        if (projected(target)) {
            if (array_identity(source) || struct_array_element(caller, source) ||
                closed_identity(source) || local_vector_element(source) ||
                reference_matrix_rank(source) || registered_type(source) ||
                !framework_exception_qualified(source).empty()) return 0;
            auto root = source;
            for (unsigned depth = 0; (root >> 24) == 2 && depth < 64; ++depth) {
                const auto it = caller.classes.find(root);
                if (it == caller.classes.end()) break;
                if (it->second.extends_object || it->second.value_type ||
                    it->second.is_interface || it->second.delegate) return 0;
                if ((it->second.base >> 24) != 2) break;
                root = it->second.base;
            }
            return -1;
        }
        return properties::relation(caller, op, left, right);
    }

private:
    void ensure_scope(ManagedCalls& registry) {
        if (scope_) return;
        auto scope = std::make_unique<Scope>();
        const auto& module = registry.core_definition("System.Object", scope->object);
        scope->metadata.image = &module.image;
        scope_ = std::move(scope);
    }

    static std::string_view class_name(StreamClass kind) {
        switch (kind) {
        case StreamClass::Stream: return "System.IO.Stream";
        case StreamClass::Memory: return "System.IO.MemoryStream";
        case StreamClass::Unmanaged: return "System.IO.UnmanagedMemoryStream";
        case StreamClass::Resource: return "System.Reflection.RuntimeAssembly+ManifestResourceStream";
        case StreamClass::Null: return "System.IO.Stream+NullStream";
        case StreamClass::Synchronized: return "System.IO.Stream+SyncStream";
        }
        throw StorageError{3, "invalid stream class"};
    }

    void include(const Module& module, uint32_t token, unsigned depth) {
        if (scope_->metadata.classes.count(token)) return;
        if (depth >= 64) throw StorageError{7, "CoreLib class nesting limit"};
        const auto found = module.classes.find(token);
        if (found == module.classes.end() || found->second.generic || found->second.is_interface ||
            found->second.value_type || (!found->second.base && token != scope_->object))
            throw StorageError{5, "unsupported CoreLib class hierarchy"};
        const auto& type = found->second;
        if (type.base) include(module, type.base, depth + 1);
        if (type.enclosing) include(module, type.enclosing, depth + 1);
        scope_->metadata.classes.emplace(token, type);
    }

    uint32_t project(uint32_t token) const {
        return token == scope_->object ? static_cast<uint32_t>(Kind::Object) : 0xf5000000u | (token & 0xffffffu);
    }

    struct Scope {
        uint32_t object = 0;
        std::map<StreamClass, uint32_t> streams;
        std::map<std::string, uint32_t, std::less<>> named;
        Plan metadata;
        LinkedTypeQuery::Runtime namespace_runtime;
        image_query::Lookup lookup;
    };
    std::unique_ptr<Scope> scope_;
};

}  // namespace novaclr::vm::typed

#endif
