#ifndef NOVACLR_VM_TYPED_MEMBER_IMPORTS_H
#define NOVACLR_VM_TYPED_MEMBER_IMPORTS_H

#include "vm/typed/member_registry.h"
#include "vm/typed/member_scope.h"

namespace novaclr::vm::typed::member_query {

// These keys live only in one Lookup. They never stand for a MethodDef,
// FieldDef, object slot or CLR handle in the entry image.
inline bool imported_type(uint32_t value) { return (value >> 24) == 0xe8; }
inline bool imported_member(uint32_t value) { return (value >> 24) == 0xe9; }

class MemberImports final {
    struct Scope {
        const Module* image;
        uint32_t type;
        std::vector<uint32_t> arguments;
    };
    struct ImageKeys {
        uint32_t unit = 0;
        bool indexed = false;
        std::map<std::vector<uint32_t>, uint32_t> types;
        std::map<uint32_t, uint32_t> members;
    };
    std::unique_ptr<Module> entry_;
    std::map<const Module*, ImageKeys> modules_;
    std::map<uint32_t, Scope> scopes_;
    std::map<uint32_t, uint32_t> direct_;
    uint32_t member_count_ = 0;

    // A single declaration may be reached both through a TypeRef in the
    // client and a TypeDef in a different module's base-class chain.
    uint32_t intern(const Module& image, uint32_t owner_token, const std::vector<uint32_t>& arguments) {
        auto& keys = modules_[&image];
        if (!keys.unit) keys.unit = 0xea000000u | static_cast<uint32_t>(modules_.size());
        std::vector<uint32_t> key{owner_token};
        key.insert(key.end(), arguments.begin(), arguments.end());
        const auto found = keys.types.find(key);
        if (found != keys.types.end()) return found->second;
        if (scopes_.size() >= 65536 || arguments.size() > 64)
            throw StorageError{7, "reflected import limit"};
        const auto value = 0xe8000001u + static_cast<uint32_t>(scopes_.size());
        scopes_.emplace(value, Scope{&image, owner_token, arguments});
        keys.types.emplace(std::move(key), value);
        return value;
    }

    // Convert only scalar substitutions. A named argument's TypeDef is
    // relative to its input module and cannot be copied into the target.
    static metadata::ElementType scalar_node(uint32_t argument) {
        for (uint32_t tag = 2; tag <= 28; ++tag) {
            if (closed_argument(tag) && member_scalar(tag) == argument)
                return static_cast<metadata::ElementType>(tag);
        }
        throw StorageError{5, "unsupported imported type argument"};
    }

    uint32_t resolve(const Plan& plan, uint32_t owner, uint32_t token, bool inherited) {
        using E = metadata::ElementType;
        if (!plan.dependencies) throw StorageError{5, "no registered member images"};
        if (!imported_type(owner) && !entry_) entry_ = std::make_unique<Module>(*plan.image);
        const auto& source = imported_type(owner) ? *scopes_.at(owner).image : *entry_;
        uint32_t target = token;
        const Module* image = &source;
        std::vector<uint32_t> arguments;
        std::vector<metadata::TypeNode> checks;
        if ((token >> 24) == 27) {
            const auto arity = imported_type(owner) ? scopes_.at(owner).arguments.size() :
                (constructed(owner) ? owner_key(plan, owner).size() - 1 : 0);
            const auto spec = metadata::read_type_spec(source.pe, source.tables, token,
                                                        {static_cast<uint32_t>(arity), 0});
            const auto& parts = spec.type.children;
            if (spec.type.kind != E::GenericInst || parts.size() < 2 || parts.front().kind != E::Class)
                throw StorageError{5, "unsupported imported base signature"};
            if (parts.size() > 65) throw StorageError{7, "reflected import arity"};
            target = parts.front().type_token;
            for (size_t i = 1; i < parts.size(); ++i) {
                auto node = parts[i];
                if (node.kind == E::Var) {
                    node.kind = scalar_node(argument(plan, owner, node.variable));
                    node.variable = 0;
                }
                const auto code = static_cast<uint32_t>(node.kind);
                if (!closed_argument(code) || !node.children.empty())
                    throw StorageError{5, "unsupported imported member substitution"};
                arguments.push_back(member_scalar(code));
                checks.push_back(std::move(node));
            }
        }
        if ((target >> 24) == 1) {
            uint32_t definition = 0;
            image = plan.dependencies->instance_class(source, target, definition);
            if (!image) throw StorageError{5, "unregistered member declaration"};
            target = definition;
        }
        if ((target >> 24) != 2 || &image->image == plan.image)
            throw StorageError{5, "invalid imported member scope"};
        const auto& cls = image->classes.at(target);
        if (cls.generic != !arguments.empty() || cls.delegate ||
            (inherited && (cls.is_interface || cls.value_type || cls.sealed)))
            throw StorageError{3, "invalid imported declaring type"};
        if ((cls.attributes & 7u) != 1u) throw StorageError{5, "nonpublic imported declaring type"};
        if (cls.generic) {
            metadata::TypeNode head{};
            head.kind = E::Class;
            head.type_token = target;
            validate_owner(*image, plan.dependencies.get(), head, checks);
        }
        return intern(*image, target, arguments);
    }

public:
    uint32_t bind(const Plan& plan, uint32_t owner, uint32_t token) try {
        if (owner) return resolve(plan, owner, token, true);
        const auto found = direct_.find(token);
        if (found != direct_.end()) return found->second;
        const auto id = resolve(plan, owner, token, false);
        direct_.emplace(token, id);
        return id;
    } catch (const metadata::ParseError& error) {
        throw StorageError{error.status, error.reason};
    }

