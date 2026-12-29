#ifndef NOVACLR_VM_TYPED_CLAIMS_H
#define NOVACLR_VM_TYPED_CLAIMS_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <array>
#include <deque>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace novaclr::vm::typed::claims {

// These tokens identify invocation-local records, never an operating-system
// identity. No ambient principal, authentication or permission lookup exists.
inline constexpr Type claim{Kind::ClaimsReference, 1};
inline constexpr Type identity{Kind::ClaimsReference, 2};
inline constexpr Type principal{Kind::ClaimsReference, 3};
inline constexpr Type generic_identity{Kind::ClaimsReference, 4};
inline constexpr Type generic_principal{Kind::ClaimsReference, 5};
inline constexpr Type identity_interface{Kind::ClaimsReference, 6};
inline constexpr Type principal_interface{Kind::ClaimsReference, 7};
inline constexpr Type claim_view{Kind::ClaimsReference, 8};
inline constexpr Type identity_view{Kind::ClaimsReference, 9};
inline constexpr Type comparison{Kind::I32, 1}; // signature marker only
inline constexpr Type text{Kind::String};
inline constexpr Type flag{Kind::I32};
inline constexpr Type strings{Kind::StringArray};

inline bool valid(Type t) {
    return t.kind == Kind::ClaimsReference && t.token >= claim.token && t.token <= identity_view.token;
}

inline bool assignable(Type expected, Type actual) {
    if (!valid(expected)) return false;
    if (actual.kind == Kind::Null || actual == expected) return true;
    if (expected == identity_interface) return actual == identity || actual == generic_identity;
    if (expected == principal_interface) return actual == principal || actual == generic_principal;
    return (expected == identity && actual == generic_identity) ||
           (expected == principal && actual == generic_principal);
}

inline Type type(const Module& module, uint32_t row) {
    constexpr auto assembly = "System.Security.Claims, Version=10.0.0.0, Culture=neutral, "
                              "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    constexpr auto ns = "System.Security.Claims";
    constexpr auto security = "System.Security.Principal";
    if (assembly_type_ref(module, row, "Claim", ns, assembly)) return claim;
    if (assembly_type_ref(module, row, "ClaimsIdentity", ns, assembly)) return identity;
    if (assembly_type_ref(module, row, "ClaimsPrincipal", ns, assembly)) return principal;
    if (assembly_type_ref(module, row, "GenericIdentity", security, assembly)) return generic_identity;
    if (assembly_type_ref(module, row, "GenericPrincipal", security, assembly)) return generic_principal;
    if (runtime_type(module, row, "IIdentity", security)) return identity_interface;
    if (runtime_type(module, row, "IPrincipal", security)) return principal_interface;
    return {};
}

inline bool match(Shape& shape, Type item) {
    if (item.kind == Kind::Void) return shape.take({1});
    if (item == text) return shape.take({0x0e});
    if (item == flag) return shape.take({2});
    if (item == comparison) return shape.take({0x11}) && shape.runtime("StringComparison");
    if (item == claim_view || item == identity_view) {
        return shape.take({0x15, 0x12}) && shape.runtime("IEnumerable`1", "System.Collections.Generic") &&
               shape.take({1}) && match(shape, item == claim_view ? claim : identity);
    }
    if (item == strings) return shape.take({0x1d, 0x0e});
    uint32_t token = 0;
    return shape.take({0x12}) && shape.type_ref(token) &&
           type(shape.module(), token & 0xffffff) == item;
}

enum class Op : uint32_t {
    Create, Clone, Issuer, OriginalIssuer, Subject, TypeName, Value, ValueType, Describe,
    Name, AuthenticationType, Authenticated, NameClaimType, RoleClaimType, Label, SetLabel,
    Actor, SetActor, AddClaim, RemoveClaim, TryRemoveClaim, FindFirst, HasClaim,
    AddIdentity, Identity, IsInRole, Claims, Identities, FindAll, AddClaims, AddIdentities
};

