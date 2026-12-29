#ifndef NOVACLR_VM_TYPED_DB_MAPPINGS_H
#define NOVACLR_VM_TYPED_DB_MAPPINGS_H

#include "vm/typed/data_store.h"
#include "vm/typed/db_common.h"
#include "vm/typed/db_options.h"

#include <deque>

namespace novaclr::vm::typed::db_common {

class Mappings {
    using Id = uint32_t;
    static constexpr Id tag_bit = 0x40000000u;

    struct Entry {
        Tag tag = None;
        Id source = 0, target = 0, parent = 0, children = 0;
        std::vector<Id> items;
    };
    std::deque<Entry> entries_;
    size_t remaining_ = 3000000;

    [[noreturn]] static void missing() { throw StorageError{6, "System.IndexOutOfRangeException"}; }
    [[noreturn]] static void invalid() { throw StorageError{6, "System.InvalidOperationException"}; }
    [[noreturn]] static void range() { throw StorageError{6, "System.ArgumentOutOfRangeException"}; }

    void spend(size_t amount) {
        if (amount > remaining_) limit();
        remaining_ -= amount;
    }

    Entry& get(Id id) {
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        const auto index = id ^ tag_bit;
        if (!index || index > entries_.size()) throw StorageError{3, "invalid data mapping"};
        return entries_[index - 1];
    }

    Id create(Tag tag, Id source = 0, Id target = 0) {
        if (entries_.size() >= 16384) limit();
        entries_.emplace_back();
        auto& r = entries_.back();
        r.tag = tag;
        r.source = source;
        r.target = target;
        return tag_bit | static_cast<uint32_t>(entries_.size());
    }

    Id children(Entry& map) {
        if (!map.children) map.children = create(ColumnMaps);
        return map.children;
    }

    static bool empty(const StringPool& strings, Id id) { return !id || strings.text(id).empty(); }

    // Source names are case-sensitive. Destination names resolve to the
    // first culture-insensitive match, even if a later spelling is exact.
    Id find(Entry& collection, Id name, bool destination, StringPool& strings) {
        if (empty(strings, name)) return UINT32_MAX;
        const auto& key = strings.text(name);
        for (Id i = 0; i < collection.items.size(); ++i) {
            const auto& map = get(collection.items[i]);
            const auto id = destination ? map.target : map.source;
            spend(1);
            if (!id) continue;
            const auto& candidate = strings.text(id);
            spend(candidate.size() + key.size());
            if (destination ? compare_char_text(candidate, key, true) == 0 : candidate == key) return i;
        }
        return UINT32_MAX;
    }

    Id assigned_name(Entry& collection, StringPool& strings) {
        for (Id n = 1; n <= collection.items.size() + 1; ++n) {
            Text text = collection.tag == TableMaps ? u"SourceTable" : u"SourceColumn";
            const auto tail = std::to_string(n);
            text.append(tail.begin(), tail.end());
            const auto name = strings.create(text);
            if (find(collection, name, false, strings) == UINT32_MAX) return name;
        }
        limit();
    }

    void attach(Id parent, Id item, Id position, bool replace, StringPool& strings) {
        if (!item) null_argument();
        auto& collection = get(parent);
        auto& map = get(item);
        auto& items = collection.items;
        if (position > items.size() || (replace && position == items.size())) missing();
        if (replace && items[position] == item) return;
        if (map.parent) argument();
        if (map.tag != (collection.tag == ColumnMaps ? ColumnMap : TableMap))
            throw StorageError{6, "System.InvalidCastException"};
        if (empty(strings, map.source)) map.source = assigned_name(collection, strings);
        const auto duplicate = find(collection, map.source, false, strings);
        if (duplicate != UINT32_MAX && (!replace || duplicate != position)) argument();
        spend(items.size() + 1);
        if (replace) {
            get(items[position]).parent = 0;
            items[position] = item;
        } else items.insert(items.begin() + position, item);
        map.parent = parent;
    }

    Id resolve(Id parent, bool table, Id source, Id target, Id action, StringPool& strings) {
        if (empty(strings, source)) argument();
        if (parent) {
            auto& group = get(parent);
            const auto position = find(group, source, false, strings);
            if (position != UINT32_MAX) return group.items[position];
        }
        if (action == 2) return 0;
        if (action == 3) invalid();
        if (action != 1) range();
        return create(table ? TableMap : ColumnMap, source, target);
    }

