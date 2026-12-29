#ifndef NOVACLR_VM_TYPED_DB_STORE_H
#define NOVACLR_VM_TYPED_DB_STORE_H

#include "vm/typed/builder.h"
#include "vm/typed/db_common.h"
#include "vm/typed/db_options.h"
#include "vm/typed/db_mappings.h"

#include <array>

namespace novaclr::vm::typed::db_common {

// The string overload registers a deferred factory type name. This registry
// is image-local and does not load providers or establish connections.
class Registrations {
    struct Name { uint32_t invariant, type; };
    std::vector<Name> names_;

public:
    Number invoke(Op op, uint32_t key, uint32_t type, StringPool& strings, relational::Store& data) {
        if (op == Op::Factories) {
            const auto table = data.provider_table(strings);
            for (const auto& entry : names_) data.add_provider(strings, table, entry.invariant, entry.type);
            return {Kind::DataContainer, table};
        }
        if (op == Op::Unregister && (!key || strings.text(key).empty())) return {Kind::I32, 0};
        if (!key || (op == Op::Register && !type)) null_argument();
        const auto& name = strings.text(key);
        if (name.empty() || (op == Op::Register && strings.text(type).empty())) argument();
        if (name.size() > 4096) limit();
        const auto match = std::find_if(names_.begin(), names_.end(), [&](const Name& value) {
            return strings.text(value.invariant) == name;
        });
        if (op == Op::Unregister) {
            if (match == names_.end()) return {Kind::I32, 0};
            names_.erase(match);
            return {Kind::I32, 1};
        }
        if (match != names_.end()) match->type = type;
        else {
            if (names_.size() >= 512) limit();
            names_.push_back({key, type});
        }
        return {};
    }
};

class Store {
    std::vector<Options> options_;
    Mappings mappings_;
    size_t remaining_ = 16 * 1024 * 1024;

    void spend(size_t size) {
        if (size > remaining_) limit();
        remaining_ -= size;
    }

    Options& get(uint32_t id) {
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        if (id > options_.size()) throw StorageError{3, "invalid connection options"};
        return options_[id - 1];
    }

public:
    uint32_t count(uint32_t id) { return get(id).count(); }
    uint32_t describe(uint32_t id, StringPool& strings) {
        if (Mappings::mapping(id)) return mappings_.describe(id, strings);
        spend(get(id).work() + 1);
        const auto text = get(id).serialize();
        return strings.create(text);
    }

    Number invoke(const Call& call, uint32_t self, const std::array<uint32_t, 6>& input,
                  StringPool& strings, Builders& builders, uint32_t& found,
                  relational::Store& data, Registrations& providers) {
        const auto op = static_cast<Op>(call.id);
        if (op == Op::Register || op == Op::Unregister || op == Op::Factories)
            return providers.invoke(op, input[0], input[1], strings, data);
        if ((call.signature.instance && call.owner.token >= ColumnMap) ||
            op == Op::SchemaMapping || op == Op::SchemaColumn || op == Op::MappedColumn)
            return mappings_.invoke(call, self, input, strings, data);
        const auto key = input[0];
        const auto text = [&](uint32_t id) -> View {
            if (!id) return {};
            const auto& s = strings.text(id);
            spend(s.size() + 1);
            return s;
        };
        if (op == Op::Append) {
            if (!input[0] || !input[1]) null_argument();
            const auto prefix = builders.to_string(input[0], strings);
            const auto previous = text(prefix);
            Text pair;
            append_pair(pair, text(input[1]), text(input[2]), input[3] != 0);
            if (!previous.empty() && previous.back() != u';') pair.insert(pair.begin(), u';');
            builders.append_text(input[0], pair);
            return {};
        }
        if (op == Op::Create) {
            if (options_.size() >= 65536) limit();
            options_.emplace_back();
            options_.back().odbc = key != 0;
            return {Kind::DbCommon, options_.size()};
        }
        auto& current = get(self);
        switch (op) {
        case Op::GetText: return {Kind::String, describe(self, strings)};
        case Op::SetText: current.replace(text(key)); return {};
        case Op::GetBrowsable: return {Kind::I32, current.browsable};
        case Op::SetBrowsable: current.browsable = key != 0; return {};
        case Op::Fixed: case Op::ReadOnly: return {Kind::I32, 0};
        case Op::Count: return {Kind::I32, current.count()};
        case Op::GetKeys: case Op::GetValues: return {Kind::DbCommon, self};
        case Op::Clear: current.clear(); return {};
        case Op::Equivalent:
            if (!key) null_argument();
            spend(current.work() + 1);
            return {Kind::I32, current.equivalent(get(key))};
        default: break;
        }
        if (!key) null_argument();
        const auto name = text(key);
        if (op == Op::Remove) return {Kind::I32, current.remove(name)};
        if (op == Op::Put) {
            if (input[1]) current.put(name, text(input[1]));
            else current.remove(name);
            return {};
        }
        const auto value = current.find(name);
        if (op == Op::Should || op == Op::Contains) return {Kind::I32, value != nullptr};
        if (op == Op::TryGet) {
            found = value ? strings.create(*value) : 0;
            return {Kind::I32, value != nullptr};
        }
        if (!value) argument();
        return {Kind::String, strings.create(*value)};
    }
};

}  // namespace novaclr::vm::typed::db_common
#endif