inline bool bind(const BindingRequest& request, Call& call) {
    if ((request.parent & 7) != 1 || request.instantiated || request.method_arity ||
        request.int_comparer || request.forwarding_exception) return false;
    const auto owner = type(request.module, request.parent >> 3);
    if (!valid(owner)) return false;
    const auto name = request.name;
    const auto member = [&](Op op, Type result, std::initializer_list<Type> args = {}) {
        auto shape = request.shape;
        if (!shape.take({0x20, static_cast<uint8_t>(args.size())}) || !match(shape, result)) return false;
        for (const auto arg : args) {
            if (!match(shape, arg)) return false;
        }
        if (!shape.end()) return false;
        call = {{result, args, true}, owner, request.token, Builtin::Claims, static_cast<uint32_t>(op)};
        if (args.size() == 6 && call.signature.parameters.back() == comparison)
            call.signature.parameters.back() = flag;
        return true;
    };
    if (owner == claim) {
        if (name == ".ctor") {
            return member(Op::Create, {}, {text, text}) ||
                   member(Op::Create, {}, {text, text, text}) ||
                   member(Op::Create, {}, {text, text, text, text}) ||
                   member(Op::Create, {}, {text, text, text, text, text}) ||
                   member(Op::Create, {}, {text, text, text, text, text, identity});
        }
        if (name == "Clone") return member(Op::Clone, claim) || member(Op::Clone, claim, {identity});
        if (name == "get_Type") return member(Op::TypeName, text);
        if (name == "get_Value") return member(Op::Value, text);
        if (name == "get_ValueType") return member(Op::ValueType, text);
        if (name == "get_Issuer") return member(Op::Issuer, text);
        if (name == "get_OriginalIssuer") return member(Op::OriginalIssuer, text);
        if (name == "get_Subject") return member(Op::Subject, identity);
        if (name == "ToString") return member(Op::Describe, text);
        return false;
    }
    if (owner == identity || owner == generic_identity || owner == identity_interface) {
        if (name == "get_Name") return member(Op::Name, text);
        if (name == "get_AuthenticationType") return member(Op::AuthenticationType, text);
        if (name == "get_IsAuthenticated") return member(Op::Authenticated, flag);
        if (owner == identity_interface) return false;
        if (name == "Clone") return member(Op::Clone, identity);
        if (name == "get_Claims") return member(Op::Claims, claim_view);
        if (owner == generic_identity) {
            return name == ".ctor" &&
                (member(Op::Create, {}, {text}) || member(Op::Create, {}, {text, text}));
        }
        if (name == ".ctor") {
            return member(Op::Create, {}) || member(Op::Create, {}, {text}) ||
                   member(Op::Create, {}, {text, text, text}) || member(Op::Create, {}, {identity_interface}) ||
                   member(Op::Create, {}, {claim_view}) || member(Op::Create, {}, {claim_view, text}) ||
                   member(Op::Create, {}, {identity_interface, claim_view}) ||
                   member(Op::Create, {}, {claim_view, text, text, text}) ||
                   member(Op::Create, {}, {identity_interface, claim_view, text, text, text}) ||
                   member(Op::Create, {}, {identity_interface, claim_view, text, text, text, comparison});
        }
        if (name == "get_NameClaimType") return member(Op::NameClaimType, text);
        if (name == "get_RoleClaimType") return member(Op::RoleClaimType, text);
        if (name == "get_Label") return member(Op::Label, text);
        if (name == "set_Label") return member(Op::SetLabel, {}, {text});
        if (name == "get_Actor") return member(Op::Actor, identity);
        if (name == "set_Actor") return member(Op::SetActor, {}, {identity});
        if (name == "AddClaim") return member(Op::AddClaim, {}, {claim});
        if (name == "AddClaims") return member(Op::AddClaims, {}, {claim_view});
        if (name == "RemoveClaim") return member(Op::RemoveClaim, {}, {claim});
        if (name == "TryRemoveClaim") return member(Op::TryRemoveClaim, flag, {claim});
    } else {
        if (name == "get_Identity") return member(Op::Identity, identity_interface);
        if (name == "IsInRole") return member(Op::IsInRole, flag, {text});
        if (owner == principal_interface) return false;
        if (owner == generic_principal) {
            return name == ".ctor" && member(Op::Create, {}, {identity_interface, strings});
        }
        if (name == ".ctor") {
            return member(Op::Create, {}) || member(Op::Create, {}, {identity_interface}) ||
                   member(Op::Create, {}, {principal_interface}) || member(Op::Create, {}, {identity_view});
        }
        if (name == "Clone") return member(Op::Clone, principal);
        if (name == "get_Claims") return member(Op::Claims, claim_view);
        if (name == "get_Identities") return member(Op::Identities, identity_view);
        if (name == "AddIdentity") return member(Op::AddIdentity, {}, {identity});
        if (name == "AddIdentities") return member(Op::AddIdentities, {}, {identity_view});
    }
    if (name == "FindAll") return member(Op::FindAll, claim_view, {text});
    if (name == "FindFirst") return member(Op::FindFirst, claim, {text});
    if (name == "HasClaim") return member(Op::HasClaim, flag, {text, text});
    return false;
}