    Id dispatch(const Call& call, Id self, const std::array<Id, 6>& args,
                StringPool& strings, relational::Store& data) {
        const auto op = static_cast<Op>(call.id);
        const auto& sig = call.signature;
        const auto a = args[0], b = args[1];
        if (op == Op::Create) return create(static_cast<Tag>(call.owner.token), a, b);
        if (op == Op::SchemaMapping) {
            const bool tables = sig.result.token == TableMap;
            return resolve(a, tables, b, tables ? args[2] : b, tables ? args[3] : args[2], strings);
        }
        if (op == Op::SchemaColumn || op == Op::MappedColumn) {
            const bool mapped = op == Op::MappedColumn;
            const auto table = mapped ? (sig.instance ? 2u : 3u) : (sig.instance ? 0u : 2u);
            const auto type = args[mapped ? table - 1 : table + 1];
            if (type && type != static_cast<Id>(Kind::String))
                throw StorageError{5, "only string mapping columns are supported"};
            Id target = 0;
            if (mapped) {
                const auto source = args[table - 2];
                const auto parent = sig.instance ? children(get(self)) : a;
                const auto mapping = resolve(parent, false, source, source, args[table + 1], strings);
                if (!mapping) return 0;
                target = get(mapping).target;
            } else target = sig.instance ? get(self).target : b;
            return data.mapped_schema(strings, args[table], target, false, args[table + 2]);
        }
        auto& r = get(self);
        if (op == Op::SchemaTable) return data.mapped_schema(strings, a, r.target, true, b);
        if (op == Op::Source || op == Op::Destination) {
            auto& value = op == Op::Source ? r.source : r.target;
            if (sig.parameters.empty()) return value ? value : strings.create(u"");
            if (op == Op::Source && r.parent) {
                auto& owner = get(r.parent);
                const auto pos = find(owner, a, false, strings);
                if (pos != UINT32_MAX && owner.items[pos] != self) argument();
            }
            value = a;
            return 0;
        }
        if (op == Op::ChildMappings) return children(r);
        if (op == Op::ChildMapping) return resolve(children(r), false, a, a, b, strings);
        const auto count = static_cast<Id>(r.items.size());
        if (op == Op::Count) return count;
        if (op == Op::Clear) {
            spend(count);
            for (auto i : r.items) get(i).parent = 0;
            r.items.clear();
            return 0;
        }
        if (op == Op::AddMapping) {
            const bool named = sig.parameters.size() == 2;
            const auto id = named ? create(r.tag == ColumnMaps ? ColumnMap : TableMap, a, b) : a;
            attach(self, id, count, false, strings);
            return named ? id : count;
        }
        if (op == Op::Insert) {
            if (a > count) range();
            attach(self, b, a, false, strings);
            return 0;
        }
        Id index = a;
        if (sig.parameters.at(0).kind == Kind::String) {
            index = find(r, a, op == Op::DestIndex || op == Op::ByDestination, strings);
        } else if (sig.parameters.front().kind == Kind::DbCommon) {
            spend(count);
            const auto position = std::find(r.items.begin(), r.items.end(), a);
            index = position == r.items.end() ? UINT32_MAX : static_cast<Id>(position - r.items.begin());
        }
        if (op == Op::Index || op == Op::DestIndex) return index;
        if (op == Op::Contains) return index != UINT32_MAX;
        if (op == Op::Remove && index == UINT32_MAX) argument();
        if (index >= count) missing();
        if (op == Op::Item || op == Op::ByDestination) return r.items[index];
        if (op == Op::SetMapping) attach(self, b, index, true, strings);
        else if (op == Op::RemoveAt || op == Op::Remove) {
            spend(count);
            get(r.items[index]).parent = 0;
            r.items.erase(r.items.begin() + index);
        } else throw StorageError{3, "invalid mapping operation"};
        return 0;
    }

public:
    static bool mapping(Id id) { return (id & tag_bit) != 0; }
    Id describe(Id id, StringPool& strings) {
        const auto source = get(id).source;
        return source ? source : strings.create(u"");
    }

    Number invoke(const Call& call, Id self, const std::array<Id, 6>& args,
                  StringPool& strings, relational::Store& data) {
        return {call.id ? call.signature.result.kind : Kind::DbCommon, dispatch(call, self, args, strings, data)};
    }
};

}  // namespace novaclr::vm::typed::db_common
#endif
