// Included by list_value.cpp. These signatures keep !0 and !!0 distinct,
// including the declaring class on nested enumerators and builders.
namespace persistent {

namespace {
constexpr auto assembly =
    "System.Collections.Immutable, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr auto space = "System.Collections.Immutable";
using K = Kind;
using A = Action;

struct Family {
    K type;
    std::string_view name;
    std::string_view factory;
    K contract;
    K editor;
    IteratorFamily cursor;
};
constexpr Family families[] = {
    {K::PersistentQueue, "ImmutableQueue`1", "ImmutableQueue", K::PersistentQueueInterface,
     K::Void, IteratorFamily::PersistentQueue},
    {K::PersistentStack, "ImmutableStack`1", "ImmutableStack", K::PersistentStackInterface,
     K::Void, IteratorFamily::PersistentStack},
    {K::PersistentHash, "ImmutableHashSet`1", "ImmutableHashSet", K::PersistentSetInterface,
     K::PersistentHashBuilder, IteratorFamily::PersistentHash},
    {K::PersistentSorted, "ImmutableSortedSet`1", "ImmutableSortedSet", K::PersistentSetInterface,
     K::PersistentSortedBuilder, IteratorFamily::PersistentSorted}
};

uint32_t outer(const Module& module, uint32_t token, std::string_view name) {
    const auto row = token & 0xffffffu;
    const auto& t = module.tables;
    if ((token >> 24) != 1 || !row || row > t.count(1)) return 0;
    const auto scope = t.get(1, row, 0);
    if ((scope & 3u) != 3 || t.string(t.get(1, row, 1)) != name ||
        !t.string(t.get(1, row, 2)).empty()) return 0;
    return 0x01000000u | (scope >> 2);
}

}  // namespace

Kind reference(const Module& module, uint32_t token) {
    if ((token >> 24) != 1) return K::Void;
    const auto row = token & 0xffffffu;
    for (const auto& f : families)
        if (assembly_type_ref(module, row, f.name, space, assembly)) return f.type;
    if (assembly_type_ref(module, row, "IImmutableStack`1", space, assembly)) return K::PersistentStackInterface;
    if (assembly_type_ref(module, row, "IImmutableQueue`1", space, assembly)) return K::PersistentQueueInterface;
    if (assembly_type_ref(module, row, "IImmutableSet`1", space, assembly)) return K::PersistentSetInterface;
    const auto parent = outer(module, token, "Builder");
    if (parent) {
        for (const auto& f : families)
            if (f.editor != K::Void && assembly_type_ref(module, parent & 0xffffffu, f.name, space, assembly))
                return f.editor;
    }
    return K::Void;
}

Type iterator(const Module& module, uint32_t token) {
    const auto parent = outer(module, token, "Enumerator");
    if (parent) {
        for (const auto& f : families)
            if (assembly_type_ref(module, parent & 0xffffffu, f.name, space, assembly))
                return {K::IntListEnumerator, static_cast<uint32_t>(f.cursor)};
    }
    return {};
}

bool bind(const BindingRequest& request, Call& result) {
    const auto& module = request.module;
    const auto row = request.parent >> 3;
    const bool factory = (request.parent & 7u) == 1;
    if (!row) return false;
    K owner = K::Void;
    if (factory) {
        if (!request.instantiated || request.method_arity != 1 || request.method_argument_tag != 8) return false;
        for (const auto& f : families)
            if (assembly_type_ref(module, row, f.factory, space, assembly)) owner = f.type;
    } else {
        if ((request.parent & 7u) != 4 || request.instantiated || request.method_arity ||
            row > module.tables.count(27)) return false;
        Shape spec(module, module.tables.blob(module.tables.get(27, row, 0)));
        uint32_t token = 0;
        if (spec.take({0x15, 0x12}) && spec.type_ref(token) && spec.end({1, 8})) {
            owner = reference(module, token);
        } else {
            const auto it = iterator_spec(module, row);
            if (it.kind != K::IntListEnumerator || it.token < static_cast<uint32_t>(IteratorFamily::PersistentQueue))
                return false;
            A op;
            if (request.name == "get_Current" && request.shape.end({0x20, 0, 0x13, 0})) op = A::Current;
            else if (request.name == "MoveNext" && request.shape.end({0x20, 0, 2})) op = A::MoveNext;
            else if (it.token >= static_cast<uint32_t>(IteratorFamily::PersistentHash) &&
                     request.shape.end({0x20, 0, 1}) && (request.name == "Reset" || request.name == "Dispose"))
                op = request.name == "Reset" ? A::Reset : A::Dispose;
            else return false;
            const Type ret{op == A::Current || op == A::MoveNext ? K::I32 : K::Void};
            result = {{ret, {}, true}, it, request.token, Builtin::IntList, static_cast<uint32_t>(op)};
            return true;
        }
    }
    if (owner == K::Void) return false;
    const auto& f = *std::find_if(std::begin(families), std::end(families), [owner](const Family& item) {
        return item.type == owner || item.editor == owner || item.contract == owner;
    });
    const auto& name = request.name;
    const bool contract = owner == f.contract;
    const bool edit = builder(owner);
    const bool ordered = f.type == K::PersistentSorted;
    const bool stack = f.type == K::PersistentStack;
    const bool empty = name == "get_Empty";
    const uint8_t variable = factory ? 0x1e : 0x13;
    const auto match = [&](Shape& s, char tag, Type& type) {
        uint32_t token = 0;
        switch (tag) {
        case 'V': return s.take({1});
        case 'B': type = {K::I32}; return s.take({2});
        case 'I': type = {K::I32}; return s.take({8});
        case 'T': type = {K::I32}; return s.take({variable, 0});
        case 'R': type = {K::ByRef}; return s.take({0x10, variable, 0});
        case 'A': type = {K::Array}; return s.take({0x1d, variable, 0});
        case 'P':
            type = {K::ReadOnlySpan};
            return s.take({0x15, 0x11}) && s.runtime("ReadOnlySpan`1") && s.take({1, variable, 0});
        case 'S':
            type = {K::IntEnumerable};
            return s.take({0x15, 0x12}) && s.runtime("IEnumerable`1", "System.Collections.Generic") &&
                   s.take({1, variable, 0});
        case 'C':
            type = {K::IntComparer, ordered ? 0u : 1u};
            return s.take({0x15, 0x12}) &&
                   s.runtime(ordered ? "IComparer`1" : "IEqualityComparer`1", "System.Collections.Generic") &&
                   s.take({1, variable, 0});
        case 'E':
            type = {K::IntListEnumerator, static_cast<uint32_t>(f.cursor)};
            return s.take({0x15, 0x11}) && s.type_ref(token) && iterator(module, token) == type &&
                   s.take({1, variable, 0});
        case 'L': case 'D': case 'F':
            type = {tag == 'D' ? f.editor : tag == 'F' || contract ? f.contract : f.type};
            return s.take({0x15, 0x12}) && s.type_ref(token) && reference(module, token) == type.kind &&
                   s.take({1, variable, 0});
        default: return false;
        }
    };
    const auto accept = [&](A op, char ret, std::string_view arguments = "") {
        auto s = request.shape;
        Signature sig{{}, {}, !factory && !empty};
        if (factory ? !s.take({0x10, 1}) : !s.take({static_cast<uint8_t>(empty ? 0 : 0x20)})) return false;
        if (!s.take({static_cast<uint8_t>(arguments.size())}) || !match(s, ret, sig.result)) return false;
        for (const auto tag : arguments) {
            Type type;
            if (!match(s, tag, type)) return false;
            sig.parameters.push_back(type);
        }
        if (!s.end()) return false;
        result = {std::move(sig), {owner}, request.token, Builtin::IntList, static_cast<uint32_t>(op)};
        return true;
    };
    if (factory) {
        if (name == "Create") {
            if (accept(A::Empty, 'L') || accept(A::Single, 'L', "T") || accept(A::Range, 'L', "A") ||
                accept(A::Range, 'L', "P")) return true;
            return set(owner) && (accept(A::Empty, 'L', "C") || accept(A::Single, 'L', "CT") ||
                                  accept(A::Range, 'L', "CA") || accept(A::Range, 'L', "CP"));
        }
        if (name == "CreateRange")
            return accept(A::Range, 'L', "S") || (set(owner) && accept(A::Range, 'L', "CS"));
        if (!set(owner)) return name == (stack ? "Pop" : "Dequeue") && accept(A::Take, 'F', "FR");
        if (name == "CreateBuilder")
            return accept(A::CreateBuilder, 'D') || accept(A::CreateBuilder, 'D', "C");
        return name == (ordered ? "ToImmutableSortedSet" : "ToImmutableHashSet") &&
               (accept(A::Range, 'L', "S") || accept(A::Range, 'L', "SC") || accept(A::Snapshot, 'L', "D"));
    }
    if (!contract && !edit && !set(owner) && empty) return accept(A::Empty, 'L');
    if (name == "Clear") return accept(A::Clear, edit ? 'V' : 'L');
    if (!contract && name == "GetEnumerator") return accept(A::Enumerator, 'E');
    if (!edit && owner != K::PersistentSetInterface && name == "get_IsEmpty") return accept(A::IsEmpty, 'B');
    if (!set(f.type)) {
        if (name == "Peek") return accept(A::Peek, 'T');
        if (name == (stack ? "Push" : "Enqueue")) return accept(A::Insert, 'L', "T");
        return name == (stack ? "Pop" : "Dequeue") &&
               (accept(A::Take, 'L') || (!contract && accept(A::Take, 'L', "R")));
    }
    if (name == "Add") return accept(A::Insert, edit ? 'B' : 'L', "T");
    if (name == "Remove") return accept(A::Remove, edit ? 'B' : 'L', "T");
    if (name == "Contains") return accept(A::Contains, 'B', "T");
    if (name == "TryGetValue") return accept(A::TryGet, 'B', "TR");
    if (name == (edit ? "UnionWith" : "Union")) return accept(A::Union, edit ? 'V' : 'L', "S");
    if (name == (edit ? "IntersectWith" : "Intersect")) return accept(A::Intersect, edit ? 'V' : 'L', "S");
    if (name == (edit ? "ExceptWith" : "Except")) return accept(A::Except, edit ? 'V' : 'L', "S");
    if (name == (edit ? "SymmetricExceptWith" : "SymmetricExcept")) return accept(A::Symmetric, edit ? 'V' : 'L', "S");
    if (name == "Overlaps") return accept(A::Overlaps, 'B', "S");
    if (name == "SetEquals") return accept(A::Equals, 'B', "S");
    if (name == "IsSubsetOf") return accept(A::Subset, 'B', "S");
    if (name == "IsSupersetOf") return accept(A::Superset, 'B', "S");
    if (name == "IsProperSubsetOf") return accept(A::StrictSubset, 'B', "S");
    if (name == "IsProperSupersetOf") return accept(A::StrictSuperset, 'B', "S");
    if (contract) return false;
    if (name == "get_Count") return accept(A::Count, 'I');
    if (name == "get_KeyComparer") return accept(A::Comparer, 'C');
    if (edit && name == "ToImmutable") return accept(A::Snapshot, 'L');
    if (!edit && name == "ToBuilder") return accept(A::CreateBuilder, 'D');
    if (!edit && name == "WithComparer") return accept(A::WithComparer, 'L', "C");
    if (ordered) {
        if (name == "get_Min") return accept(A::Min, 'T');
        if (name == "get_Max") return accept(A::Max, 'T');
        if (name == "get_Item") return accept(A::Item, 'T', "I");
        if (name == "IndexOf") return accept(A::IndexOf, 'I', "T");
    }
    return false;
}

uint32_t Collections::make(K kind, Values values, uint32_t prior) {
    if (values.size() > item_limit - used_) exhausted();
    uint32_t* canonical = nullptr;
    if (values.empty() && !builder(kind)) {
        const auto n = static_cast<unsigned>(kind) - static_cast<unsigned>(K::PersistentQueue);
        if (n >= std::size(empty_)) throw StorageError{5, "immutable collection family"};
        canonical = &empty_[n];
        if (*canonical) return *canonical;
    }
    if (objects_.size() >= list_limit) exhausted();
    used_ += static_cast<uint32_t>(values.size());
    objects_.push_back({kind, std::move(values), prior});
    const auto id = static_cast<uint32_t>(objects_.size());
    if (canonical) *canonical = id;
    return id;
}

uint32_t Collections::replace(uint32_t id, Values values, uint32_t prior) {
    auto& old = objects_.at(id - 1);
    if (!builder(old.kind)) return make(old.kind, std::move(values), prior);
    ++old.version;
    if (old.data != values) {
        const auto live = used_ - static_cast<uint32_t>(old.data.size());
        if (values.size() > item_limit - live) exhausted();
        used_ = live + static_cast<uint32_t>(values.size());
        old.prior = 0;
        old.data = std::move(values);
    }
    return id;
}

uint32_t Collections::step(Action action, uint32_t id, uint32_t& stamp, uint32_t& position) {
    constexpr auto disposed = UINT32_MAX;
    if (action == A::Dispose) {
        stamp = disposed;
        return 0;
    }
    if (stamp == disposed) throw StorageError{6, "System.ObjectDisposedException"};
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    const auto& object = get(id);
    const auto& data = object.data;
    if (action == A::Reset) {
        position = 0;
        stamp = object.version;
        return 0;
    }
    if (action == A::Current) {
        if (!position || position > data.size()) throw StorageError{6, "System.InvalidOperationException"};
        return static_cast<uint32_t>(data[position - 1]);
    }
    if (action != A::MoveNext) throw StorageError{5, "immutable cursor operation"};
    if (stamp != object.version) throw StorageError{6, "System.InvalidOperationException"};
    if (position <= data.size()) ++position;
    return position <= data.size();
}

uint32_t Collections::invoke(const Call& call, uint32_t receiver, int32_t item, Values input,
                             int32_t& output, uint32_t source) {
    const auto op = static_cast<A>(call.id);
    const auto owner = call.owner.kind;
    const auto normalize = [](Values& data) {
        // Default Int32 hash codes are the keys themselves. The immutable
        // hash set visits hash buckets in ascending signed hash-code order.
        std::sort(data.begin(), data.end());
        data.erase(std::unique(data.begin(), data.end()), data.end());
    };
    if (input.size() > item_limit) exhausted();
    if (op == A::Empty) return make(owner, {});
    if (op == A::Single) return make(owner, {item});
    if (op == A::Range) {
        if (set(owner)) {
            if (source && get(source).kind == owner) return source;
            normalize(input);
        } else if (owner == K::PersistentStack) {
            std::reverse(input.begin(), input.end());
        }
        return make(owner, std::move(input));
    }
    if (op == A::CreateBuilder) {
        if (!call.signature.instance) receiver = make(owner, {});
        return make(call.signature.result.kind, get(receiver).data, receiver);
    }
    if (!call.signature.instance) receiver = source;
    if (!receiver) throw StorageError{6, "System.NullReferenceException"};
    auto& object = objects_.at(receiver - 1);
    const auto kind = object.kind;
    const auto& data = object.data;
    if (op == A::Snapshot) {
        if (!object.prior) object.prior = make(call.signature.result.kind, data);
        return object.prior;
    }
    if (op == A::IsEmpty) return data.empty();
    if (op == A::Count) return static_cast<uint32_t>(data.size());
    if (op == A::Clear) return replace(receiver, {});
    if (kind == K::PersistentQueue || kind == K::PersistentStack) {
        const auto stack = kind == K::PersistentStack;
        if (op == A::Insert) {
            auto values = data;
            values.insert(stack ? values.begin() : values.end(), item);
            return replace(receiver, std::move(values), stack ? receiver : 0);
        }
        if (data.empty()) throw StorageError{6, "System.InvalidOperationException"};
        if (op == A::Peek) return static_cast<uint32_t>(data.front());
        if (op != A::Take) throw StorageError{5, "immutable sequence operation"};
        output = data.front();
        if (stack && object.prior) return object.prior;
        const auto result = replace(receiver, Values(data.begin() + 1, data.end()));
        if (stack) object.prior = result;
        return result;
    }
    if (op == A::Comparer)
        return kind == K::PersistentHash || kind == K::PersistentHashBuilder ? equality_identity : 1u;
    if (op == A::WithComparer) return receiver;
    if (op == A::Min || op == A::Max)
        return data.empty() ? 0u : static_cast<uint32_t>(op == A::Min ? data.front() : data.back());
    if (op == A::Item) {
        if (static_cast<uint32_t>(item) >= data.size())
            throw StorageError{6, "System.ArgumentOutOfRangeException"};
        return static_cast<uint32_t>(data[item]);
    }
    const auto it = std::lower_bound(data.begin(), data.end(), item);
    const auto index = static_cast<uint32_t>(it - data.begin());
    const bool found = it != data.end() && *it == item;
    if (op == A::IndexOf) return found ? index : ~index;
    if (op == A::Contains) return found;
    if (op == A::TryGet) {
        output = item;
        return found;
    }
    if (op == A::Insert || op == A::Remove) {
        const auto insert = op == A::Insert;
        if (insert == found) {
            if (!builder(kind)) return receiver;
            ++object.version;
            return 0;
        }
        auto values = data;
        if (insert) values.insert(values.begin() + index, item);
        else values.erase(values.begin() + index);
        const auto id = replace(receiver, std::move(values));
        return builder(kind) ? 1 : id;
    }
    // IsProperSupersetOf compares against the number of visited elements
    // (duplicates included). Other relations operate on distinct elements.
    const auto visited = input.size();
    normalize(input);
    switch (op) {
    case A::Subset: case A::StrictSubset:
        return (op == A::Subset || data.size() < input.size()) &&
               std::includes(input.begin(), input.end(), data.begin(), data.end());
    case A::Superset: case A::StrictSuperset:
        return (op == A::Superset || data.size() > visited) &&
               std::includes(data.begin(), data.end(), input.begin(), input.end());
    case A::Equals: return data == input;
    case A::Overlaps:
        for (const auto value : input)
            if (std::binary_search(data.begin(), data.end(), value)) return 1;
        return 0;
    default: break;
    }
    Values values;
    const auto into = std::back_inserter(values);
    switch (op) {
    case A::Union:
        std::set_union(data.begin(), data.end(), input.begin(), input.end(), into);
        break;
    case A::Intersect:
        std::set_intersection(data.begin(), data.end(), input.begin(), input.end(), into);
        break;
    case A::Except:
        std::set_difference(data.begin(), data.end(), input.begin(), input.end(), into);
        break;
    case A::Symmetric:
        std::set_symmetric_difference(data.begin(), data.end(), input.begin(), input.end(), into);
        break;
    default: throw StorageError{5, "immutable set operation"};
    }
    if (!builder(kind) && data == values && (op == A::Union || op == A::Except)) return receiver;
    return replace(receiver, std::move(values));
}

}  // namespace persistent