struct Error {
    const char* reason;
    const char16_t* parameter = nullptr;
};

class Records {
    using Id = uint32_t;
    using Arguments = std::array<Id, 6>;
    struct Entry {
        Type kind;
        Id key = 0, value = 0, value_type = 0, issuer = 0, original = 0, subject = 0;
        Id name = 0, authentication = 0, name_type = 0, role_type = 0, label = 0, actor = 0;
        Id original_identity = 0;
        Id comparison_mode = 5; // StringComparison.OrdinalIgnoreCase
        Id source = 0, filter = 0, cached_view = 0;
        bool null_roles = false;
        std::vector<Id> members;
        std::vector<Id> roles;
    };

    // Use indices into one stable arena so equality reflects aliasing, even
    // after adding another record or traversing a cloned actor chain.
    std::deque<Entry> entries_{{}};
    size_t links_ = 0;
    static constexpr size_t record_limit = 65536;
    static constexpr size_t link_limit = 262144;
    static constexpr size_t actor_limit = 128;

    static Id required(Id value, const char16_t* parameter) {
        if (!value) throw Error{"System.ArgumentNullException", parameter};
        return value;
    }

    static Id fallback(Id value, std::u16string_view replacement, StringPool& pool) {
        return value && !pool.text(value).empty() ? value : pool.create(replacement);
    }

    Id add(Type kind) {
        if (entries_.size() >= record_limit) throw Error{"System.OutOfMemoryException"};
        const auto index = static_cast<Id>(entries_.size());
        entries_.emplace_back();
        entries_.back().kind = kind;
        return index;
    }

    void append(std::vector<Id>& list, Id id) {
        if (links_ >= link_limit) throw Error{"System.OutOfMemoryException"};
        ++links_;
        list.push_back(id);
    }

    Id make_claim(const Arguments& a, StringPool& pool) {
        required(a[0], u"type");
        required(a[1], u"value");
        const Id id = add(claim);
        auto& entry = entries_[id];
        entry.key = a[0];
        entry.value = a[1];
        entry.value_type = fallback(a[2], u"http://www.w3.org/2001/XMLSchema#string", pool);
        entry.issuer = fallback(a[3], u"LOCAL AUTHORITY", pool);
        entry.original = a[4] && !pool.text(a[4]).empty() ? a[4] : entry.issuer;
        entry.subject = a[5];
        return id;
    }

    Id clone_claim(Id id, Id subject) {
        const auto copy = add(claim);
        entries_[copy] = entries_.at(id);
        entries_[copy].subject = subject;
        return copy;
    }

    void attach(Id owner, Id id) {
        required(id, u"claim");
        const Id item = entries_.at(id).subject == owner ? id : clone_claim(id, owner);
        append(entries_.at(owner).members, item);
    }

    Id clone_identity(Id id, bool preserve_generic, size_t depth = 0) {
        if (depth >= actor_limit) throw Error{"System.OutOfMemoryException"};
        const auto& source = entries_.at(id);
        const Id copy = add(preserve_generic ? source.kind : identity);
        auto& entry = entries_[copy];
        entry.name = source.name;
        entry.authentication = source.authentication;
        entry.label = source.label;
        entry.name_type = source.name_type;
        entry.role_type = source.role_type;
        if (preserve_generic) entry.comparison_mode = source.comparison_mode;
        if (source.actor) entry.actor = clone_identity(source.actor, true, depth + 1);
        for (const auto child : source.members) append(entry.members, clone_claim(child, copy));
        return copy;
    }

    Id make_identity(const Call& call, const Arguments& a, StringPool& pool) {
        const auto& params = call.signature.parameters;
        const bool generic = call.owner == generic_identity;
        const bool from_identity = !params.empty() && params.front() == identity_interface;
        const bool from_view = !params.empty() && params.front() == claim_view;
        if (params.size() == 6 && (a[5] < 2 || a[5] > 5))
            throw Error{"System.ArgumentException", u"stringComparison"};
        const auto id = from_identity && a[0] ? clone_identity(a[0], false) : add(call.owner);
        auto& entry = entries_[id];
        if (params.size() == 6) entry.comparison_mode = a[5];
        const size_t first = from_identity ? 2 : from_view ? 1 : 0;
        const auto inherit = [&](Id input, Id existing) {
            return existing && (!input || pool.text(input).empty()) ? existing : input;
        };
        entry.name_type = fallback(inherit(generic ? 0 : a[first + 1], entry.name_type),
                                   u"http://schemas.xmlsoap.org/ws/2005/05/identity/claims/name", pool);
        entry.role_type = fallback(inherit(a[first + 2], entry.role_type),
                                   u"http://schemas.microsoft.com/ws/2008/06/identity/claims/role", pool);
        if (generic) {
            entry.name = required(a[0], u"name");
            entry.authentication = params.size() == 1 ? pool.create(u"") : required(a[1], u"type");
            append(entry.members, make_claim({entry.name_type, entry.name, 0, 0, 0, id}, pool));
        } else {
            entry.authentication = inherit(a[first], entry.authentication);
            const auto view = from_identity ? a[1] : from_view ? a[0] : 0;
            if (view) add_claims(id, view, pool);
        }
        return id;
    }

