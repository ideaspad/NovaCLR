#ifndef NOVACLR_VM_TYPED_DESIGN_RECORDS_H
#define NOVACLR_VM_TYPED_DESIGN_RECORDS_H

#include "vm/typed/design_services.h"
#include "vm/typed/reflection_property.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <array>
#include <vector>

namespace novaclr::vm::typed::component_model {

struct Error {
    const char* reason;
    const char16_t* parameter = nullptr;
};

template<class Value>
class Records {
    struct Record {
        Role role;
        std::array<Value, 4> fields{};
        std::vector<uint32_t> items{};
        bool frozen = false;
    };

    std::vector<Record> records_;
    size_t count_ = 0;

    Record& get(uint32_t id) {
        if (!id) throw Error{"System.NullReferenceException"};
        if (id > records_.size()) throw StorageError{3, "invalid component model slot"};
        return records_[id - 1];
    }

    Value store(Record record) {
        if (records_.size() >= 16384) throw StorageError{7, "component model storage limit"};
        if (record.items.size() > 65536 - count_) throw StorageError{7, "descriptor collection limit"};
        count_ += record.items.size();
        records_.push_back(std::move(record));
        return {static_cast<uint32_t>(records_.size()), Kind::DesignService};
    }

    Value construct(const Call& call, const std::vector<Value>& args) {
        Record r{static_cast<Role>(call.owner.token)};
        if (args.size() > r.fields.size()) throw StorageError{3, "invalid component model constructor"};
        std::copy(args.begin(), args.end(), r.fields.begin());
        auto& f = r.fields;
        switch (r.role) {
        case Role::Properties: case Role::Events:
            if (f[0].bits) throw StorageError{5, "descriptor array input"};
            r.frozen = f[1].bits != 0;
            break;
        case Role::ListChanged: {
            const auto& p = call.signature.parameters;
            if (p.back() == type(Role::Property)) {
                f[3] = args.back();
                if (p.size() == 2) f[1] = Value::number(0);
                f[2] = f[1];
            } else if (p.size() == 2) f[2] = Value::number(-1);
            break;
        }
        case Role::Transaction:
            if (args.size() == 1) f[1] = Value::number(1);
            break;
        default: break;
        }
        return store(std::move(r));
    }

    Value descriptor(Op op, const std::vector<Value>& args, StringPool& strings, const Plan& plan) {
        if (args.back().bits) throw StorageError{5, "attribute array input"};
        Record r{op == Op::Property ? Role::Property : Role::Event};
        auto& f = r.fields;
        f[0] = args[0];
        if (args.size() == 3) {
            const auto& source = get(args[1].bits);
            f[1] = source.fields[1];
            f[2] = source.fields[2];
        } else {
            f[1] = args[1];
            f[2] = args[2];
        }
        if (!f[1].bits) throw Error{"System.ArgumentNullException", u"name"};
        if (strings.text(f[1].bits).empty()) throw Error{"System.ArgumentException", u"name"};
        if (!f[0].bits || !f[2].bits) throw Error{"System.ArgumentException"};
        if (op == Op::Event && !plan.delegate_signatures.count(f[2].bits))
            throw Error{"System.ArgumentException"};
        return store(std::move(r));
    }

    uint32_t name(uint32_t id) { return get(id).fields[1].bits; }

    bool equal(uint32_t a, uint32_t b, StringPool& strings, const Plan& plan) {
        if (a == b) return true;
        if (!a || !b || !strings.equal(name(a), name(b))) return false;
        const auto& lhs = get(a);
        const auto& rhs = get(b);
        if (lhs.role != rhs.role) return false;
        return lhs.role == Role::Event ||
               properties::identity(plan, lhs.fields[2].bits) == properties::identity(plan, rhs.fields[2].bits);
    }

    Value sorted(const Record& source, uint32_t order, StringPool& strings) {
        Record copy{source.role};
        copy.items = source.items;
        auto& ids = copy.items;
        std::stable_sort(ids.begin(), ids.end(), [&](uint32_t left, uint32_t right) {
            if (!left || !right) return left < right;
            return compare_char_text(strings.text(name(left)), strings.text(name(right)), true) < 0;
        });
        if (order) {
            const auto& names = strings.array(order);
            if (ids.size() && names.size() > 1048576 / ids.size())
                throw StorageError{7, "descriptor sort limit"};
            auto next = ids.begin();
            for (const auto key : names) {
                const auto it = std::find_if(next, ids.end(), [&](uint32_t id) {
                    return id && strings.equal(name(id), key);
                });
                if (it == ids.end()) continue;
                std::rotate(next, it, it + 1);
                ++next;
            }
        }
        return store(std::move(copy));
    }