    uint32_t named(const Plan& plan, uint32_t owner, uint32_t coded) try {
        if (!(coded >> 2) || (coded & 3u) > 1)
            throw StorageError{5, "unsupported imported class signature"};
        const auto id = ((coded & 3u) ? 0x01000000u : 0x02000000u) | (coded >> 2);
        return imported_type(owner) ? resolve(plan, owner, id, false) : bind(plan, 0, id);
    } catch (const metadata::ParseError& error) {
        throw StorageError{error.status, error.reason};
    }

    // A checked open definition or a base instantiated in another image
    // may have no TypeSpec in the caller. Do not treat its handle as a RID.
    uint32_t reflected_scope(const Plan& plan, const ManagedCalls::ReflectedGeneric& ref) try {
        const auto* image = plan.dependencies->reflected_image(ref.module);
        const auto* module = image ? plan.dependencies->diagnostic_module(*image) : nullptr;
        if (!module || !ref.definition || ref.element || &module->image == plan.image)
            throw StorageError{5, "unsupported reflected member declaration"};
        const auto& cls = module->classes.at(ref.metadata_owner);
        if (!cls.generic || cls.enclosing || (!cls.extends_object && ref.arguments.empty()) ||
            cls.value_type || cls.is_interface || cls.delegate || (cls.attributes & 7u) != 1u)
            throw StorageError{5, "unsupported reflected generic declaration"};
        if (ref.arguments.size() > 64) throw StorageError{7, "reflected import arity"};
        if (!ref.arguments.empty()) {
            std::vector<metadata::TypeNode> arguments;
            for (const auto item : ref.arguments) {
                metadata::TypeNode node{};
                node.kind = scalar_node(item);
                arguments.push_back(std::move(node));
            }
            metadata::TypeNode head{};
            head.kind = metadata::ElementType::Class;
            head.type_token = ref.metadata_owner;
            validate_owner(*module, plan.dependencies.get(), head, arguments);
        }
        return intern(*module, ref.metadata_owner, ref.arguments);
    } catch (const metadata::ParseError& error) {
        throw StorageError{error.status, error.reason};
    }

    uint32_t reflected_owner(const Plan& plan, uint32_t id) const try {
        const auto& scope = scopes_.at(id);
        if (!scope.image->classes.at(scope.type).generic) return id;
        if (!plan.dependencies || !plan.image) throw StorageError{5, "missing reflected member registry"};
        return plan.dependencies->reflected_member_owner(*plan.image, *scope.image, scope.type, scope.arguments);
    } catch (const metadata::ParseError& error) {
        throw StorageError{error.status, error.reason};
    }

    uint32_t argument(const Plan& plan, uint32_t owner, uint32_t offset) const {
        if (!imported_type(owner)) return member_argument(plan, owner, offset);
        const auto& arguments = scopes_.at(owner).arguments;
        if (offset >= arguments.size()) throw StorageError{3, "invalid imported declaring variable"};
        return arguments[offset];
    }

    const Module& image(uint32_t id) const { return *scopes_.at(id).image; }
    uint32_t token(uint32_t id) const { return scopes_.at(id).type; }
    size_t arity(uint32_t id) const { return imported_type(id) ? scopes_.at(id).arguments.size() : 0u; }
    uint32_t unit(uint32_t id) const { return modules_.at(&image(id)).unit; }
    uint32_t definition(uint32_t id) { return intern(image(id), token(id), {}); }
    uint32_t owner(const Module* module, uint32_t raw) { return module ? intern(*module, raw, {}) : raw; }

    bool begin(const Module& module) {
        auto& item = modules_.at(&module);
        if (item.indexed) return false;
        item.indexed = true;
        return true;
    }

    uint32_t member(const Module* module, uint32_t raw) {
        if (!module) return raw;
        auto& members = modules_.at(module).members;
        const auto found = members.find(raw);
        if (found != members.end()) return found->second;
        if (member_count_ >= 0xffffffu) throw StorageError{7, "reflected member limit"};
        const auto id = 0xe9000000u | ++member_count_;
        members.emplace(raw, id);
        return id;
    }
};

}  // namespace novaclr::vm::typed::member_query
#endif