    Id copy_principal(Id original) {
        // ClaimsPrincipal copies the identity list, not each identity.
        const auto id = add(principal);
        for (const auto child : entries_.at(original).members) append(entries_[id].members, child);
        return id;
    }

    Id create(const Call& call, const Arguments& a, StringPool& pool) {
        if (call.owner == claim) return make_claim(a, pool);
        if (call.owner == identity || call.owner == generic_identity) return make_identity(call, a, pool);
        if (call.owner == principal && !call.signature.parameters.empty() &&
            call.signature.parameters.front() == principal_interface) {
            return copy_principal(required(a[0], u"principal"));
        }
        const auto id = add(call.owner);
        auto& entry = entries_[id];
        if (call.signature.parameters.empty()) return id;
        if (call.signature.parameters.front() == identity_view) {
            add_identities(id, a[0]);
            return id;
        }
        required(a[0], u"identity");
        if (call.owner == generic_principal) {
            entry.original_identity = a[0];
            entry.null_roles = !a[1];
            const auto copy = clone_identity(a[0], true);
            append(entry.members, copy);
            // The original identity remains untouched. Role claims belong to
            // the principal and are excluded from ordinary identity clones.
            if (a[1]) {
                for (const auto role : pool.array(a[1])) {
                    if (!role) continue;
                    append(entry.roles, role);
                    auto& projected = entries_[copy];
                    append(projected.roles, make_claim({projected.role_type, role, 0, 0, 0, copy}, pool));
                }
            }
        } else {
            append(entry.members, a[0]);
        }
        return id;
    }

    static bool same_type(Id left, Id right, StringPool& pool, Id mode = 5) {
        if (mode < 4) return !pool.culture(StringOp::Compare, 0, {left, right, mode & 1u});
        return compare_char_text(pool.text(left), pool.text(right), mode == 5) == 0;
    }

    // Getters and FindAll return live enumerable views. Delay the traversal
    // until a supported consumer actually enumerates the view.
    Id view(Id source, Type kind, Id filter = 0) {
        auto& origin = entries_.at(source);
        const bool cache = !filter && (kind == identity_view || assignable(identity, origin.kind));
        if (cache && origin.cached_view) return origin.cached_view;
        const auto id = add(kind);
        entries_[id].source = source;
        entries_[id].filter = filter;
        if (cache) origin.cached_view = id;
        return id;
    }

    void add_identities(Id owner, Id view_id) {
        const auto source = entries_.at(required(view_id, u"identities")).source;
        const auto& items = entries_.at(source).members;
        const size_t count = items.size();
        for (size_t i = 0; i < count; ++i) append(entries_[owner].members, items[i]);
    }

    void add_claims(Id owner, Id view_id, StringPool& pool) {
        const auto& range = entries_.at(required(view_id, u"claims"));
        const auto& source = entries_.at(range.source);
        const auto consume = [&](Id subject) {
            const auto& entry = entries_.at(subject);
            for (const auto* items : {&entry.members, &entry.roles}) {
                for (const auto item : *items) {
                    if (range.filter && !same_type(entries_[item].key, range.filter, pool, entry.comparison_mode))
                        continue;
                    attach(owner, item);
                    // A self-add modifies the list before the next MoveNext.
                    if (subject == owner) throw Error{"System.InvalidOperationException"};
                }
            }
        };
        if (assignable(identity, source.kind)) consume(range.source);
        else for (const auto id : source.members) consume(id);
    }