    Value collection(Record& r, const Call& call, const std::vector<Value>& args,
                     StringPool& strings, const Plan& plan) {
        const auto op = static_cast<Op>(call.id);
        auto& ids = r.items;
        const auto first = args.empty() ? 0u : args[0].bits;
        const auto second = args.size() < 2 ? 0u : args[1].bits;
        const auto size = static_cast<uint32_t>(ids.size());
        if (r.frozen && (op == Op::Add || op == Op::Clear || op == Op::Remove ||
                         op == Op::RemoveAt || op == Op::Insert))
            throw Error{"System.NotSupportedException"};
        switch (op) {
        case Op::Count: return {size, Kind::I32};
        case Op::At:
            if (first >= size) throw Error{"System.IndexOutOfRangeException"};
            return {ids[first], Kind::DesignService};
        case Op::Find: case Op::Named:
            if (!first && r.role == Role::Properties) throw Error{"System.ArgumentNullException", u"key"};
            for (const auto item : ids) {
                const auto key = name(item);
                if (first && !compare_char_text(strings.text(first), strings.text(key), second != 0))
                    return {item, Kind::DesignService};
            }
            return {0, Kind::DesignService};
        case Op::Contains: case Op::Index: case Op::Remove: {
            const auto it = std::find_if(ids.begin(), ids.end(), [&](uint32_t item) {
                return equal(first, item, strings, plan);
            });
            if (op == Op::Contains) return {it != ids.end(), Kind::I32};
            if (op == Op::Index)
                return {it == ids.end() ? UINT32_MAX : static_cast<uint32_t>(it - ids.begin()), Kind::I32};
            if (it != ids.end()) ids.erase(it);
            break;
        }
        case Op::Add: case Op::Insert:
            if (count_ >= 65536) throw StorageError{7, "descriptor collection limit"};
            if (op == Op::Add) {
                ids.push_back(first);
                ++count_;
                return {size, Kind::I32};
            }
            if (static_cast<int32_t>(first) < 0)
                throw Error{"System.ArgumentOutOfRangeException", u"sourceIndex"};
            if (first > size) throw Error{"System.IndexOutOfRangeException"};
            ids.insert(ids.begin() + first, second);
            ++count_;
            break;
        case Op::RemoveAt:
            if (static_cast<int32_t>(first) < 0)
                throw Error{"System.ArgumentOutOfRangeException", u"destinationIndex"};
            if (!size) throw Error{"System.IndexOutOfRangeException"};
            ids.erase(ids.begin() + std::min(first, size - 1));
            break;
        case Op::Clear: ids.clear(); break;
        case Op::Sort: {
            const auto& p = call.signature.parameters;
            if (!p.empty() && p.back() == type(Role::Comparer) && args.back().bits)
                throw StorageError{5, "descriptor comparer input"};
            return sorted(r, !p.empty() && p[0].kind == Kind::StringArray ? first : 0, strings);
        }
        default: throw StorageError{3, "invalid descriptor collection operation"};
        }
        return {};
    }

public:
    template<class Visit>
    void visit_fields(uint32_t id, const Visit& visit) {
        // Descriptor lists contain only descriptors, whose fields are string
        // and runtime-type handles. Event payloads can keep GC objects alive.
        for (const auto& field : get(id).fields) visit(field);
    }

    Value invoke(const Call& call, uint32_t id, const std::vector<Value>& args,
                 StringPool& strings, const Plan& plan) {
        const auto op = static_cast<Op>(call.id);
        if (op == Op::New) return construct(call, args);
        if (op == Op::Property || op == Op::Event) return descriptor(op, args, strings, plan);
        auto& r = get(id);
        if (r.role == Role::Properties || r.role == Role::Events)
            return collection(r, call, args, strings, plan);
        const auto& fields = r.fields;
        switch (op) {
        case Op::Owner: return fields[0];
        case Op::Name: return fields[1];
        case Op::ValueType: return fields[2];
        case Op::First: case Op::Second: case Op::Third: case Op::Fourth: {
            const auto value = fields[call.id - static_cast<uint32_t>(Op::First)];
            return value.bits ? value : Value{0, call.signature.result.kind};
        }
        case Op::SetFirst: r.fields[0] = args.at(0); break;
        case Op::SetSecond: r.fields[1] = args.at(0); break;
        default: throw StorageError{3, "invalid component model operation"};
        }
        return {};
    }
};

}  // namespace novaclr::vm::typed::component_model
#endif