    Id find(const Entry& entry, Id key, Id value, StringPool& pool) const {
        if (entry.kind == principal || entry.kind == generic_principal) {
            for (const auto id : entry.members) {
                const Id result = find(entries_.at(id), key, value, pool);
                if (result) return result;
            }
            return 0;
        }
        for (const auto* list : {&entry.members, &entry.roles}) {
            for (const auto id : *list) {
                const auto& item = entries_.at(id);
                if (same_type(item.key, key, pool, entry.comparison_mode) &&
                    (!value || pool.equal(item.value, value))) return id;
            }
        }
        return 0;
    }

    bool in_role(const Entry& entry, Id role, StringPool& pool) const {
        if (entry.kind == generic_principal) {
            if (!role || entry.null_roles) return false;
            for (const auto id : entry.roles) {
                if (same_type(id, role, pool)) return true;
            }
        }
        for (const auto id : entry.members) {
            const auto& subject = entries_.at(id);
            if (find(subject, subject.role_type, required(role, u"value"), pool)) return true;
        }
        return false;
    }

public:
    Id describe(Id receiver, StringPool& pool) const {
        const auto& item = entries_.at(receiver);
        return pool.create(pool.text(item.key) + u": " + pool.text(item.value));
    }

    Id invoke(const Call& call, Id receiver, const Arguments& a, StringPool& pool) {
        const auto op = static_cast<Op>(call.id);
        if (op == Op::Create) return create(call, a, pool);
        if (!receiver) throw Error{"System.NullReferenceException"};
        auto& entry = entries_.at(receiver);
        if (!assignable(call.owner, entry.kind)) throw Error{"System.InvalidCastException"};
        switch (op) {
        case Op::Clone:
            if (entry.kind == claim) return clone_claim(receiver, a[0]);
            if (entry.kind == principal || entry.kind == generic_principal) return copy_principal(receiver);
            return clone_identity(receiver, true);
        case Op::TypeName: return entry.key;
        case Op::Value: return entry.value;
        case Op::ValueType: return entry.value_type;
        case Op::Issuer: return entry.issuer;
        case Op::OriginalIssuer: return entry.original;
        case Op::Subject: return entry.subject;
        case Op::Describe: return describe(receiver, pool);
        case Op::AuthenticationType: return entry.authentication;
        case Op::Authenticated: {
            const auto id = entry.kind == generic_identity ? entry.name : entry.authentication;
            return id && !pool.text(id).empty();
        }
        case Op::Name: {
            if (entry.kind == generic_identity) return entry.name;
            const auto match = find(entry, entry.name_type, 0, pool);
            return match ? entries_[match].value : 0;
        }
        case Op::NameClaimType: return entry.name_type;
        case Op::RoleClaimType: return entry.role_type;
        case Op::Label: return entry.label;
        case Op::SetLabel: entry.label = a[0]; return 0;
        case Op::Actor: return entry.actor;
        case Op::SetActor: {
            size_t length = 0;
            for (auto id = a[0]; id; id = entries_.at(id).actor) {
                if (id == receiver) throw Error{"System.InvalidOperationException"};
                if (++length >= actor_limit) throw Error{"System.OutOfMemoryException"};
            }
            entry.actor = a[0];
            return 0;
        }
        case Op::AddClaim: attach(receiver, a[0]); return 0;
        case Op::Claims: return view(receiver, claim_view);
        case Op::Identities: return view(receiver, identity_view);
        case Op::FindAll: return view(receiver, claim_view, required(a[0], u"type"));
        case Op::AddClaims: add_claims(receiver, a[0], pool); return 0;
        case Op::AddIdentities: add_identities(receiver, a[0]); return 0;
        case Op::TryRemoveClaim:
        case Op::RemoveClaim: {
            const auto end = entry.members.end();
            const auto it = std::find(entry.members.begin(), end, a[0]);
            if (it == end) {
                if (op == Op::RemoveClaim) throw Error{"System.InvalidOperationException"};
                return 0;
            }
            entry.members.erase(it);
            return op == Op::TryRemoveClaim;
        }
        case Op::FindFirst:
            return find(entry, required(a[0], u"type"), 0, pool);
        case Op::HasClaim:
            required(a[0], u"type");
            return find(entry, a[0], required(a[1], u"value"), pool) != 0;
        case Op::AddIdentity:
            append(entry.members, required(a[0], u"identity"));
            return 0;
        case Op::Identity:
            if (entry.original_identity) return entry.original_identity;
            return entry.members.empty() ? 0 : entry.members.front();
        case Op::IsInRole: return in_role(entry, a[0], pool);
        default: throw Error{"System.InvalidOperationException"};
        }
    }
};

}  // namespace novaclr::vm::typed::claims
#endif
